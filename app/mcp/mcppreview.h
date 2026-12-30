#pragma once

#include "mcpprotocol.h"

#include <QByteArray>
#include <QString>
#include <QThread>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>

namespace DeskPortMcp {

// Loopback-only (127.0.0.1) read-only HTTP live screen viewer for `deskport mcp`.
// Uses pure Qt networking inside a dedicated QThread so it works identically on
// macOS, Linux, and Windows (x86_64 and arm64) without creating a GUI window or Dock icon.
class McpPreviewServer {
public:
    using ViewerCallback = std::function<void(int viewers)>;

    McpPreviewServer();
    ~McpPreviewServer();

    void setViewerCallback(ViewerCallback cb);
    void setZeroViewerDebounceMs(int ms);

    bool start(quint16 preferredPort, PreviewStatus* out, QString* error);
    void stop();
    PreviewStatus status() const;

    // Push a decoded RGB24 frame from the video decoder or snapshot grabber.
    void pushFrameRgb24(const uint8_t* rgb24, int width, int height, uint64_t generation, bool isKeyFrame);

    // Update read-only metadata / recent AI action overlay shown in the browser.
    void updateSessionMeta(const SessionStatus& status);
    void recordAction(const PreviewActionEvent& action);

private:
    class WorkerThread;

    std::unique_ptr<WorkerThread> m_Thread;
    mutable std::mutex m_Mutex;
    ViewerCallback m_ViewerCallback;
    int m_ZeroDebounceMs = 2000;
};

} // namespace DeskPortMcp
