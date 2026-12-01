#include "terminput.h"

#include <Limelight.h>
#include <QByteArray>
#include <QList>
#include <algorithm>

namespace DeskPortTerm {
namespace {

// Windows Virtual-Key codes used by Limelight / Sunshine.
constexpr short kVkBack = 0x08;
constexpr short kVkTab = 0x09;
constexpr short kVkReturn = 0x0D;
constexpr short kVkPause = 0x13;
constexpr short kVkCapital = 0x14;
constexpr short kVkEscape = 0x1B;
constexpr short kVkSpace = 0x20;
constexpr short kVkPrior = 0x21;
constexpr short kVkNext = 0x22;
constexpr short kVkEnd = 0x23;
constexpr short kVkHome = 0x24;
constexpr short kVkLeft = 0x25;
constexpr short kVkUp = 0x26;
constexpr short kVkRight = 0x27;
constexpr short kVkDown = 0x28;
constexpr short kVkSnapshot = 0x2C;
constexpr short kVkInsert = 0x2D;
constexpr short kVkDelete = 0x2E;
constexpr short kVkLWin = 0x5B;
constexpr short kVkRWin = 0x5C;
constexpr short kVkF1 = 0x70;
constexpr short kVkLShift = 0xA0;
constexpr short kVkRShift = 0xA1;
constexpr short kVkLControl = 0xA2;
constexpr short kVkRControl = 0xA3;
constexpr short kVkLMenu = 0xA4;
constexpr short kVkRMenu = 0xA5;

char decodeTerminalModifiers(int modParam) {
    if (modParam <= 1) return 0;
    const int bits = modParam - 1;
    char out = 0;
    if (bits & 1) out |= MODIFIER_SHIFT;
    if (bits & 2) out |= MODIFIER_ALT;
    if (bits & 4) out |= MODIFIER_CTRL;
    if (bits & 8) out |= MODIFIER_META;
    return out;
}

bool mapAsciiToVk(uint32_t cp, short* vkOut, bool* needsShiftOut) {
    *needsShiftOut = false;
    if (cp >= 'a' && cp <= 'z') { *vkOut = short(0x41 + (cp - 'a')); return true; }
    if (cp >= 'A' && cp <= 'Z') { *vkOut = short(0x41 + (cp - 'A')); *needsShiftOut = true; return true; }
    if (cp >= '0' && cp <= '9') { *vkOut = short(0x30 + (cp - '0')); return true; }
    switch (cp) {
    case '\r': case '\n': *vkOut = kVkReturn; return true;
    case '\t': *vkOut = kVkTab; return true;
    case ' ':  *vkOut = kVkSpace; return true;
    case 0x1b: *vkOut = kVkEscape; return true;
    case 0x7f: case 0x08: *vkOut = kVkBack; return true;
    case ';':  *vkOut = 0xBA; return true;
    case ':':  *vkOut = 0xBA; *needsShiftOut = true; return true;
    case '=':  *vkOut = 0xBB; return true;
    case '+':  *vkOut = 0xBB; *needsShiftOut = true; return true;
    case ',':  *vkOut = 0xBC; return true;
    case '<':  *vkOut = 0xBC; *needsShiftOut = true; return true;
    case '-':  *vkOut = 0xBD; return true;
    case '_':  *vkOut = 0xBD; *needsShiftOut = true; return true;
    case '.':  *vkOut = 0xBE; return true;
    case '>':  *vkOut = 0xBE; *needsShiftOut = true; return true;
    case '/':  *vkOut = 0xBF; return true;
    case '?':  *vkOut = 0xBF; *needsShiftOut = true; return true;
    case '`':  *vkOut = 0xC0; return true;
    case '~':  *vkOut = 0xC0; *needsShiftOut = true; return true;
    case '[':  *vkOut = 0xDB; return true;
    case '{':  *vkOut = 0xDB; *needsShiftOut = true; return true;
    case '\\': *vkOut = 0xDC; return true;
    case '|':  *vkOut = 0xDC; *needsShiftOut = true; return true;
    case ']':  *vkOut = 0xDD; return true;
    case '}':  *vkOut = 0xDD; *needsShiftOut = true; return true;
    case '\'': *vkOut = 0xDE; return true;
    case '"':  *vkOut = 0xDE; *needsShiftOut = true; return true;
    case '!':  *vkOut = '1'; *needsShiftOut = true; return true;
    case '@':  *vkOut = '2'; *needsShiftOut = true; return true;
    case '#':  *vkOut = '3'; *needsShiftOut = true; return true;
    case '$':  *vkOut = '4'; *needsShiftOut = true; return true;
    case '%':  *vkOut = '5'; *needsShiftOut = true; return true;
    case '^':  *vkOut = '6'; *needsShiftOut = true; return true;
    case '&':  *vkOut = '7'; *needsShiftOut = true; return true;
    case '*':  *vkOut = '8'; *needsShiftOut = true; return true;
    case '(':  *vkOut = '9'; *needsShiftOut = true; return true;
    case ')':  *vkOut = '0'; *needsShiftOut = true; return true;
    default: return false;
    }
}

short mapKittySpecialToVk(uint32_t cp) {
    switch (cp) {
    case 57358: return kVkCapital;
    case 57361: return kVkSnapshot;
    case 57362: return kVkPause;
    case 57376: return short(kVkF1 + 12); // F13..F24
    case 57441: return kVkLShift;
    case 57442: return kVkLControl;
    case 57443: return kVkLMenu;
    case 57444: return kVkLWin;
    case 57447: return kVkRShift;
    case 57448: return kVkRControl;
    case 57449: return kVkRMenu;
    case 57450: return kVkRWin;
    default: return 0;
    }
}

int utf8SequenceLength(uint8_t lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

QByteArray encodeCodepointUtf8(uint32_t cp) {
    QByteArray out;
    if (cp < 0x80) {
        out.append(char(cp));
    } else if (cp < 0x800) {
        out.append(char(0xC0 | (cp >> 6)));
        out.append(char(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.append(char(0xE0 | (cp >> 12)));
        out.append(char(0x80 | ((cp >> 6) & 0x3F)));
        out.append(char(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.append(char(0xF0 | (cp >> 18)));
        out.append(char(0x80 | ((cp >> 12) & 0x3F)));
        out.append(char(0x80 | ((cp >> 6) & 0x3F)));
        out.append(char(0x80 | (cp & 0x3F)));
    }
    return out;
}

} // namespace

TerminalInputParser::TerminalInputParser(TerminalInputSink* sink) : m_Sink(sink) {}

void TerminalInputParser::setViewport(int pixelWidth, int pixelHeight, int cols,
                                      int videoRows, int totalRows, bool sgrPixelMouse) {
    m_PixelW = qMax(1, pixelWidth);
    m_PixelH = qMax(1, pixelHeight);
    m_Cols = qMax(1, cols);
    m_VideoRows = qMax(1, videoRows);
    m_TotalRows = qMax(m_VideoRows, totalRows);
    m_SgrPixelMouse = sgrPixelMouse;
}

void TerminalInputParser::feed(const char* data, int len) {
    if (!data || len <= 0) return;
    m_Buffer.append(data, len);
    while (!m_Buffer.isEmpty()) {
        if (parseNext() == NeedMore) break;
    }
}

void TerminalInputParser::flushPendingEscape() {
    if (m_Buffer != "\x1b") return;
    m_Buffer.clear();
    if (m_PrefixArmed) {
        m_PrefixArmed = false;
        return;
    }
    emitKeyTap(kVkEscape, 0);
}

void TerminalInputParser::releaseMouseButtons() {
    if (!m_Sink) {
        m_ButtonsDown.clear();
        return;
    }
    const QList<int> buttons = m_ButtonsDown.values();
    m_ButtonsDown.clear();
    for (int btn : buttons) m_Sink->sendMouseButton(btn, false);
}

void TerminalInputParser::releaseAll() {
    if (!m_Sink) {
        m_KeysDown.clear();
        m_ButtonsDown.clear();
        return;
    }
    const QList<short> keys = m_KeysDown.values();
    m_KeysDown.clear();
    for (short vk : keys) m_Sink->sendKey(vk, false, 0, false);

    releaseMouseButtons();
}

TerminalInputParser::ParseStep TerminalInputParser::parseNext() {
    const uint8_t b = uint8_t(m_Buffer.at(0));
    if (b == 0x1B) return parseEscape();
    if (b < 0x80) {
        m_Buffer.remove(0, 1);
        handleLegacyByte(b);
        return Consumed;
    }
    const int seqLen = utf8SequenceLength(b);
    if (m_Buffer.size() < seqLen) return NeedMore;
    const QByteArray ch = m_Buffer.left(seqLen);
    m_Buffer.remove(0, seqLen);
    handleUtf8Char(ch);
    return Consumed;
}

TerminalInputParser::ParseStep TerminalInputParser::parseEscape() {
    if (m_Buffer.size() == 1) return NeedMore;
    const uint8_t second = uint8_t(m_Buffer.at(1));

    // CSI: ESC [ ... final (0x40..0x7E)
    if (second == '[') {
        for (int i = 2; i < m_Buffer.size(); ++i) {
            const uint8_t ch = uint8_t(m_Buffer.at(i));
            if (ch >= 0x40 && ch <= 0x7E) return parseCsi(i);
            if (i > 128) { m_Buffer.remove(0, i + 1); return Consumed; }
        }
        return NeedMore;
    }
    // SS3: ESC O <final>
    if (second == 'O') {
        if (m_Buffer.size() < 3) return NeedMore;
        return parseSs3(2);
    }
    // APC / DCS / OSC responses (e.g. stray Kitty/DA replies): discard cleanly until ST.
    if (second == '_' || second == 'P' || second == ']') {
        const int st = m_Buffer.indexOf("\x1b\\", 2);
        const int bel = (second == ']') ? m_Buffer.indexOf('\x07', 2) : -1;
        if (st >= 0 && (bel < 0 || st < bel)) {
            m_Buffer.remove(0, st + 2);
            return Consumed;
        }
        if (bel >= 0) {
            m_Buffer.remove(0, bel + 1);
            return Consumed;
        }
        if (m_Buffer.size() > 4096) { m_Buffer.clear(); return Consumed; }
        return NeedMore;
    }

    // Alt+<key> in legacy terminals: ESC followed by ASCII character.
    m_Buffer.remove(0, 2);
    if (m_PrefixArmed) {
        m_PrefixArmed = false;
        return Consumed;
    }
    short vk = 0;
    bool shift = false;
    if (mapAsciiToVk(second, &vk, &shift)) {
        emitKeyTap(vk, char(MODIFIER_ALT | (shift ? MODIFIER_SHIFT : 0)));
    }
    return Consumed;
}

TerminalInputParser::ParseStep TerminalInputParser::parseCsi(int endIdx) {
    const QByteArray body = m_Buffer.mid(2, endIdx - 2);
    const char finalCh = m_Buffer.at(endIdx);
    m_Buffer.remove(0, endIdx + 1);

    if (body.isEmpty() && finalCh == 'I') {
        if (m_Sink) m_Sink->onLocalAction(LocalAction::FocusGained);
        return Consumed;
    }
    if (body.isEmpty() && finalCh == 'O') {
        releaseAll();
        if (m_Sink) m_Sink->onLocalAction(LocalAction::FocusLost);
        return Consumed;
    }
    // SGR mouse: ESC [ < Cb ; Cx ; Cy M|m
    if (body.startsWith('<') && (finalCh == 'M' || finalCh == 'm')) {
        handleSgrMouse(body.mid(1), finalCh);
        return Consumed;
    }
    // Window pixel size report: ESC [ 4 ; height ; width t
    if (finalCh == 't' && body.startsWith("4;")) {
        const QList<QByteArray> parts = body.split(';');
        if (parts.size() == 3 && m_Sink) {
            const int h = parts[1].toInt();
            const int w = parts[2].toInt();
            if (w > 0 && h > 0) m_Sink->onPixelSizeReport(w, h);
        }
        return Consumed;
    }
    // Kitty keyboard CSI-u: ESC [ code[:shifted[:base]][;mods[:event]] u
    if (finalCh == 'u') {
        if (!body.startsWith('?')) handleKittyKey(body);
        return Consumed;
    }
    // Ignore device attribute, status, and DECRPM mode-query replies.
    if (body.startsWith('?') && (finalCh == 'c' || finalCh == 'R' || finalCh == 'y')) return Consumed;

    handleFunctionalCsi(body, finalCh);
    return Consumed;
}

TerminalInputParser::ParseStep TerminalInputParser::parseSs3(int endIdx) {
    const char finalCh = m_Buffer.at(endIdx);
    m_Buffer.remove(0, endIdx + 1);
    short vk = 0;
    switch (finalCh) {
    case 'A': vk = kVkUp; break;
    case 'B': vk = kVkDown; break;
    case 'C': vk = kVkRight; break;
    case 'D': vk = kVkLeft; break;
    case 'H': vk = kVkHome; break;
    case 'F': vk = kVkEnd; break;
    case 'P': vk = short(kVkF1 + 0); break;
    case 'Q': vk = short(kVkF1 + 1); break;
    case 'R': vk = short(kVkF1 + 2); break;
    case 'S': vk = short(kVkF1 + 3); break;
    default: break;
    }
    if (vk && !m_PrefixArmed) emitKeyTap(vk, 0);
    else m_PrefixArmed = false;
    return Consumed;
}

void TerminalInputParser::handleSgrMouse(const QByteArray& body, char finalCh) {
    if (!m_Sink) return;
    const QList<QByteArray> parts = body.split(';');
    if (parts.size() != 3) return;
    bool ok0 = false, ok1 = false, ok2 = false;
    const int cb = parts[0].toInt(&ok0);
    const int cx = parts[1].toInt(&ok1);
    const int cy = parts[2].toInt(&ok2);
    if (!ok0 || !ok1 || !ok2 || cx <= 0 || cy <= 0) return;

    // Self-heal if a terminal emits pixel coordinates when cell mode was assumed.
    if (!m_SgrPixelMouse && (cx > m_Cols + 4 || cy > m_TotalRows + 4)) {
        m_SgrPixelMouse = true;
    }

    const bool isMotion = (cb & 32) != 0;
    const bool isWheel = (cb & 64) != 0;
    const bool isSide = (cb & 128) != 0;
    const int code = cb & 3;
    const bool isRelease = (finalCh == 'm');

    const int videoPxW = m_PixelW;
    const int videoPxH = qMax(1, (m_PixelH * m_VideoRows) / m_TotalRows);
    int vx = 0, vy = 0;
    bool onStatusBar = false;
    if (m_SgrPixelMouse) {
        vx = cx - 1;
        vy = cy - 1;
        onStatusBar = (vy >= videoPxH);
    } else {
        onStatusBar = (cy > m_VideoRows);
        vx = ((cx - 1) * videoPxW + videoPxW / (2 * m_Cols)) / m_Cols;
        vy = ((cy - 1) * videoPxH + videoPxH / (2 * m_VideoRows)) / m_VideoRows;
    }
    vx = qBound(0, vx, videoPxW - 1);
    vy = qBound(0, vy, videoPxH - 1);

    // Ignore new presses, wheel events, and unheld hovers on the bottom status bar,
    // but never drop button releases or active-drag updates (otherwise drag sticks).
    if (onStatusBar && !isRelease && m_ButtonsDown.isEmpty()) return;

    m_Sink->sendMouseMove(vx, vy, videoPxW, videoPxH);

    if (isMotion) {
        // In ?1003h any-event mode, code == 3 (e.g. cb == 35) explicitly reports
        // pointer motion with no button held. Release any stale tracked buttons.
        if (!isWheel && !isSide && code == 3 && !m_ButtonsDown.isEmpty()) {
            releaseMouseButtons();
        }
        return;
    }

    if (isWheel) {
        if (isRelease || onStatusBar) return;
        if (code == 0) m_Sink->sendMouseScroll(120, 0);
        else if (code == 1) m_Sink->sendMouseScroll(-120, 0);
        else if (code == 2) m_Sink->sendMouseScroll(0, -120);
        else if (code == 3) m_Sink->sendMouseScroll(0, 120);
        return;
    }

    if (isRelease && code == 3) {
        // Some terminals (notably KDE Konsole in ?1016h SGR-pixel mode) OR cb with 3
        // on release and emit `ESC [ < 3 ; x ; y m` instead of the released button id.
        releaseMouseButtons();
        return;
    }

    int button = 0;
    if (isSide) {
        if (code == 0) button = BUTTON_X1;
        else if (code == 1) button = BUTTON_X2;
    } else if (code == 0) {
        button = BUTTON_LEFT;
    } else if (code == 1) {
        button = BUTTON_MIDDLE;
    } else if (code == 2) {
        button = BUTTON_RIGHT;
    }
    if (button) emitMouseButton(button, !isRelease);
}

void TerminalInputParser::handleKittyKey(const QByteArray& body) {
    const QList<QByteArray> fields = body.split(';');
    if (fields.isEmpty()) return;

    const QList<QByteArray> keySub = fields[0].split(':');
    const uint32_t codepoint = keySub.value(0).toUInt();
    const uint32_t baseKey = keySub.size() >= 3 && !keySub[2].isEmpty() ? keySub[2].toUInt() : 0;

    int modParam = 1;
    int eventType = 1; // 1=press, 2=repeat, 3=release
    if (fields.size() >= 2 && !fields[1].isEmpty()) {
        const QList<QByteArray> modSub = fields[1].split(':');
        if (!modSub[0].isEmpty()) modParam = modSub[0].toInt();
        if (modSub.size() >= 2 && !modSub[1].isEmpty()) eventType = modSub[1].toInt();
    }
    const char mods = decodeTerminalModifiers(modParam);
    const bool down = (eventType != 3);
    const bool repeat = (eventType == 2);

    // Check local escape prefix Ctrl+] (codepoint 93 with Ctrl only).
    const uint32_t logicalCp = baseKey ? baseKey : codepoint;
    if (logicalCp == ']' && (mods == MODIFIER_CTRL)) {
        if (!down && m_IgnoreNextBracketRelease) {
            m_IgnoreNextBracketRelease = false;
            return;
        }
        if (down && !repeat) {
            m_IgnoreNextBracketRelease = true;
            if (m_PrefixArmed) {
                m_PrefixArmed = false;
                releaseAll();
                if (m_Sink) m_Sink->onLocalAction(LocalAction::Quit);
            } else {
                m_PrefixArmed = true;
            }
            return;
        }
        if (repeat) return;
    }

    if (m_PrefixArmed) {
        if (handlePrefixKey(logicalCp, mods, down)) return;
    }

    // Modifier-only or special Kitty PUA keycodes.
    if (const short specialVk = mapKittySpecialToVk(codepoint)) {
        emitKeyEvent(specialVk, down, mods, repeat);
        return;
    }

    // Non-ASCII Unicode character without Ctrl/Alt/Meta -> send UTF-8 text on press/repeat.
    if (codepoint >= 0x80 && !(mods & (MODIFIER_CTRL | MODIFIER_ALT | MODIFIER_META))) {
        if (down && m_Sink) m_Sink->sendText(encodeCodepointUtf8(codepoint));
        return;
    }

    short vk = 0;
    bool implicitShift = false;
    if (mapAsciiToVk(logicalCp, &vk, &implicitShift) ||
        (baseKey && mapAsciiToVk(codepoint, &vk, &implicitShift))) {
        const char finalMods = char(mods | (implicitShift ? MODIFIER_SHIFT : 0));
        emitKeyEvent(vk, down, finalMods, repeat);
    }
}

void TerminalInputParser::handleFunctionalCsi(const QByteArray& body, char finalCh) {
    const QList<QByteArray> fields = body.split(';');
    const int p1 = fields.value(0).isEmpty() ? 1 : fields.value(0).split(':').value(0).toInt();
    int modParam = 1;
    int eventType = 0; // 0 => legacy tap (no release reported)
    if (fields.size() >= 2 && !fields[1].isEmpty()) {
        const QList<QByteArray> modSub = fields[1].split(':');
        if (!modSub[0].isEmpty()) modParam = modSub[0].toInt();
        if (modSub.size() >= 2 && !modSub[1].isEmpty()) eventType = modSub[1].toInt();
    }
    const char mods = decodeTerminalModifiers(modParam);

    short vk = 0;
    switch (finalCh) {
    case 'A': vk = kVkUp; break;
    case 'B': vk = kVkDown; break;
    case 'C': vk = kVkRight; break;
    case 'D': vk = kVkLeft; break;
    case 'H': vk = kVkHome; break;
    case 'F': vk = kVkEnd; break;
    case 'P': vk = short(kVkF1 + 0); break;
    case 'Q': vk = short(kVkF1 + 1); break;
    case 'R': vk = short(kVkF1 + 2); break;
    case 'S': vk = short(kVkF1 + 3); break;
    case '~':
        switch (p1) {
        case 1: case 7: vk = kVkHome; break;
        case 2: vk = kVkInsert; break;
        case 3: vk = kVkDelete; break;
        case 4: case 8: vk = kVkEnd; break;
        case 5: vk = kVkPrior; break;
        case 6: vk = kVkNext; break;
        case 15: vk = short(kVkF1 + 4); break;
        case 17: vk = short(kVkF1 + 5); break;
        case 18: vk = short(kVkF1 + 6); break;
        case 19: vk = short(kVkF1 + 7); break;
        case 20: vk = short(kVkF1 + 8); break;
        case 21: vk = short(kVkF1 + 9); break;
        case 23: vk = short(kVkF1 + 10); break;
        case 24: vk = short(kVkF1 + 11); break;
        default: break;
        }
        break;
    default: break;
    }
    if (!vk) return;
    if (m_PrefixArmed) { m_PrefixArmed = false; return; }
    if (eventType == 0) emitKeyTap(vk, mods);
    else emitKeyEvent(vk, eventType != 3, mods, eventType == 2);
}

void TerminalInputParser::handleLegacyByte(uint8_t byte) {
    // Ctrl+] (0x1D): local escape prefix.
    if (byte == 0x1D) {
        if (m_PrefixArmed) {
            m_PrefixArmed = false;
            releaseAll();
            if (m_Sink) m_Sink->onLocalAction(LocalAction::Quit);
        } else {
            m_PrefixArmed = true;
        }
        return;
    }

    if (m_PrefixArmed) {
        handlePrefixKey(byte, 0, true);
        return;
    }

    if (byte == '\r' || byte == '\n') { emitKeyTap(kVkReturn, 0); return; }
    if (byte == '\t') { emitKeyTap(kVkTab, 0); return; }
    if (byte == 0x7F || byte == 0x08) { emitKeyTap(kVkBack, 0); return; }
    if (byte >= 0x01 && byte <= 0x1A) {
        // Ctrl+A .. Ctrl+Z
        emitKeyTap(short(0x41 + (byte - 1)), MODIFIER_CTRL);
        return;
    }
    if (byte == 0x00) { emitKeyTap(kVkSpace, MODIFIER_CTRL); return; }

    short vk = 0;
    bool shift = false;
    if (mapAsciiToVk(byte, &vk, &shift)) {
        emitKeyTap(vk, shift ? MODIFIER_SHIFT : 0);
    }
}

void TerminalInputParser::handleUtf8Char(const QByteArray& utf8) {
    if (m_PrefixArmed) { m_PrefixArmed = false; return; }
    if (m_Sink) m_Sink->sendText(utf8);
}

bool TerminalInputParser::handlePrefixKey(uint32_t cp, char mods, bool down) {
    if (!down) return true; // Consume release of armed key without cancelling.
    m_PrefixArmed = false;
    if (!m_Sink) return true;
    if (cp == 'q' || cp == 'Q') {
        releaseAll();
        m_Sink->onLocalAction(LocalAction::Quit);
    } else if (cp == 'r' || cp == 'R') {
        m_Sink->onLocalAction(LocalAction::RefreshDisplay);
    } else if (cp == 'm' || cp == 'M') {
        m_Sink->onLocalAction(LocalAction::ToggleMute);
    } else if (cp == 's' || cp == 'S') {
        m_Sink->onLocalAction(LocalAction::ToggleDataSaver);
    } else if (cp == 'b' || cp == 'B') {
        m_Sink->onLocalAction(LocalAction::ToggleStatusBar);
    } else if (cp == ']' && mods == 0) {
        emitKeyTap(0xDD, MODIFIER_CTRL);
    }
    return true;
}

void TerminalInputParser::emitKeyEvent(short vkCode, bool down, char modifiers, bool repeat) {
    if (!m_Sink || vkCode == 0) return;
    if (down) m_KeysDown.insert(vkCode);
    else m_KeysDown.remove(vkCode);
    m_Sink->sendKey(vkCode, down, modifiers, repeat);
}

void TerminalInputParser::emitKeyTap(short vkCode, char modifiers) {
    if (!m_Sink || vkCode == 0) return;
    m_Sink->sendKey(vkCode, true, modifiers, false);
    m_Sink->sendKey(vkCode, false, modifiers, false);
}

void TerminalInputParser::emitMouseButton(int button, bool down) {
    if (!m_Sink || button == 0) return;
    if (down) {
        if (m_ButtonsDown.contains(button)) {
            m_Sink->sendMouseButton(button, false);
        }
        m_ButtonsDown.insert(button);
        m_Sink->sendMouseButton(button, true);
    } else if (m_ButtonsDown.remove(button)) {
        m_Sink->sendMouseButton(button, false);
    }
}

} // namespace DeskPortTerm
