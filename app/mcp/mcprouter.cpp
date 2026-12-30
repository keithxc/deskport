#include "mcprouter.h"

namespace DeskPortMcp {
namespace {

const QString kLocalDisabledError = QStringLiteral(
    "Local machine control is disabled by policy. DeskPort MCP targets remote hosts, VMs, and VPS instances.");

} // namespace

McpBackendRouter::McpBackendRouter(McpBackend* remoteBackend, McpBackend* localBackend)
    : m_Remote(remoteBackend), m_Local(localBackend) {}

void McpBackendRouter::setLocalBackend(McpBackend* localBackend) {
    m_Local = localBackend;
}

BackendCapabilities McpBackendRouter::capabilities() const {
    BackendCapabilities caps = m_Remote ? m_Remote->capabilities() : BackendCapabilities{};
    caps.remoteControl = (m_Remote != nullptr);
    caps.localControl = (m_Local != nullptr);
    return caps;
}

McpBackend* McpBackendRouter::activeBackend(QString* error) const {
    McpBackend* b = (m_ActiveKind == TargetKind::Local) ? m_Local : m_Remote;
    if (!b && error) {
        *error = (m_ActiveKind == TargetKind::Local)
            ? kLocalDisabledError
            : QStringLiteral("Remote MCP backend is unavailable.");
    }
    return b;
}

bool McpBackendRouter::listHosts(std::vector<SavedHostSummary>* out, QString* error) {
    if (!m_Remote) {
        if (error) *error = QStringLiteral("Remote MCP backend is unavailable.");
        return false;
    }
    return m_Remote->listHosts(out, error);
}

SessionStatus McpBackendRouter::status() const {
    McpBackend* b = (m_ActiveKind == TargetKind::Local && m_Local) ? m_Local : m_Remote;
    return b ? b->status() : SessionStatus{};
}

bool McpBackendRouter::connectSession(const ConnectParams& params, SessionStatus* out, QString* error) {
    if (isLocalTargetSpec(params.target)) {
        if (!m_Local) {
            if (error) *error = kLocalDisabledError;
            return false;
        }
        if (m_Remote && m_Remote->status().connected) {
            QString ignored;
            m_Remote->disconnectSession(&ignored);
        }
        m_ActiveKind = TargetKind::Local;
        return m_Local->connectSession(params, out, error);
    }
    if (!m_Remote) {
        if (error) *error = QStringLiteral("Remote MCP backend is unavailable.");
        return false;
    }
    if (m_Local && m_Local->status().connected) {
        QString ignored;
        m_Local->disconnectSession(&ignored);
    }
    m_ActiveKind = TargetKind::Remote;
    return m_Remote->connectSession(params, out, error);
}

bool McpBackendRouter::disconnectSession(QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->disconnectSession(error) : false;
}

bool McpBackendRouter::resizeDisplay(const ResizeParams& params, SessionStatus* out, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->resizeDisplay(params, out, error) : false;
}

bool McpBackendRouter::setStreamMode(const StreamModeParams& params, SessionStatus* out, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->setStreamMode(params, out, error) : false;
}

bool McpBackendRouter::previewControl(const QString& action, quint16 port, PreviewStatus* out, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->previewControl(action, port, out, error) : false;
}

bool McpBackendRouter::screenshot(const ScreenshotParams& params, ScreenshotResult* out, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->screenshot(params, out, error) : false;
}

bool McpBackendRouter::waitScreen(const WaitParams& params, WaitResult* out, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->waitScreen(params, out, error) : false;
}

bool McpBackendRouter::click(const PointerTarget& pos, const QString& button, int count,
                             char modifiers, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->click(pos, button, count, modifiers, error) : false;
}

bool McpBackendRouter::move(const PointerTarget& pos, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->move(pos, error) : false;
}

bool McpBackendRouter::drag(const PointerTarget& from, const PointerTarget& to,
                            const QString& button, int steps, char modifiers, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->drag(from, to, button, steps, modifiers, error) : false;
}

bool McpBackendRouter::scroll(const std::optional<PointerTarget>& pos,
                              int deltaY, int deltaX, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->scroll(pos, deltaY, deltaX, error) : false;
}

bool McpBackendRouter::pressKey(const KeySpec& key, int repeat, const QString& action, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->pressKey(key, repeat, action, error) : false;
}

bool McpBackendRouter::typeText(const QString& text, bool submit, const QString& method, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->typeText(text, submit, method, error) : false;
}

bool McpBackendRouter::touch(const TouchParams& params, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->touch(params, error) : false;
}

bool McpBackendRouter::pen(const PenParams& params, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->pen(params, error) : false;
}

bool McpBackendRouter::clipboardGet(QString* outText, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->clipboardGet(outText, error) : false;
}

bool McpBackendRouter::clipboardSet(const QString& text, QString* error) {
    McpBackend* b = activeBackend(error);
    return b ? b->clipboardSet(text, error) : false;
}

} // namespace DeskPortMcp
