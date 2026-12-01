#include "ttyplatform.h"

#include <QElapsedTimer>
#include <QRegularExpression>
#include <atomic>
#include <cstdio>
#include <cstring>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace DeskPortTerm {
namespace {

std::atomic<bool> s_Interrupted{false};
std::atomic<bool> s_Resized{false};

#ifndef Q_OS_WIN
int s_WakePipe[2] = {-1, -1};
int s_EmergencyOutFd = -1;
bool s_HasSavedTermios = false;
struct termios s_EmergencyTermios {};

void writeRawBestEffort(int fd, const char* data, size_t len) {
    if (fd < 0) return;
    size_t written = 0;
    while (written < len) {
        const ssize_t n = ::write(fd, data + written, len - written);
        if (n > 0) written += size_t(n);
        else if (n < 0 && errno == EINTR) continue;
        else break;
    }
}

void wakeLoop() {
    if (s_WakePipe[1] >= 0) {
        const char b = 1;
        (void)!::write(s_WakePipe[1], &b, 1);
    }
}

void onTerminationSignal(int) {
    s_Interrupted.store(true);
    wakeLoop();
}

void onWinchSignal(int) {
    s_Resized.store(true);
    wakeLoop();
}

void emergencyRestoreAtExit() {
    if (!s_HasSavedTermios) return;
    static const char kReset[] =
        "\x1b_Ga=d,d=A,q=2\x1b\\"
        "\x1b[<u"
        "\x1b[?1016l\x1b[?1006l\x1b[?1003l\x1b[?1004l"
        "\x1b[?25h\x1b[?1049l";
    writeRawBestEffort(s_EmergencyOutFd, kReset, sizeof(kReset) - 1);
    ::tcsetattr(s_EmergencyOutFd, TCSANOW, &s_EmergencyTermios);
    s_HasSavedTermios = false;
}
#else
BOOL WINAPI onConsoleCtrl(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT ||
        ctrlType == CTRL_CLOSE_EVENT || ctrlType == CTRL_SHUTDOWN_EVENT) {
        s_Interrupted.store(true);
        return TRUE;
    }
    return FALSE;
}
#endif

constexpr const char* kEnterSequences =
    "\x1b[?1049h"    // Alternate screen buffer
    "\x1b[?25l"      // Hide local cursor
    "\x1b[?1003h"    // Any-event mouse tracking
    "\x1b[?1006h"    // SGR mouse encoding fallback
    "\x1b[?1016h"    // SGR-pixel mouse encoding (preferred)
    "\x1b[?1004h"    // Focus in/out reporting
    "\x1b[>11u";     // Kitty keyboard: disambiguate + event types + all keys

constexpr const char* kLeaveSequences =
    "\x1b_Ga=d,d=A,q=2\x1b\\" // Delete all Kitty graphics images
    "\x1b[<u"                 // Pop Kitty keyboard protocol
    "\x1b[?1016l"
    "\x1b[?1006l"
    "\x1b[?1003l"
    "\x1b[?1004l"
    "\x1b[?25h"               // Show cursor
    "\x1b[?1049l";            // Leave alternate screen

} // namespace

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

#ifndef Q_OS_WIN
struct TtyPlatform::SavedTermios {
    struct termios value {};
};
#endif

TtyPlatform::TtyPlatform() = default;

TtyPlatform::~TtyPlatform() {
    leaveRawMode();
#ifndef Q_OS_WIN
    delete m_Saved;
    m_Saved = nullptr;
#endif
}

