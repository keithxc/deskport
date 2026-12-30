#pragma once

#include "mcppreview.h"
#include "mcpprotocol.h"

#include "backend/adaptivedisplay.h"
#include "backend/clipboardchannel.h"
#include "cli/inviteclient.h"
#include "terminal/termmedia.h"

#include <QByteArray>
#include <QSet>
#include <QString>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace DeskPortMcp {

class LiveMcpBackend final : public McpBackend {
public:
    LiveMcpBackend();
    ~LiveMcpBackend() override;

    BackendCapabilities capabilities() const override;
    bool listHosts(std::vector<SavedHostSummary>* out, QString* error) override;
    SessionStatus status() const override;
    bool connectSession(const ConnectParams& params, SessionStatus* out, QString* error) override;
    bool disconnectSession(QString* error) override;
    bool resizeDisplay(const ResizeParams& params, SessionStatus* out, QString* error) override;
    bool setStreamMode(const StreamModeParams& params, SessionStatus* out, QString* error) override;
    bool previewControl(const QString& action, quint16 port, PreviewStatus* out, QString* error) override;
    bool screenshot(const ScreenshotParams& params, ScreenshotResult* out, QString* error) override;
    bool waitScreen(const WaitParams& params, WaitResult* out, QString* error) override;
    bool click(const PointerTarget& pos, const QString& button, int count,
               char modifiers, QString* error) override;
    bool move(const PointerTarget& pos, QString* error) override;
    bool drag(const PointerTarget& from, const PointerTarget& to,
              const QString& button, int steps, char modifiers, QString* error) override;
    bool scroll(const std::optional<PointerTarget>& pos,
                int deltaY, int deltaX, QString* error) override;
    bool pressKey(const KeySpec& key, int repeat, const QString& action, QString* error) override;
    bool typeText(const QString& text, bool submit, const QString& method, QString* error) override;
    bool touch(const TouchParams& params, QString* error) override;
    bool pen(const PenParams& params, QString* error) override;
    bool clipboardGet(QString* outText, QString* error) override;
    bool clipboardSet(const QString& text, QString* error) override;

private:
    bool ensureConnected(QString* error) const;
    bool ensureIdentity(QString* error);
    bool drainMailboxIfReady();
    bool waitForCleanFrame(int timeoutMs, uint64_t afterGeneration, bool requireKeyFrame);
    bool grabFreshFrame(int timeoutMs, bool fresh, bool keepUnpaused, QString* error);
    bool shouldPauseWhenIdle() const;
    void applyIdlePauseState(bool syncWait);
    void onPreviewViewersChanged(int viewers);
    void attachPreviewFrameObserver();
    void startKeepAwakeThread();
    void stopKeepAwakeThread();
    void markInputActivity(const QString& kind, const QString& label,
                           int x = -1, int y = -1, int x2 = -1, int y2 = -1);
    bool ensureClipboard(QString* error);
    void sendModifiers(char mods, bool down);
    void sendKeyTap(short vkCode, char modifiers);
    void mapToStream(const PointerTarget& pos, int* outX, int* outY, int* outW, int* outH) const;
    bool isRemoteMacOs() const;
    static int parseMouseButton(const QString& button);

    bool m_PathsReady = false;
    QByteArray m_ClientCert;
    QByteArray m_ClientKey;

    std::atomic<bool> m_Connected{false};
    std::atomic<bool> m_ScreenshotInFlight{false};
    std::atomic<int> m_PreviewViewers{0};
    std::atomic<int> m_StreamModeInt{int(StreamMode::OnDemand)};
    std::atomic<bool> m_KeepAwake{true};
    std::atomic<int> m_KeepAwakeIntervalSec{45};
    std::atomic<qint64> m_LastInputMs{0};

    DeskPortCli::ResolvedHost m_Host;
    QString m_HostOs;
    DeskPortTerm::ServerSnapshot m_Snap;
    mutable std::mutex m_PauseMutex;
    std::unique_ptr<AdaptiveDisplay> m_Adaptive;
    std::unique_ptr<DeskPortTerm::TerminalMediaState> m_Media;
    std::unique_ptr<ClipboardChannel> m_Clipboard;
    mutable std::mutex m_InputMutex;
    QSet<short> m_HeldKeys;

    int m_ClipSeq = 0;
    int m_ClipRev = 0;
    int m_TargetFps = 8;
    int m_Scale = 1;
    bool m_DataSaver = true;
    DisplayPolicy m_DisplayPolicy = DisplayPolicy::PrimaryOnly;
    bool m_DisplayPolicyExplicit = false;

    std::vector<uint8_t> m_LastRgb;
    int m_LastW = 0;
    int m_LastH = 0;
    uint64_t m_LastGeneration = 0;
    bool m_LastIsKeyFrame = false;
    uint64_t m_LastDecodedCount = 0;

    McpPreviewServer m_Preview;

    std::thread m_KeepAwakeThread;
    std::mutex m_KeepAwakeMutex;
    std::condition_variable m_KeepAwakeCv;
    bool m_KeepAwakeStop = false;
};

} // namespace DeskPortMcp
