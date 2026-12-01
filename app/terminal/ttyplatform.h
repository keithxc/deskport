#pragma once

#include <QByteArray>
#include <QString>
#include <mutex>

namespace DeskPortTerm {

struct TerminalGeometry {
    int cols = 80;
    int rows = 24;
    int pixelWidth = 0;
    int pixelHeight = 0;

    bool hasExactPixels() const { return pixelWidth > 0 && pixelHeight > 0; }
    int effectivePixelWidth() const { return pixelWidth > 0 ? pixelWidth : cols * 10; }
    int effectivePixelHeight() const { return pixelHeight > 0 ? pixelHeight : rows * 20; }
};

struct TerminalCapabilities {
    bool kittyGraphics = false;
    bool kittyShm = false;
    bool sixel = false;
    bool kittyKeyboard = false;
    bool sgrPixelMouse = false;
    int probedPixelWidth = 0;
    int probedPixelHeight = 0;
};

// Pure helper exposed for unit testing capability probe response parsing.
TerminalCapabilities parseProbeResponses(const QByteArray& raw, bool shmProbeAttempted);

class TtyPlatform {
public:
    TtyPlatform();
    ~TtyPlatform();

    TtyPlatform(const TtyPlatform&) = delete;
    TtyPlatform& operator=(const TtyPlatform&) = delete;

    // Enter raw mode, alternate screen, mouse/focus/keyboard protocols.
    // Opens /dev/tty (Unix) or CONIN$/CONOUT$ (Windows) when stdin is piped.
    bool enterRawMode(QString* error = nullptr);
    void leaveRawMode();
    bool active() const { return m_Active; }

    // Probe terminal graphics/keyboard/pixel capabilities (bounded ~180ms wait).
    TerminalCapabilities probeCapabilities();

    // Query current terminal cell and pixel geometry.
    TerminalGeometry queryGeometry();

    // Re-query pixel size via CSI 14 t if OS ioctl does not report pixels.
    void requestPixelSizeQuery();

    // Feed parsed CSI 4;H;Wt reply back into cached pixel size.
    void updateProbedPixels(int width, int height);

    // Blocking read with timeoutMs; returns bytes read, 0 on timeout, -1 on error/EOF.
    int readInput(char* buffer, int maxLen, int timeoutMs);

    // Write full buffer to terminal output (handles partial writes/EINTR).
    bool writeAll(const char* data, int len);
    bool writeAll(const QByteArray& data) { return writeAll(data.constData(), data.size()); }

    bool takeResized();
    bool interrupted() const;

    // Read a single line (e.g. interactive confirmation) directly from the TTY
    // before entering raw mode, even when stdin was piped.
    static QString readInteractiveLine(const QString& prompt);

private:
    std::mutex m_WriteMutex;
    bool m_Active = false;
    int m_CachedPixelWidth = 0;
    int m_CachedPixelHeight = 0;
#ifdef Q_OS_WIN
    void* m_InHandle = nullptr;
    void* m_OutHandle = nullptr;
    unsigned long m_OrigInMode = 0;
    unsigned long m_OrigOutMode = 0;
    unsigned int m_OrigOutCp = 0;
    unsigned int m_OrigInCp = 0;
    bool m_CloseIn = false;
    bool m_CloseOut = false;
    bool m_Resized = false;
    unsigned short m_PendingHighSurrogate = 0;
    QByteArray m_PendingUtf8;
#else
    int m_InFd = -1;
    int m_OutFd = -1;
    bool m_CloseIn = false;
    bool m_CloseOut = false;
    struct SavedTermios;
    SavedTermios* m_Saved = nullptr;
#endif
};

} // namespace DeskPortTerm
