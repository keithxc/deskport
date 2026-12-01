#include "termrenderer.h"

#include <QByteArray>
#include <algorithm>
#include <cstdio>
#include <cstring>

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace DeskPortTerm {
namespace {

constexpr const char* kSyncBegin = "\x1b[?2026h";
constexpr const char* kSyncEnd = "\x1b[?2026l";

inline int appendInt(char* dst, int value) {
    return std::snprintf(dst, 16, "%d", value);
}

inline uint8_t quantize6(uint8_t v) {
    return uint8_t((int(v) * 5 + 127) / 255);
}

void appendSixelRun(QByteArray& out, int count, char ch) {
    if (count <= 0) return;
    if (count >= 4) {
        char num[16];
        const int n = appendInt(num, count);
        out.append('!');
        out.append(num, n);
        out.append(ch);
    } else {
        for (int i = 0; i < count; ++i) out.append(ch);
    }
}

} // namespace

bool parseRenderBackend(const QString& text, RenderBackend* out) {
    const QString low = text.trimmed().toLower();
    if (low == QStringLiteral("auto")) { *out = RenderBackend::Auto; return true; }
    if (low == QStringLiteral("kitty-shm") || low == QStringLiteral("shm")) { *out = RenderBackend::KittyShm; return true; }
    if (low == QStringLiteral("kitty") || low == QStringLiteral("kitty-direct")) { *out = RenderBackend::KittyDirect; return true; }
    if (low == QStringLiteral("sixel")) { *out = RenderBackend::Sixel; return true; }
    if (low == QStringLiteral("halfblock") || low == QStringLiteral("ansi") || low == QStringLiteral("blocks")) {
        *out = RenderBackend::HalfBlock; return true;
    }
    return false;
}

QString renderBackendName(RenderBackend backend) {
    switch (backend) {
    case RenderBackend::Auto: return QStringLiteral("auto");
    case RenderBackend::KittyShm: return QStringLiteral("kitty-shm");
    case RenderBackend::KittyDirect: return QStringLiteral("kitty");
    case RenderBackend::Sixel: return QStringLiteral("sixel");
    case RenderBackend::HalfBlock: return QStringLiteral("halfblock");
    }
    return QStringLiteral("unknown");
}

RenderBackend selectRenderBackend(RenderBackend requested, const TerminalCapabilities& caps) {
    if (requested != RenderBackend::Auto) {
#ifdef Q_OS_WIN
        if (requested == RenderBackend::KittyShm) return RenderBackend::KittyDirect;
#endif
        return requested;
    }
    if (caps.kittyShm) return RenderBackend::KittyShm;
    if (caps.kittyGraphics) return RenderBackend::KittyDirect;
    if (caps.sixel) return RenderBackend::Sixel;
    return RenderBackend::HalfBlock;
}

void targetFrameSize(RenderBackend backend, const TerminalGeometry& geom, int statusRows,
                     int* outWidth, int* outHeight, int* outVideoRows) {
    const int cols = qMax(20, geom.cols);
    const int totalRows = qMax(4, geom.rows);
    const int videoRows = qMax(2, totalRows - qMax(0, statusRows));
    if (outVideoRows) *outVideoRows = videoRows;

    if (backend == RenderBackend::HalfBlock) {
        if (outWidth) *outWidth = cols;
        if (outHeight) *outHeight = videoRows * 2;
        return;
    }

    const int fullW = geom.effectivePixelWidth();
    const int fullH = geom.effectivePixelHeight();
    int targetW = fullW;
    int targetH = (fullH * videoRows) / totalRows;

    // Sixel bandwidth scales linearly with pixel count; cap gently for interactive speed.
    if (backend == RenderBackend::Sixel && (targetW > 1280 || targetH > 720)) {
        const double scale = qMin(1280.0 / targetW, 720.0 / targetH);
        targetW = int(targetW * scale);
        targetH = int(targetH * scale);
    }

    targetW = qBound(160, targetW & ~1, 3840);
    targetH = qBound(120, targetH & ~1, 2160);
    if (outWidth) *outWidth = targetW;
    if (outHeight) *outHeight = targetH;
}

QByteArray encodeKittyDirectFrame(const uint8_t* rgb24, int width, int height,
                                  int cols, int rows) {
    if (!rgb24 || width <= 0 || height <= 0 || cols <= 0 || rows <= 0) return {};
    const int rawBytes = width * height * 3;
    const QByteArray qtZlib = qCompress(rgb24, rawBytes, 1);
    if (qtZlib.size() <= 4) return {};
    // Strip Qt's 4-byte big-endian length prefix to yield standard RFC 1950 zlib data.
    const QByteArray b64 = QByteArray::fromRawData(qtZlib.constData() + 4, qtZlib.size() - 4).toBase64();

    QByteArray out;
    out.reserve(b64.size() + (b64.size() / 4096 + 2) * 40 + 128);
    out.append(kSyncBegin);
    out.append("\x1b[H");

    constexpr int kChunkSize = 4096;
    int offset = 0;
    bool first = true;
    while (offset < b64.size()) {
        const int len = qMin(kChunkSize, b64.size() - offset);
        const bool more = (offset + len) < b64.size();
        if (first) {
            char header[160];
            const int hlen = std::snprintf(
                header, sizeof(header),
                "\x1b_Ga=T,f=24,s=%d,v=%d,o=z,i=1,p=1,c=%d,r=%d,C=1,q=2,m=%d;",
                width, height, cols, rows, more ? 1 : 0);
            out.append(header, hlen);
            first = false;
        } else {
            out.append(more ? "\x1b_Gm=1;" : "\x1b_Gm=0;");
        }
        out.append(b64.constData() + offset, len);
        out.append("\x1b\\");
        offset += len;
    }

    out.append(kSyncEnd);
    return out;
}

QByteArray encodeKittyShmFrame(const uint8_t* rgb24, int width, int height,
                               int cols, int rows, uint32_t seq, QString* shmNameOut) {
#ifdef Q_OS_WIN
    Q_UNUSED(rgb24); Q_UNUSED(width); Q_UNUSED(height);
    Q_UNUSED(cols); Q_UNUSED(rows); Q_UNUSED(seq); Q_UNUSED(shmNameOut);
    return {};
#else
    if (!rgb24 || width <= 0 || height <= 0 || cols <= 0 || rows <= 0) return {};
    const size_t rawBytes = size_t(width) * size_t(height) * 3u;
    char nameBuf[64];
    std::snprintf(nameBuf, sizeof(nameBuf), "/dp-%d-%u", int(::getpid()), seq);
    ::shm_unlink(nameBuf);

    const int fd = ::shm_open(nameBuf, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) return {};
    if (::ftruncate(fd, off_t(rawBytes)) != 0) {
        ::close(fd);
        ::shm_unlink(nameBuf);
        return {};
    }
    void* mapped = ::mmap(nullptr, rawBytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ::close(fd);
    if (mapped == MAP_FAILED) {
        ::shm_unlink(nameBuf);
        return {};
    }
    std::memcpy(mapped, rgb24, rawBytes);
    ::munmap(mapped, rawBytes);

    if (shmNameOut) *shmNameOut = QString::fromLatin1(nameBuf);
    const QByteArray nameB64 = QByteArray(nameBuf).toBase64();
    char header[192];
    const int hlen = std::snprintf(
        header, sizeof(header),
        "%s\x1b[H\x1b_Ga=T,f=24,s=%d,v=%d,t=s,i=1,p=1,c=%d,r=%d,C=1,q=2;",
        kSyncBegin, width, height, cols, rows);
    QByteArray out;
    out.reserve(hlen + nameB64.size() + 32);
    out.append(header, hlen);
    out.append(nameB64);
    out.append("\x1b\\");
    out.append(kSyncEnd);
    return out;
#endif
}

void cleanupKittyShmName(const QString& shmName) {
#ifdef Q_OS_WIN
    Q_UNUSED(shmName);
#else
    if (!shmName.isEmpty()) ::shm_unlink(shmName.toLatin1().constData());
#endif
}

QByteArray encodeSixelFrame(const uint8_t* rgb24, int width, int height) {
    if (!rgb24 || width <= 0 || height <= 0) return {};

    // First pass: quantize into 6x6x6 cube (216 colors) and record used palette indices.
    const int pixelCount = width * height;
    std::vector<uint8_t> indexed(static_cast<size_t>(pixelCount));
    bool used[216] {};
    for (int i = 0; i < pixelCount; ++i) {
        const uint8_t r = quantize6(rgb24[i * 3 + 0]);
        const uint8_t g = quantize6(rgb24[i * 3 + 1]);
        const uint8_t b = quantize6(rgb24[i * 3 + 2]);
        const uint8_t idx = uint8_t(r * 36 + g * 6 + b);
        indexed[size_t(i)] = idx;
        used[idx] = true;
    }

    QByteArray out;
    out.reserve(pixelCount / 2 + 4096);
    out.append(kSyncBegin);
    out.append("\x1b[H\x1bPq");
    char raster[64];
    const int rlen = std::snprintf(raster, sizeof(raster), "\"1;1;%d;%d", width, height);
    out.append(raster, rlen);

    // Emit palette definitions only for colors actually present in this frame.
    for (int c = 0; c < 216; ++c) {
        if (!used[c]) continue;
        const int r = (c / 36) * 20;
        const int g = ((c / 6) % 6) * 20;
        const int b = (c % 6) * 20;
        char pal[32];
        const int plen = std::snprintf(pal, sizeof(pal), "#%d;2;%d;%d;%d", c, r, g, b);
        out.append(pal, plen);
    }

    // Band buffers reused across all 6-row bands.
    std::vector<uint8_t> bandBits(size_t(216) * size_t(width), 0);
    int bandColors[216];
    uint8_t colorSeen[216] {};
    uint8_t bandEpoch = 0;

    for (int y = 0; y < height; y += 6) {
        const int bandH = qMin(6, height - y);
        if (++bandEpoch == 0) {
            std::memset(colorSeen, 0, sizeof(colorSeen));
            bandEpoch = 1;
        }
        int activeCount = 0;

        for (int dy = 0; dy < bandH; ++dy) {
            const uint8_t bit = uint8_t(1u << dy);
            const uint8_t* rowPtr = indexed.data() + size_t(y + dy) * size_t(width);
            for (int x = 0; x < width; ++x) {
                const uint8_t c = rowPtr[x];
                if (colorSeen[c] != bandEpoch) {
                    colorSeen[c] = bandEpoch;
                    bandColors[activeCount++] = c;
                    std::memset(bandBits.data() + size_t(c) * size_t(width), 0, size_t(width));
                }
                bandBits[size_t(c) * size_t(width) + size_t(x)] |= bit;
            }
        }

        for (int ci = 0; ci < activeCount; ++ci) {
            const int c = bandColors[ci];
            const uint8_t* masks = bandBits.data() + size_t(c) * size_t(width);
            // Trim trailing zero columns to keep bands compact.
            int endX = width;
            while (endX > 0 && masks[endX - 1] == 0) --endX;
            if (endX == 0) continue;

            if (ci > 0) out.append('$');
            char sel[16];
            const int slen = std::snprintf(sel, sizeof(sel), "#%d", c);
            out.append(sel, slen);

            char runChar = char(63 + masks[0]);
            int runLen = 1;
            for (int x = 1; x < endX; ++x) {
                const char ch = char(63 + masks[x]);
                if (ch == runChar) {
                    ++runLen;
                } else {
                    appendSixelRun(out, runLen, runChar);
                    runChar = ch;
                    runLen = 1;
                }
            }
            appendSixelRun(out, runLen, runChar);
        }
        if (y + 6 < height) out.append('-');
    }

    out.append("\x1b\\");
    out.append(kSyncEnd);
    return out;
}

QByteArray encodeHalfBlockFrame(const uint8_t* rgb24, int width, int height,
                                int cols, int rows) {
    if (!rgb24 || width <= 0 || height <= 0 || cols <= 0 || rows <= 0) return {};

    QByteArray out;
    out.reserve(cols * rows * 16 + 128);
    out.append(kSyncBegin);
    out.append("\x1b[H");

    int lastFr = -1, lastFg = -1, lastFb = -1;
    int lastBr = -1, lastBg = -1, lastBb = -1;
    const int targetH = rows * 2;

    for (int r = 0; r < rows; ++r) {
        if (r > 0) out.append("\r\n");
        const int yTop = qMin(height - 1, (r * 2 * height) / targetH);
        const int yBot = qMin(height - 1, ((r * 2 + 1) * height) / targetH);
        const uint8_t* topRow = rgb24 + size_t(yTop) * size_t(width) * 3u;
        const uint8_t* botRow = rgb24 + size_t(yBot) * size_t(width) * 3u;

        for (int c = 0; c < cols; ++c) {
            const int x = qMin(width - 1, (c * width) / cols);
            const int fr = topRow[x * 3 + 0], fg = topRow[x * 3 + 1], fb = topRow[x * 3 + 2];
            const int br = botRow[x * 3 + 0], bg = botRow[x * 3 + 1], bb = botRow[x * 3 + 2];

            const bool fgChanged = (fr != lastFr || fg != lastFg || fb != lastFb);
            const bool bgChanged = (br != lastBr || bg != lastBg || bb != lastBb);
            if (fgChanged && bgChanged) {
                char seq[48];
                const int n = std::snprintf(seq, sizeof(seq), "\x1b[38;2;%d;%d;%d;48;2;%d;%d;%dm",
                                            fr, fg, fb, br, bg, bb);
                out.append(seq, n);
                lastFr = fr; lastFg = fg; lastFb = fb;
                lastBr = br; lastBg = bg; lastBb = bb;
            } else if (fgChanged) {
                char seq[28];
                const int n = std::snprintf(seq, sizeof(seq), "\x1b[38;2;%d;%d;%dm", fr, fg, fb);
                out.append(seq, n);
                lastFr = fr; lastFg = fg; lastFb = fb;
            } else if (bgChanged) {
                char seq[28];
                const int n = std::snprintf(seq, sizeof(seq), "\x1b[48;2;%d;%d;%dm", br, bg, bb);
                out.append(seq, n);
                lastBr = br; lastBg = bg; lastBb = bb;
            }
            out.append("\xe2\x96\x80", 3); // UTF-8 U+2580 '▀'
        }
    }

    out.append("\x1b[0m");
    out.append(kSyncEnd);
    return out;
}

QByteArray encodeStatusBar(int row1Based, int cols, const QString& text, bool alert) {
    if (row1Based <= 0 || cols <= 0) return {};
    QString clipped = text;
    if (clipped.size() > cols) clipped = clipped.left(cols);
    else if (clipped.size() < cols) clipped += QString(cols - clipped.size(), QLatin1Char(' '));

    char pos[64];
    const int n = std::snprintf(pos, sizeof(pos), "\x1b[%d;1H\x1b[%sm",
                                row1Based, alert ? "48;5;166;38;5;231;1" : "48;5;236;38;5;252");
    QByteArray out;
    out.reserve(n + clipped.size() * 3 + 16);
    out.append(pos, n);
    out.append(clipped.toUtf8());
    out.append("\x1b[0m");
    return out;
}

TerminalRenderer::TerminalRenderer(RenderBackend backend) : m_Backend(backend) {}

TerminalRenderer::~TerminalRenderer() {
    cleanup();
}

QByteArray TerminalRenderer::render(const uint8_t* rgb24, int width, int height,
                                    const TerminalGeometry& geom, int statusRows,
                                    const QString& statusText, bool statusAlert) {
    const int cols = qMax(20, geom.cols);
    const int videoRows = qMax(2, geom.rows - qMax(0, statusRows));
    QByteArray frame;

    if (m_Backend == RenderBackend::KittyShm) {
        QString shmName;
        frame = encodeKittyShmFrame(rgb24, width, height, cols, videoRows, ++m_ShmSeq, &shmName);
        if (!frame.isEmpty()) {
            // Unlink the slot from two frames ago in case the terminal dropped it.
            cleanupKittyShmName(m_LastShmNames[m_ShmSlot]);
            m_LastShmNames[m_ShmSlot] = shmName;
            m_ShmSlot ^= 1;
        } else {
            frame = encodeKittyDirectFrame(rgb24, width, height, cols, videoRows);
        }
    } else if (m_Backend == RenderBackend::KittyDirect) {
        frame = encodeKittyDirectFrame(rgb24, width, height, cols, videoRows);
    } else if (m_Backend == RenderBackend::Sixel) {
        frame = encodeSixelFrame(rgb24, width, height);
    } else {
        frame = encodeHalfBlockFrame(rgb24, width, height, cols, videoRows);
    }

    if (statusRows > 0 && !statusText.isEmpty()) {
        frame.append(encodeStatusBar(geom.rows, cols, statusText, statusAlert));
    }
    return frame;
}

void TerminalRenderer::cleanup() {
    for (QString& name : m_LastShmNames) {
        cleanupKittyShmName(name);
        name.clear();
    }
}

} // namespace DeskPortTerm
