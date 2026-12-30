#include "mcpprotocol.h"

#include "terminal/termkeymap.h"

#include <Limelight.h>

#include <QBuffer>
#include <QHostAddress>
#include <QImage>
#include <QtGlobal>
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace DeskPortMcp {
namespace {

bool parseSingleModifier(const QString& token, char* bitOut) {
    const QString t = token.trimmed().toLower();
    if (t == QStringLiteral("shift") || t == QStringLiteral("lshift") || t == QStringLiteral("rshift")) {
        *bitOut = MODIFIER_SHIFT;
        return true;
    }
    if (t == QStringLiteral("ctrl") || t == QStringLiteral("control") ||
        t == QStringLiteral("lctrl") || t == QStringLiteral("rctrl")) {
        *bitOut = MODIFIER_CTRL;
        return true;
    }
    if (t == QStringLiteral("alt") || t == QStringLiteral("option") || t == QStringLiteral("opt") ||
        t == QStringLiteral("lalt") || t == QStringLiteral("ralt")) {
        *bitOut = MODIFIER_ALT;
        return true;
    }
    if (t == QStringLiteral("cmd") || t == QStringLiteral("command") ||
        t == QStringLiteral("meta") || t == QStringLiteral("super") || t == QStringLiteral("win") ||
        t == QStringLiteral("lcmd") || t == QStringLiteral("rcmd") ||
        t == QStringLiteral("lwin") || t == QStringLiteral("rwin")) {
        *bitOut = MODIFIER_META;
        return true;
    }
    return false;
}

bool parseKeyName(const QString& raw, short* vkOut, bool* needsShiftOut) {
    *needsShiftOut = false;
    const QString k = raw.trimmed().toLower();
    if (k.isEmpty()) return false;

    if (k == QStringLiteral("return") || k == QStringLiteral("enter")) { *vkOut = DeskPortTerm::kVkReturn; return true; }
    if (k == QStringLiteral("tab")) { *vkOut = DeskPortTerm::kVkTab; return true; }
    if (k == QStringLiteral("escape") || k == QStringLiteral("esc")) { *vkOut = DeskPortTerm::kVkEscape; return true; }
    if (k == QStringLiteral("backspace") || k == QStringLiteral("back")) { *vkOut = DeskPortTerm::kVkBack; return true; }
    if (k == QStringLiteral("delete") || k == QStringLiteral("del")) { *vkOut = DeskPortTerm::kVkDelete; return true; }
    if (k == QStringLiteral("insert") || k == QStringLiteral("ins")) { *vkOut = DeskPortTerm::kVkInsert; return true; }
    if (k == QStringLiteral("space")) { *vkOut = DeskPortTerm::kVkSpace; return true; }
    if (k == QStringLiteral("left") || k == QStringLiteral("arrowleft")) { *vkOut = DeskPortTerm::kVkLeft; return true; }
    if (k == QStringLiteral("right") || k == QStringLiteral("arrowright")) { *vkOut = DeskPortTerm::kVkRight; return true; }
    if (k == QStringLiteral("up") || k == QStringLiteral("arrowup")) { *vkOut = DeskPortTerm::kVkUp; return true; }
    if (k == QStringLiteral("down") || k == QStringLiteral("arrowdown")) { *vkOut = DeskPortTerm::kVkDown; return true; }
    if (k == QStringLiteral("home")) { *vkOut = DeskPortTerm::kVkHome; return true; }
    if (k == QStringLiteral("end")) { *vkOut = DeskPortTerm::kVkEnd; return true; }
    if (k == QStringLiteral("pageup") || k == QStringLiteral("pgup") || k == QStringLiteral("prior")) {
        *vkOut = DeskPortTerm::kVkPrior;
        return true;
    }
    if (k == QStringLiteral("pagedown") || k == QStringLiteral("pgdn") || k == QStringLiteral("next")) {
        *vkOut = DeskPortTerm::kVkNext;
        return true;
    }
    if (k == QStringLiteral("capslock") || k == QStringLiteral("caps")) { *vkOut = DeskPortTerm::kVkCapital; return true; }
    if (k == QStringLiteral("printscreen") || k == QStringLiteral("prtsc")) { *vkOut = DeskPortTerm::kVkSnapshot; return true; }
    if (k == QStringLiteral("pause")) { *vkOut = DeskPortTerm::kVkPause; return true; }
    if (k == QStringLiteral("equal") || k == QStringLiteral("equals")) { *vkOut = 0xBB; return true; }
    if (k == QStringLiteral("plus")) { *vkOut = 0xBB; *needsShiftOut = true; return true; }
    if (k == QStringLiteral("minus")) { *vkOut = 0xBD; return true; }

    // Explicit left/right modifier keys as standalone targets.
    if (k == QStringLiteral("lshift")) { *vkOut = DeskPortTerm::kVkLShift; return true; }
    if (k == QStringLiteral("rshift")) { *vkOut = DeskPortTerm::kVkRShift; return true; }
    if (k == QStringLiteral("lctrl") || k == QStringLiteral("lcontrol")) { *vkOut = DeskPortTerm::kVkLControl; return true; }
    if (k == QStringLiteral("rctrl") || k == QStringLiteral("rcontrol")) { *vkOut = DeskPortTerm::kVkRControl; return true; }
    if (k == QStringLiteral("lalt") || k == QStringLiteral("lopt")) { *vkOut = DeskPortTerm::kVkLMenu; return true; }
    if (k == QStringLiteral("ralt") || k == QStringLiteral("ropt")) { *vkOut = DeskPortTerm::kVkRMenu; return true; }
    if (k == QStringLiteral("lwin") || k == QStringLiteral("lcmd") || k == QStringLiteral("lmeta")) {
        *vkOut = DeskPortTerm::kVkLWin;
        return true;
    }
    if (k == QStringLiteral("rwin") || k == QStringLiteral("rcmd") || k == QStringLiteral("rmeta")) {
        *vkOut = DeskPortTerm::kVkRWin;
        return true;
    }

    // Media & volume virtual keys (Win32 VK_VOLUME_* / VK_MEDIA_*).
    if (k == QStringLiteral("volumemute") || k == QStringLiteral("mute")) { *vkOut = 0xAD; return true; }
    if (k == QStringLiteral("volumedown")) { *vkOut = 0xAE; return true; }
    if (k == QStringLiteral("volumeup")) { *vkOut = 0xAF; return true; }
    if (k == QStringLiteral("medianext") || k == QStringLiteral("nexttrack")) { *vkOut = 0xB0; return true; }
    if (k == QStringLiteral("mediaprev") || k == QStringLiteral("prevtrack")) { *vkOut = 0xB1; return true; }
    if (k == QStringLiteral("mediastop")) { *vkOut = 0xB2; return true; }
    if (k == QStringLiteral("mediaplaypause") || k == QStringLiteral("playpause")) { *vkOut = 0xB3; return true; }

    // Numpad keys (VK_NUMPAD0..9 = 0x60..0x69, operators 0x6A..0x6F).
    if (k.startsWith(QStringLiteral("numpad")) && k.size() == 7 && k.at(6).isDigit()) {
        *vkOut = short(0x60 + (k.at(6).unicode() - '0'));
        return true;
    }
    if (k == QStringLiteral("numpadmultiply")) { *vkOut = 0x6A; return true; }
    if (k == QStringLiteral("numpadadd")) { *vkOut = 0x6B; return true; }
    if (k == QStringLiteral("numpadsubtract")) { *vkOut = 0x6D; return true; }
    if (k == QStringLiteral("numpaddecimal")) { *vkOut = 0x6E; return true; }
    if (k == QStringLiteral("numpaddivide")) { *vkOut = 0x6F; return true; }

    if (k.size() >= 2 && k.startsWith(QLatin1Char('f'))) {
        bool ok = false;
        const int num = k.mid(1).toInt(&ok);
        if (ok && num >= 1 && num <= 24) {
            *vkOut = short(DeskPortTerm::kVkF1 + (num - 1));
            return true;
        }
    }

    if (raw.size() == 1) {
        const uint32_t cp = raw.at(0).unicode();
        if (DeskPortTerm::mapAsciiToVk(cp, vkOut, needsShiftOut)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool isLocalTargetSpec(const QString& target) {
    QString t = target.trimmed().toLower();
    if (t.isEmpty()) return false;
    if (t == QStringLiteral("local") || t == QStringLiteral("self") ||
        t == QStringLiteral("this") || t == QStringLiteral("localhost") ||
        t == QStringLiteral("localhost.localdomain") || t == QStringLiteral("local-virtual")) {
        return true;
    }
    if (t.startsWith(QLatin1Char('[')) && t.contains(QLatin1Char(']'))) {
        t = t.mid(1, t.indexOf(QLatin1Char(']')) - 1);
    } else if (t.count(QLatin1Char(':')) == 1) {
        t = t.left(t.indexOf(QLatin1Char(':')));
    }
    if (t == QStringLiteral("localhost") || t == QStringLiteral("0.0.0.0") || t == QStringLiteral("::")) {
        return true;
    }
    const QHostAddress addr(t);
    return !addr.isNull() && (addr.isLoopback() || addr == QHostAddress::AnyIPv4 || addr == QHostAddress::AnyIPv6);
}

QString streamModeToString(StreamMode mode) {
    return mode == StreamMode::Continuous ? QStringLiteral("continuous") : QStringLiteral("on_demand");
}

bool parseStreamMode(const QString& str, StreamMode* out, QString* error) {
    const QString s = str.trimmed().toLower();
    if (s == QStringLiteral("on_demand") || s == QStringLiteral("ondemand") || s == QStringLiteral("snapshot")) {
        if (out) *out = StreamMode::OnDemand;
        return true;
    }
    if (s == QStringLiteral("continuous") || s == QStringLiteral("live") || s == QStringLiteral("stream")) {
        if (out) *out = StreamMode::Continuous;
        return true;
    }
    if (error) *error = QStringLiteral("Unsupported stream_mode '%1' (use 'on_demand' or 'continuous').").arg(str);
    return false;
}

QString displayPolicyToString(DisplayPolicy policy) {
    switch (policy) {
    case DisplayPolicy::PrimaryMirror: return QStringLiteral("primary_mirror");
    case DisplayPolicy::Extend: return QStringLiteral("extend");
    case DisplayPolicy::PrimaryOnly:
    default: return QStringLiteral("primary_only");
    }
}

bool parseDisplayPolicy(const QString& str, DisplayPolicy* out, QString* error) {
    const QString s = str.trimmed().toLower();
    if (s == QStringLiteral("primary_only") || s == QStringLiteral("primary-only") || s == QStringLiteral("only")) {
        if (out) *out = DisplayPolicy::PrimaryOnly;
        return true;
    }
    if (s == QStringLiteral("primary_mirror") || s == QStringLiteral("primary-mirror") || s == QStringLiteral("mirror")) {
        if (out) *out = DisplayPolicy::PrimaryMirror;
        return true;
    }
    if (s == QStringLiteral("extend") || s == QStringLiteral("extended")) {
        if (out) *out = DisplayPolicy::Extend;
        return true;
    }
    if (error) {
        *error = QStringLiteral("Unsupported display_policy '%1' (use 'primary_only', 'primary_mirror', or 'extend').").arg(str);
    }
    return false;
}

bool parseKeySpec(const QString& spec, KeySpec* out, QString* error) {
    const QString trimmed = spec.trimmed();
    if (trimmed.isEmpty()) {
        if (error) *error = QStringLiteral("Key specification cannot be empty.");
        return false;
    }

    QStringList parts;
    if (trimmed == QStringLiteral("+")) {
        parts << QStringLiteral("+");
    } else if (trimmed.endsWith(QStringLiteral("++"))) {
        parts = trimmed.left(trimmed.size() - 2).split(QLatin1Char('+'), Qt::SkipEmptyParts);
        parts << QStringLiteral("+");
    } else {
        parts = trimmed.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    }
    if (parts.isEmpty()) {
        if (error) *error = QStringLiteral("Invalid key specification '%1'.").arg(spec);
        return false;
    }

    char mods = 0;
    for (int i = 0; i < parts.size() - 1; ++i) {
        char bit = 0;
        if (!parseSingleModifier(parts.at(i), &bit)) {
            if (error) *error = QStringLiteral("Unknown modifier '%1' in key spec '%2'.").arg(parts.at(i), spec);
            return false;
        }
        mods |= bit;
    }

    const QString& last = parts.last();
    short vk = 0;
    bool needsShift = false;
    if (!parseKeyName(last, &vk, &needsShift)) {
        char modBit = 0;
        if (parts.size() == 1 && parseSingleModifier(last, &modBit)) {
            if (modBit == MODIFIER_SHIFT) vk = DeskPortTerm::kVkLShift;
            else if (modBit == MODIFIER_CTRL) vk = DeskPortTerm::kVkLControl;
            else if (modBit == MODIFIER_ALT) vk = DeskPortTerm::kVkLMenu;
            else vk = DeskPortTerm::kVkLWin;
            if (out) { out->vkCode = vk; out->modifiers = 0; }
            return true;
        }
        if (error) *error = QStringLiteral("Unsupported key '%1' in key spec '%2'.").arg(last, spec);
        return false;
    }
    if (mods != 0 && last.size() == 1 && last.at(0).isUpper() && last.at(0).isLetter()) {
        needsShift = false;
    }
    if (needsShift) mods |= MODIFIER_SHIFT;
    if (out) {
        out->vkCode = vk;
        out->modifiers = mods;
    }
    return true;
}

bool parseModifierList(const QJsonArray& list, char* outModifiers, QString* error) {
    char mods = 0;
    for (const QJsonValue& v : list) {
        if (!v.isString()) {
            if (error) *error = QStringLiteral("Modifiers array must contain strings.");
            return false;
        }
        char bit = 0;
        if (!parseSingleModifier(v.toString(), &bit)) {
            if (error) *error = QStringLiteral("Unknown modifier '%1'.").arg(v.toString());
            return false;
        }
        mods |= bit;
    }
    if (outModifiers) *outModifiers = mods;
    return true;
}

bool parsePenButtons(const QJsonArray& list, uint8_t* outMask, QString* error) {
    uint8_t mask = 0;
    for (const QJsonValue& v : list) {
        if (!v.isString()) {
            if (error) *error = QStringLiteral("Pen buttons array must contain strings.");
            return false;
        }
        const QString b = v.toString().trimmed().toLower();
        if (b == QStringLiteral("primary") || b == QStringLiteral("barrel1")) mask |= LI_PEN_BUTTON_PRIMARY;
        else if (b == QStringLiteral("secondary") || b == QStringLiteral("barrel2")) mask |= LI_PEN_BUTTON_SECONDARY;
        else if (b == QStringLiteral("tertiary") || b == QStringLiteral("barrel3")) mask |= LI_PEN_BUTTON_TERTIARY;
        else {
            if (error) *error = QStringLiteral("Unknown pen button '%1' (use primary, secondary, or tertiary).").arg(v.toString());
            return false;
        }
    }
    if (outMask) *outMask = mask;
    return true;
}

bool isMostlyBlackRgb24(const uint8_t* rgb24, int width, int height) {
    if (!rgb24 || width <= 0 || height <= 0) return true;
    const int stepX = std::max(1, width / 32);
    const int stepY = std::max(1, height / 18);
    uint64_t lumaSum = 0;
    uint64_t samples = 0;
    uint8_t maxChan = 0;
    for (int y = 0; y < height; y += stepY) {
        const uint8_t* row = rgb24 + size_t(y) * size_t(width) * 3u;
        for (int x = 0; x < width; x += stepX) {
            const uint8_t r = row[size_t(x) * 3u + 0];
            const uint8_t g = row[size_t(x) * 3u + 1];
            const uint8_t b = row[size_t(x) * 3u + 2];
            maxChan = std::max({maxChan, r, g, b});
            lumaSum += (uint64_t(r) * 77u + uint64_t(g) * 150u + uint64_t(b) * 29u) >> 8;
            ++samples;
        }
    }
    if (samples == 0) return true;
    return (lumaSum / samples) < 4 && maxChan < 14;
}

double computeRgb24DiffRatio(const uint8_t* a, const uint8_t* b, int width, int height) {
    if (!a || !b || width <= 0 || height <= 0) return 1.0;
    const int stepX = std::max(1, width / 64);
    const int stepY = std::max(1, height / 36);
    uint64_t changed = 0;
    uint64_t total = 0;
    for (int y = 0; y < height; y += stepY) {
        const uint8_t* rowA = a + size_t(y) * size_t(width) * 3u;
        const uint8_t* rowB = b + size_t(y) * size_t(width) * 3u;
        for (int x = 0; x < width; x += stepX) {
            const size_t off = size_t(x) * 3u;
            const int dr = std::abs(int(rowA[off + 0]) - int(rowB[off + 0]));
            const int dg = std::abs(int(rowA[off + 1]) - int(rowB[off + 1]));
            const int db = std::abs(int(rowA[off + 2]) - int(rowB[off + 2]));
            if (dr + dg + db > 24) ++changed;
            ++total;
        }
    }
    return total == 0 ? 0.0 : double(changed) / double(total);
}

bool encodeRgb24Image(const uint8_t* rgb24, int width, int height,
                      int maxWidth, const QString& format, int quality,
                      QByteArray* outBytes, int* outWidth, int* outHeight,
                      QString* outMime, QString* error,
                      const std::optional<CropRegion>& crop,
                      int* outCropX, int* outCropY,
                      int* outCropW, int* outCropH) {
    if (!rgb24 || width <= 0 || height <= 0) {
        if (error) *error = QStringLiteral("No valid video frame available to encode.");
        return false;
    }
    const QString fmt = format.trimmed().toLower();
    const bool isJpeg = (fmt == QStringLiteral("jpeg") || fmt == QStringLiteral("jpg"));
    if (!isJpeg && fmt != QStringLiteral("png")) {
        if (error) *error = QStringLiteral("Unsupported image format '%1' (use 'png' or 'jpeg').").arg(format);
        return false;
    }

    QImage img(rgb24, width, height, width * 3, QImage::Format_RGB888);
    QImage working;
    if (crop.has_value()) {
        int cx = crop->x;
        int cy = crop->y;
        int cw = crop->width;
        int ch = crop->height;
        if (crop->coordWidth > 0 && crop->coordHeight > 0 &&
            (crop->coordWidth != width || crop->coordHeight != height)) {
            const double sx = double(width) / double(crop->coordWidth);
            const double sy = double(height) / double(crop->coordHeight);
            cx = int(std::lround(double(cx) * sx));
            cy = int(std::lround(double(cy) * sy));
            cw = int(std::lround(double(cw) * sx));
            ch = int(std::lround(double(ch) * sy));
        }
        cx = qBound(0, cx, width - 1);
        cy = qBound(0, cy, height - 1);
        cw = qBound(1, cw, width - cx);
        ch = qBound(1, ch, height - cy);
        working = img.copy(cx, cy, cw, ch);
        if (outCropX) *outCropX = cx;
        if (outCropY) *outCropY = cy;
        if (outCropW) *outCropW = cw;
        if (outCropH) *outCropH = ch;
    } else {
        working = img.copy();
    }

    QImage scaled = (maxWidth > 0 && working.width() > maxWidth)
        ? working.scaledToWidth(maxWidth, Qt::SmoothTransformation)
        : working;

    QByteArray encoded;
    QBuffer buf(&encoded);
    if (!buf.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Could not open memory buffer for screenshot encoding.");
        return false;
    }
    const int q = isJpeg ? qBound(10, quality, 100) : -1;
    if (!scaled.save(&buf, isJpeg ? "JPEG" : "PNG", q)) {
        if (error) *error = QStringLiteral("Failed to encode screenshot image.");
        return false;
    }
    if (outBytes) *outBytes = std::move(encoded);
    if (outWidth) *outWidth = scaled.width();
    if (outHeight) *outHeight = scaled.height();
    if (outMime) *outMime = isJpeg ? QStringLiteral("image/jpeg") : QStringLiteral("image/png");
    return true;
}

void mapCoordinates(int x, int y, int coordW, int coordH,
                    int streamW, int streamH, int* outX, int* outY) {
    const int sw = std::max(1, streamW);
    const int sh = std::max(1, streamH);
    int mappedX = x;
    int mappedY = y;
    if (coordW > 0 && coordH > 0 && (coordW != sw || coordH != sh)) {
        mappedX = int(std::lround(double(x) * double(sw) / double(coordW)));
        mappedY = int(std::lround(double(y) * double(sh) / double(coordH)));
    }
    if (outX) *outX = qBound(0, mappedX, sw - 1);
    if (outY) *outY = qBound(0, mappedY, sh - 1);
}

void mapNormalizedCoordinates(double x, double y, int coordW, int coordH,
                              int streamW, int streamH, float* outNormX, float* outNormY) {
    double nx = 0.0;
    double ny = 0.0;
    if (coordW == 1 && coordH == 1) {
        nx = x;
        ny = y;
    } else {
        const double refW = double(coordW > 0 ? coordW : std::max(1, streamW));
        const double refH = double(coordH > 0 ? coordH : std::max(1, streamH));
        nx = x / refW;
        ny = y / refH;
    }
    if (!std::isfinite(nx)) nx = 0.0;
    if (!std::isfinite(ny)) ny = 0.0;
    if (outNormX) *outNormX = float(qBound(0.0, nx, 1.0));
    if (outNormY) *outNormY = float(qBound(0.0, ny, 1.0));
}

} // namespace DeskPortMcp