bool TtyPlatform::enterRawMode(QString* error) {
    if (m_Active) return true;
    s_Interrupted.store(false);
    s_Resized.store(false);

#ifdef Q_OS_WIN
    HANDLE inH = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD modeCheck = 0;
    if (!inH || inH == INVALID_HANDLE_VALUE || !GetConsoleMode(inH, &modeCheck)) {
        inH = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (inH == INVALID_HANDLE_VALUE) {
            if (error) *error = QStringLiteral("Terminal mode requires an interactive Windows console.");
            return false;
        }
        m_CloseIn = true;
    }
    if (!outH || outH == INVALID_HANDLE_VALUE || !GetConsoleMode(outH, &modeCheck)) {
        outH = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (outH == INVALID_HANDLE_VALUE) {
            if (m_CloseIn) CloseHandle(inH);
            m_CloseIn = false;
            if (error) *error = QStringLiteral("Terminal mode requires a Windows console output.");
            return false;
        }
        m_CloseOut = true;
    }
    m_InHandle = inH;
    m_OutHandle = outH;
    if (!GetConsoleMode(inH, &m_OrigInMode) || !GetConsoleMode(outH, &m_OrigOutMode)) {
        if (error) *error = QStringLiteral("Could not query Windows console mode.");
        return false;
    }
    m_OrigOutCp = GetConsoleOutputCP();
    m_OrigInCp = GetConsoleCP();
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    const DWORD outMode = m_OrigOutMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN;
    const DWORD outFallback = m_OrigOutMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    const DWORD inMode = ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS;
    const bool outOk = SetConsoleMode(outH, outMode) || SetConsoleMode(outH, outFallback);
    if (!outOk || !SetConsoleMode(inH, inMode)) {
        SetConsoleMode(outH, m_OrigOutMode);
        SetConsoleMode(inH, m_OrigInMode);
        if (error) *error = QStringLiteral("Could not enable Windows Virtual Terminal mode.");
        return false;
    }
    SetConsoleCtrlHandler(onConsoleCtrl, TRUE);
    m_Active = true;
    writeAll(kEnterSequences, int(std::strlen(kEnterSequences)));
    return true;
#else
    auto openFallbackTty = [](int altA, int altB, int flags) -> int {
        for (int candidate : {altA, altB}) {
            if (::isatty(candidate)) {
                if (const char* path = ::ttyname(candidate)) {
                    const int fd = ::open(path, flags | O_CLOEXEC);
                    if (fd >= 0) return fd;
                }
            }
        }
        return ::open("/dev/tty", flags | O_CLOEXEC);
    };
    if (::isatty(STDIN_FILENO)) {
        m_InFd = STDIN_FILENO;
    } else {
        m_InFd = openFallbackTty(STDOUT_FILENO, STDERR_FILENO, O_RDONLY);
        if (m_InFd < 0) {
            if (error) *error = QStringLiteral("Terminal mode requires a TTY (could not open /dev/tty).");
            return false;
        }
        m_CloseIn = true;
    }
    if (::isatty(STDOUT_FILENO)) {
        m_OutFd = STDOUT_FILENO;
    } else {
        m_OutFd = openFallbackTty(STDIN_FILENO, STDERR_FILENO, O_WRONLY);
        if (m_OutFd < 0) {
            if (m_CloseIn) ::close(m_InFd);
            m_InFd = -1; m_CloseIn = false;
            if (error) *error = QStringLiteral("Terminal mode requires a TTY output.");
            return false;
        }
        m_CloseOut = true;
    }

    if (!m_Saved) m_Saved = new SavedTermios();
    if (::tcgetattr(m_InFd, &m_Saved->value) != 0) {
        if (error) *error = QStringLiteral("Could not read terminal attributes (tcgetattr).");
        return false;
    }

    if (s_WakePipe[0] < 0) {
        if (::pipe(s_WakePipe) == 0) {
            ::fcntl(s_WakePipe[0], F_SETFD, FD_CLOEXEC);
            ::fcntl(s_WakePipe[1], F_SETFD, FD_CLOEXEC);
            ::fcntl(s_WakePipe[0], F_SETFL, O_NONBLOCK);
            ::fcntl(s_WakePipe[1], F_SETFL, O_NONBLOCK);
        }
    }

    struct termios raw = m_Saved->value;
    ::cfmakeraw(&raw);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(m_InFd, TCSAFLUSH, &raw) != 0) {
        if (error) *error = QStringLiteral("Could not switch terminal into raw mode.");
        return false;
    }

    s_EmergencyOutFd = m_OutFd;
    s_EmergencyTermios = m_Saved->value;
    s_HasSavedTermios = true;
    static bool s_AtExitRegistered = false;
    if (!s_AtExitRegistered) {
        std::atexit(emergencyRestoreAtExit);
        s_AtExitRegistered = true;
    }

    struct sigaction saTerm {};
    saTerm.sa_handler = onTerminationSignal;
    sigemptyset(&saTerm.sa_mask);
    ::sigaction(SIGINT, &saTerm, nullptr);
    ::sigaction(SIGTERM, &saTerm, nullptr);
    ::sigaction(SIGHUP, &saTerm, nullptr);

    struct sigaction saWinch {};
    saWinch.sa_handler = onWinchSignal;
    sigemptyset(&saWinch.sa_mask);
    ::sigaction(SIGWINCH, &saWinch, nullptr);

    m_Active = true;
    writeAll(kEnterSequences, int(std::strlen(kEnterSequences)));
    return true;
#endif
}

