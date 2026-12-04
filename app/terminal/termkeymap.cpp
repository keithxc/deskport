#include "termkeymap.h"

#include <Limelight.h>

namespace DeskPortTerm {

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

} // namespace DeskPortTerm
