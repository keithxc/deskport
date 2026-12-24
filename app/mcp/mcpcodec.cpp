#include "mcpprotocol.h"

#include "terminal/termkeymap.h"

#include <Limelight.h>

#include <QBuffer>
#include <QImage>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

namespace DeskPortMcp {
namespace {

bool parseSingleModifier(const QString& token, char* bitOut) {
    const QString t = token.trimmed().toLower();
    if (t == QStringLiteral("shift")) { *bitOut = MODIFIER_SHIFT; return true; }
    if (t == QStringLiteral("ctrl") || t == QStringLiteral("control")) { *bitOut = MODIFIER_CTRL; return true; }
    if (t == QStringLiteral("alt") || t == QStringLiteral("option") || t == QStringLiteral("opt")) {
        *bitOut = MODIFIER_ALT;
        return true;
    }
    if (t == QStringLiteral("cmd") || t == QStringLiteral("command") ||
        t == QStringLiteral("meta") || t == QStringLiteral("super") || t == QStringLiteral("win")) {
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
    if (k == QStringLiteral("plus")) { *vkOut = 0xBB; *needsShiftOut = true; return true; }
    if (k == QStringLiteral("minus")) { *vkOut = 0xBD; return true; }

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

bool encodeRgb24Image(const uint8_t* rgb24, int width, int height,
                      int maxWidth, const QString& format, int quality,
                      QByteArray* outBytes, int* outWidth, int* outHeight,
                      QString* outMime, QString* error) {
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
    QImage scaled = (maxWidth > 0 && width > maxWidth)
        ? img.scaledToWidth(maxWidth, Qt::SmoothTransformation)
        : img.copy();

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

} // namespace DeskPortMcp
