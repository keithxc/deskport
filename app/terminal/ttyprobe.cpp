#include "ttyplatform.h"

#include <QRegularExpression>
#include <QStringList>
#include <QtGlobal>

namespace DeskPortTerm {

TerminalCapabilities parseProbeResponses(const QByteArray& raw, bool shmProbeAttempted) {
    TerminalCapabilities caps;
    const QString text = QString::fromLatin1(raw);

    // Kitty Graphics direct probe reply: ESC _ G i=31 ; OK ESC \ (or with extra params)
    static const QRegularExpression kittyDirectRe(QStringLiteral("\\x1b_G[^\\x1b]*i=31[^;]*;OK\\x1b\\\\"));
    if (kittyDirectRe.match(text).hasMatch()) caps.kittyGraphics = true;

    if (shmProbeAttempted) {
        static const QRegularExpression kittyShmRe(QStringLiteral("\\x1b_G[^\\x1b]*i=32[^;]*;OK\\x1b\\\\"));
        if (kittyShmRe.match(text).hasMatch()) {
            caps.kittyGraphics = true;
            caps.kittyShm = true;
        }
    }

    // Kitty keyboard query reply: ESC [ ? <flags> u
    static const QRegularExpression kittyKbdRe(QStringLiteral("\\x1b\\[\\?([0-9]+)u"));
    if (kittyKbdRe.match(text).hasMatch()) caps.kittyKeyboard = true;

    // Window pixel size reply (CSI 14 t): ESC [ 4 ; <height> ; <width> t
    static const QRegularExpression pxRe(QStringLiteral("\\x1b\\[4;([0-9]+);([0-9]+)t"));
    const auto pxMatch = pxRe.match(text);
    if (pxMatch.hasMatch()) {
        caps.probedPixelHeight = pxMatch.captured(1).toInt();
        caps.probedPixelWidth = pxMatch.captured(2).toInt();
    }

    // Primary Device Attributes (DA1): ESC [ ? <params> c  (param "4" => Sixel)
    static const QRegularExpression da1Re(QStringLiteral("\\x1b\\[\\?([0-9;]+)c"));
    const auto da1Match = da1Re.match(text);
    if (da1Match.hasMatch()) {
        const QStringList params = da1Match.captured(1).split(';');
        if (params.contains(QStringLiteral("4"))) caps.sixel = true;
    }

    // Authoritative DECRPM reply for SGR-pixel mouse mode 1016: ESC [ ? 1016 ; Pm $ y
    // Pm == 1 (set) or 3 (permanently set) => pixel coordinates; 0/2/4 => cell coordinates.
    static const QRegularExpression decrpm1016Re(QStringLiteral("\\x1b\\[\\?1016;([0-4])\\$y"));
    const auto decrpmMatch = decrpm1016Re.match(text);
    if (decrpmMatch.hasMatch()) {
        const int pm = decrpmMatch.captured(1).toInt();
        caps.sgrPixelMouse = (pm == 1 || pm == 3);
    } else {
        // Terminals that don't answer DECRQM (notably KDE Konsole) fall back to known
        // ?1016h-capable emulators; do not assume 1016 for WT_SESSION / Alacritty / iTerm2.
        const QString termProgram = qEnvironmentVariable("TERM_PROGRAM").toLower();
        const QString term = qEnvironmentVariable("TERM").toLower();
        if (caps.kittyGraphics ||
            !qEnvironmentVariableIsEmpty("KONSOLE_VERSION") ||
            !qEnvironmentVariableIsEmpty("KITTY_WINDOW_ID") ||
            !qEnvironmentVariableIsEmpty("GHOSTTY_RESOURCES_DIR") ||
            termProgram.contains(QStringLiteral("wezterm")) ||
            termProgram.contains(QStringLiteral("ghostty")) ||
            termProgram.contains(QStringLiteral("kitty")) ||
            term.startsWith(QStringLiteral("xterm-kitty")) ||
            term.startsWith(QStringLiteral("xterm-ghostty")) ||
            term.startsWith(QStringLiteral("foot"))) {
            caps.sgrPixelMouse = true;
        }
    }
    return caps;
}

} // namespace DeskPortTerm
