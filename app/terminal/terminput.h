#pragma once

#include <QByteArray>
#include <QSet>
#include <cstdint>

namespace DeskPortTerm {

enum class LocalAction {
    Quit,
    RefreshDisplay,
    ToggleMute,
    ToggleDataSaver,
    ToggleStatusBar,
    FocusLost,
    FocusGained
};

class TerminalInputSink {
public:
    virtual ~TerminalInputSink() = default;
    virtual void sendKey(short vkCode, bool down, char modifiers, bool repeat) = 0;
    virtual void sendText(const QByteArray& utf8) = 0;
    virtual void sendMouseMove(int x, int y, int refW, int refH) = 0;
    virtual void sendMouseButton(int button, bool down) = 0;
    virtual void sendMouseScroll(int verticalDelta, int horizontalDelta) = 0;
    virtual void onPixelSizeReport(int width, int height) = 0;
    virtual void onLocalAction(LocalAction action) = 0;
};

class TerminalInputParser {
public:
    explicit TerminalInputParser(TerminalInputSink* sink);

    void setViewport(int pixelWidth, int pixelHeight, int cols, int videoRows,
                     int totalRows, bool sgrPixelMouse);

    // Feed raw bytes read from stdin / CONIN$.
    void feed(const char* data, int len);
    void feed(const QByteArray& data) { feed(data.constData(), data.size()); }

    // Flush a lone pending ESC byte after a short idle interval (~25ms).
    void flushPendingEscape();

    // Release every currently held key and mouse button immediately.
    void releaseAll();

    bool prefixArmed() const { return m_PrefixArmed; }
    bool hasPendingEscape() const { return m_Buffer == "\x1b"; }

private:
    enum ParseStep { Consumed, NeedMore };

    ParseStep parseNext();
    ParseStep parseEscape();
    ParseStep parseCsi(int endIdx);
    ParseStep parseSs3(int endIdx);

    void handleSgrMouse(const QByteArray& body, char finalCh);
    void handleKittyKey(const QByteArray& body);
    void handleFunctionalCsi(const QByteArray& body, char finalCh);
    void handleLegacyByte(uint8_t byte);
    void handleUtf8Char(const QByteArray& utf8);

    bool handlePrefixKey(uint32_t codepoint, char modifiers, bool down);
    void emitKeyEvent(short vkCode, bool down, char modifiers, bool repeat);
    void emitKeyTap(short vkCode, char modifiers);
    void emitMouseButton(int button, bool down);
    void releaseMouseButtons();

    TerminalInputSink* m_Sink;
    QByteArray m_Buffer;
    int m_PixelW = 800;
    int m_PixelH = 480;
    int m_Cols = 80;
    int m_VideoRows = 23;
    int m_TotalRows = 24;
    bool m_SgrPixelMouse = true;
    bool m_PrefixArmed = false;
    bool m_IgnoreNextBracketRelease = false;
    QSet<short> m_KeysDown;
    QSet<int> m_ButtonsDown;
};

} // namespace DeskPortTerm
