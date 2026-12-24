#pragma once

#include "mcpprotocol.h"

#include "backend/adaptivedisplay.h"
#include "backend/clipboardchannel.h"
#include "cli/inviteclient.h"
#include "terminal/termmedia.h"

#include <QByteArray>
#include <QString>
#include <cstdint>
#include <memory>
#include <vector>

namespace DeskPortMcp {

class LiveMcpBackend final : public McpBackend {
public:
    LiveMcpBackend();
    ~LiveMcpBackend() override;

    bool listHosts(std::vector<SavedHostSummary>* out, QString* error) override;
    SessionStatus status() const override;
    bool connectSession(const ConnectParams& params, SessionStatus* out, QString* error) override;
    bool disconnectSession(QString* error) override;
    bool screenshot(const ScreenshotParams& params, ScreenshotResult* out, QString* error) override;
    bool click(const PointerTarget& pos, const QString& button, int count,
               char modifiers, QString* error) override;
    bool move(const PointerTarget& pos, QString* error) override;
    bool drag(const PointerTarget& from, const PointerTarget& to,
              const QString& button, int steps, QString* error) override;
    bool scroll(const std::optional<PointerTarget>& pos,
                int deltaY, int deltaX, QString* error) override;
    bool pressKey(const KeySpec& key, int repeat, QString* error) override;
    bool typeText(const QString& text, bool submit, QString* error) override;
    bool clipboardGet(QString* outText, QString* error) override;
    bool clipboardSet(const QString& text, QString* error) override;

private:
    bool ensureConnected(QString* error) const;
    bool ensureIdentity(QString* error);
    bool waitForFrame(int timeoutMs, bool requireNewerThanCached);
    bool drainMailboxIfReady();
    bool ensureClipboard(QString* error);
    void sendModifiers(char mods, bool down);
    void sendKeyTap(short vkCode, char modifiers);
    void mapToStream(const PointerTarget& pos, int* outX, int* outY, int* outW, int* outH) const;
    static int parseMouseButton(const QString& button);

    bool m_PathsReady = false;
    QByteArray m_ClientCert;
    QByteArray m_ClientKey;

    bool m_Connected = false;
    DeskPortCli::ResolvedHost m_Host;
    DeskPortTerm::ServerSnapshot m_Snap;
    std::unique_ptr<AdaptiveDisplay> m_Adaptive;
    std::unique_ptr<DeskPortTerm::TerminalMediaState> m_Media;
    std::unique_ptr<ClipboardChannel> m_Clipboard;
    int m_ClipSeq = 0;
    int m_ClipRev = 0;
    int m_TargetFps = 8;
    bool m_DataSaver = true;

    std::vector<uint8_t> m_LastRgb;
    int m_LastW = 0;
    int m_LastH = 0;
    uint64_t m_LastDecodedCount = 0;
};

} // namespace DeskPortMcp
