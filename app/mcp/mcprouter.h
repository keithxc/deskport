#pragma once

#include "mcpprotocol.h"

namespace DeskPortMcp {

// Routes MCP requests across registered backends (currently remote hosts/VMs/VPS)
// while keeping a clean extension slot for future optional backends and enforcing
// the local-machine policy boundary.
class McpBackendRouter final : public McpBackend {
public:
    explicit McpBackendRouter(McpBackend* remoteBackend, McpBackend* localBackend = nullptr);

    // Reserved hook for future opt-in local backends; nullptr keeps local control disabled.
    void setLocalBackend(McpBackend* localBackend);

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
    McpBackend* activeBackend(QString* error) const;

    McpBackend* m_Remote = nullptr;
    McpBackend* m_Local = nullptr;
    TargetKind m_ActiveKind = TargetKind::Remote;
};

} // namespace DeskPortMcp