void TtyPlatform::leaveRawMode() {
    if (!m_Active) return;
    writeAll(kLeaveSequences, int(std::strlen(kLeaveSequences)));
    m_Active = false;

#ifdef Q_OS_WIN
    SetConsoleCtrlHandler(onConsoleCtrl, FALSE);
    if (m_InHandle) SetConsoleMode(static_cast<HANDLE>(m_InHandle), m_OrigInMode);
    if (m_OutHandle) SetConsoleMode(static_cast<HANDLE>(m_OutHandle), m_OrigOutMode);
    if (m_OrigOutCp) SetConsoleOutputCP(m_OrigOutCp);
    if (m_OrigInCp) SetConsoleCP(m_OrigInCp);
    if (m_CloseIn && m_InHandle) CloseHandle(static_cast<HANDLE>(m_InHandle));
    if (m_CloseOut && m_OutHandle) CloseHandle(static_cast<HANDLE>(m_OutHandle));
    m_InHandle = m_OutHandle = nullptr;
    m_CloseIn = m_CloseOut = false;
#else
    if (m_Saved && m_InFd >= 0) {
        ::tcsetattr(m_InFd, TCSANOW, &m_Saved->value);
    }
    s_HasSavedTermios = false;
    if (m_CloseIn && m_InFd >= 0) ::close(m_InFd);
    if (m_CloseOut && m_OutFd >= 0) ::close(m_OutFd);
    m_InFd = m_OutFd = -1;
    m_CloseIn = m_CloseOut = false;
    if (s_WakePipe[0] >= 0) { ::close(s_WakePipe[0]); s_WakePipe[0] = -1; }
    if (s_WakePipe[1] >= 0) { ::close(s_WakePipe[1]); s_WakePipe[1] = -1; }
#endif
}

TerminalCapabilities TtyPlatform::probeCapabilities() {
    if (!m_Active) return {};
    QByteArray probe;
    // 1. Kitty direct graphics query (id=31)
    probe.append("\x1b_Gi=31,s=1,v=1,a=q,t=d,f=24;AAAA\x1b\\");

    // 2. Kitty POSIX shared-memory graphics query (id=32, Unix only)
    bool shmAttempted = false;
#ifndef Q_OS_WIN
    const QByteArray shmName = QByteArray("/dp-probe-") + QByteArray::number(qint64(::getpid()));
    ::shm_unlink(shmName.constData());
    const int shmFd = ::shm_open(shmName.constData(), O_CREAT | O_EXCL | O_RDWR, 0600);
    if (shmFd >= 0) {
        if (::ftruncate(shmFd, 3) == 0) {
            void* mapped = ::mmap(nullptr, 3, PROT_READ | PROT_WRITE, MAP_SHARED, shmFd, 0);
            if (mapped != MAP_FAILED) {
                std::memset(mapped, 0, 3);
                ::munmap(mapped, 3);
                shmAttempted = true;
                probe.append("\x1b_Gi=32,s=1,v=1,a=q,t=s,f=24;");
                probe.append(shmName.toBase64());
                probe.append("\x1b\\");
            }
        }
        ::close(shmFd);
    }
#endif

    // 3. Kitty keyboard protocol query, 4. CSI 14 t pixel size,
    // 5. DECRQM for ?1016h SGR-pixel mouse, 6. DA1 sentinel.
    probe.append("\x1b[?u\x1b[14t\x1b[?1016$p\x1b[c");
    writeAll(probe);

    QByteArray reply;
    QElapsedTimer timer;
    timer.start();
    char chunk[1024];
    while (timer.elapsed() < 220) {
        const int remaining = qMax(5, 220 - int(timer.elapsed()));
        const int n = readInput(chunk, sizeof(chunk), qMin(40, remaining));
        if (n > 0) {
            reply.append(chunk, n);
            // Stop as soon as DA1 sentinel ESC [ ? ... c arrives.
            const int daStart = reply.lastIndexOf("\x1b[?");
            if (daStart >= 0 && reply.indexOf('c', daStart) > daStart) break;
        }
    }

#ifndef Q_OS_WIN
    if (shmAttempted) ::shm_unlink(shmName.constData());
#endif

    TerminalCapabilities caps = parseProbeResponses(reply, shmAttempted);
    if (!caps.sgrPixelMouse) {
        // Ensure standard cell SGR mouse (1006) stays active when pixel mode (1016) is absent.
        static const char kEnsureSgrCell[] = "\x1b[?1016l\x1b[?1006h";
        writeAll(kEnsureSgrCell, int(sizeof(kEnsureSgrCell) - 1));
    }
    if (caps.probedPixelWidth > 0 && caps.probedPixelHeight > 0) {
        m_CachedPixelWidth = caps.probedPixelWidth;
        m_CachedPixelHeight = caps.probedPixelHeight;
    }
    return caps;
}

