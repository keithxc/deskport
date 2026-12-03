#pragma once

#include <QByteArray>
#include <cstdint>

namespace DeskPortTerm {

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

char decodeTerminalModifiers(int modParam);
bool mapAsciiToVk(uint32_t cp, short* vkOut, bool* needsShiftOut);
short mapKittySpecialToVk(uint32_t cp);
int utf8SequenceLength(uint8_t lead);
QByteArray encodeCodepointUtf8(uint32_t cp);

} // namespace DeskPortTerm