TerminalGeometry TtyPlatform::queryGeometry() {
    TerminalGeometry g;
#ifdef Q_OS_WIN
    if (m_OutHandle) {
        CONSOLE_SCREEN_BUFFER_INFO info {};
        if (GetConsoleScreenBufferInfo(static_cast<HANDLE>(m_OutHandle), &info)) {
            g.cols = qMax(20, int(info.srWindow.Right - info.srWindow.Left + 1));
            g.rows = qMax(8, int(info.srWindow.Bottom - info.srWindow.Top + 1));
        }
    }
#else
    struct winsize ws {};
    const int fd = m_OutFd >= 0 ? m_OutFd : STDOUT_FILENO;
    if (::ioctl(fd, TIOCGWINSZ, &ws) == 0) {
        if (ws.ws_col > 0) g.cols = ws.ws_col;
        if (ws.ws_row > 0) g.rows = ws.ws_row;
        if (ws.ws_xpixel > 0 && ws.ws_ypixel > 0) {
            g.pixelWidth = ws.ws_xpixel;
            g.pixelHeight = ws.ws_ypixel;
        }
    }
#endif
    if (!g.hasExactPixels() && m_CachedPixelWidth > 0 && m_CachedPixelHeight > 0) {
        g.pixelWidth = m_CachedPixelWidth;
        g.pixelHeight = m_CachedPixelHeight;
    }
    return g;
}

void TtyPlatform::requestPixelSizeQuery() {
    if (m_Active) writeAll("\x1b[14t", 5);
}

void TtyPlatform::updateProbedPixels(int width, int height) {
    if (width > 0 && height > 0) {
        m_CachedPixelWidth = width;
        m_CachedPixelHeight = height;
    }
}

int TtyPlatform::readInput(char* buffer, int maxLen, int timeoutMs) {
    if (!m_Active || maxLen <= 0) return -1;
#ifdef Q_OS_WIN
    if (!m_PendingUtf8.isEmpty()) {
        const int take = qMin(maxLen, m_PendingUtf8.size());
        std::memcpy(buffer, m_PendingUtf8.constData(), size_t(take));
        m_PendingUtf8.remove(0, take);
        return take;
    }
    HANDLE h = static_cast<HANDLE>(m_InHandle);
    const DWORD wait = WaitForSingleObject(h, timeoutMs < 0 ? INFINITE : DWORD(timeoutMs));
    if (wait == WAIT_TIMEOUT) return 0;
    if (wait != WAIT_OBJECT_0) return -1;

    INPUT_RECORD records[64];
    DWORD count = 0;
    if (!ReadConsoleInputW(h, records, 64, &count)) return -1;
    for (DWORD i = 0; i < count; ++i) {
        if (records[i].EventType == WINDOW_BUFFER_SIZE_EVENT) {
            m_Resized = true;
            s_Resized.store(true);
        } else if (records[i].EventType == KEY_EVENT && records[i].Event.KeyEvent.bKeyDown) {
            const char16_t ch = static_cast<char16_t>(records[i].Event.KeyEvent.uChar.UnicodeChar);
            if (ch == 0) continue;
            const WORD rep = qMax<WORD>(1, records[i].Event.KeyEvent.wRepeatCount);
            if (ch >= 0xD800 && ch <= 0xDBFF) {
                m_PendingHighSurrogate = ch;
                continue;
            }
            QByteArray u8;
            if (ch >= 0xDC00 && ch <= 0xDFFF && m_PendingHighSurrogate != 0) {
                const char16_t pair[2] = {static_cast<char16_t>(m_PendingHighSurrogate), ch};
                m_PendingHighSurrogate = 0;
                u8 = QString::fromUtf16(pair, 2).toUtf8();
            } else {
                m_PendingHighSurrogate = 0;
                u8 = QString::fromUtf16(&ch, 1).toUtf8();
            }
            for (WORD r = 0; r < rep; ++r) m_PendingUtf8.append(u8);
        }
    }
    if (m_PendingUtf8.isEmpty()) return 0;
    const int take = qMin(maxLen, m_PendingUtf8.size());
    std::memcpy(buffer, m_PendingUtf8.constData(), size_t(take));
    m_PendingUtf8.remove(0, take);
    return take;
#else
    auto drainWake = [] {
        char drain[64];
        while (s_WakePipe[0] >= 0 && ::read(s_WakePipe[0], drain, sizeof(drain)) > 0) {}
    };
    struct pollfd fds[2] {};
    fds[0].fd = m_InFd;
    fds[0].events = POLLIN;
    const int nfds = s_WakePipe[0] >= 0 ? 2 : 1;
    if (nfds == 2) { fds[1].fd = s_WakePipe[0]; fds[1].events = POLLIN; }
    const int rc = ::poll(fds, nfds, timeoutMs);
    if (rc < 0) return errno == EINTR ? 0 : -1;
    if (rc == 0) return 0;
    if (fds[0].revents & POLLNVAL) {
        // Fallback for macOS /dev/tty where poll() reports POLLNVAL but select() works.
        if (m_InFd >= FD_SETSIZE) return -1;
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(m_InFd, &rfds);
        int maxFd = m_InFd;
        if (s_WakePipe[0] >= 0 && s_WakePipe[0] < FD_SETSIZE) {
            FD_SET(s_WakePipe[0], &rfds);
            if (s_WakePipe[0] > maxFd) maxFd = s_WakePipe[0];
        }
        struct timeval tv {timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        const int src = ::select(maxFd + 1, &rfds, nullptr, nullptr, timeoutMs < 0 ? nullptr : &tv);
        if (src <= 0) return (src < 0 && errno != EINTR) ? -1 : 0;
        if (s_WakePipe[0] >= 0 && s_WakePipe[0] < FD_SETSIZE && FD_ISSET(s_WakePipe[0], &rfds)) drainWake();
        if (!FD_ISSET(m_InFd, &rfds)) return 0;
    } else {
        if (nfds == 2 && (fds[1].revents & POLLIN)) drainWake();
        if (!(fds[0].revents & POLLIN)) return (fds[0].revents & (POLLHUP | POLLERR)) ? -1 : 0;
    }
    const ssize_t n = ::read(m_InFd, buffer, size_t(maxLen));
    return n < 0 ? ((errno == EINTR || errno == EAGAIN) ? 0 : -1) : int(n);
#endif
}

bool TtyPlatform::writeAll(const char* data, int len) {
    if (len <= 0) return true;
    std::lock_guard<std::mutex> lock(m_WriteMutex);
#ifdef Q_OS_WIN
    if (!m_OutHandle) return false;
    HANDLE h = static_cast<HANDLE>(m_OutHandle);
    int offset = 0;
    while (offset < len) {
        DWORD written = 0;
        if (!WriteFile(h, data + offset, DWORD(len - offset), &written, nullptr)) return false;
        if (written == 0) return false;
        offset += int(written);
    }
    return true;
#else
    if (m_OutFd < 0) return false;
    int offset = 0;
    while (offset < len) {
        const ssize_t n = ::write(m_OutFd, data + offset, size_t(len - offset));
        if (n > 0) offset += int(n);
        else if (n < 0 && errno == EINTR) continue;
        else return false;
    }
    return true;
#endif
}

bool TtyPlatform::takeResized() {
#ifdef Q_OS_WIN
    const bool r = m_Resized || s_Resized.exchange(false);
    m_Resized = false;
    return r;
#else
    return s_Resized.exchange(false);
#endif
}

bool TtyPlatform::interrupted() const {
    return s_Interrupted.load();
}

QString TtyPlatform::readInteractiveLine(const QString& prompt) {
    QByteArray promptBytes = prompt.toUtf8();
#ifdef Q_OS_WIN
    HANDLE inH = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    HANDLE outH = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (inH == INVALID_HANDLE_VALUE || outH == INVALID_HANDLE_VALUE) {
        if (inH != INVALID_HANDLE_VALUE) CloseHandle(inH);
        if (outH != INVALID_HANDLE_VALUE) CloseHandle(outH);
        return {};
    }
    DWORD written = 0;
    WriteFile(outH, promptBytes.constData(), DWORD(promptBytes.size()), &written, nullptr);
    char buf[256] {};
    DWORD readBytes = 0;
    const bool ok = ReadFile(inH, buf, sizeof(buf) - 1, &readBytes, nullptr) != 0;
    CloseHandle(inH);
    CloseHandle(outH);
    return ok ? QString::fromUtf8(buf, int(readBytes)).trimmed() : QString();
#else
    FILE* tty = std::fopen("/dev/tty", "r+");
    if (!tty) return {};
    std::fwrite(promptBytes.constData(), 1, size_t(promptBytes.size()), tty);
    std::fflush(tty);
    char buf[256] {};
    const char* got = std::fgets(buf, sizeof(buf), tty);
    std::fclose(tty);
    return got ? QString::fromUtf8(buf).trimmed() : QString();
#endif
}

} // namespace DeskPortTerm
