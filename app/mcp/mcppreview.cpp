#include "mcppreview.h"

#include <QBuffer>
#include <QDateTime>
#include <QHostAddress>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QtGlobal>
#include <algorithm>
#include <chrono>
#include <memory>
#include <vector>

namespace DeskPortMcp {
namespace {

constexpr int kMaxConnections = 8;
constexpr int kMaxStreamViewers = 4;
constexpr int kMaxRequestBytes = 4096;
constexpr qint64 kMaxSocketBackpressure = 512 * 1024;
constexpr int kJpegQuality = 78;

QString generateRandomToken() {
    quint32 words[8];
    QRandomGenerator::system()->fillRange(words, 8);
    return QString::fromLatin1(
        QByteArray(reinterpret_cast<const char*>(words), int(sizeof(words))).toHex());
}

bool constantTimeEqual(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size() || a.isEmpty()) return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    }
    return diff == 0;
}

QByteArray buildViewerHtml(const QString& token) {
    const QByteArray tok = token.toUtf8();
    QByteArray html = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DeskPort MCP Live View (Read-Only)</title>
<style>
  :root { color-scheme: dark; }
  * { box-sizing: border-box; }
  body { margin: 0; background: #0e1014; color: #e5e9f0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif; display: flex; flex-direction: column; height: 100vh; overflow: hidden; }
  header { display: flex; align-items: center; gap: 12px; padding: 8px 14px; background: #161922; border-bottom: 1px solid #262c3a; font-size: 13px; flex-wrap: wrap; }
  .pill { padding: 2px 8px; border-radius: 999px; background: #232938; color: #a9b4c9; font-weight: 500; }
  .pill.live { background: #173d2c; color: #6ee7b7; }
  .pill.paused { background: #3b2f17; color: #fcd34d; }
  .pill.ro { background: #1d2b44; color: #93c5fd; }
  .spacer { flex: 1; }
  a.btn { color: #e5e9f0; text-decoration: none; background: #252c3d; padding: 4px 10px; border-radius: 6px; font-size: 12px; }
  a.btn:hover { background: #313b52; }
  main { flex: 1; display: flex; align-items: center; justify-content: center; position: relative; overflow: hidden; padding: 10px; }
  .stage { position: relative; max-width: 100%; max-height: 100%; display: flex; align-items: center; justify-content: center; }
  #screen { max-width: 100%; max-height: calc(100vh - 64px); object-fit: contain; border-radius: 6px; box-shadow: 0 12px 36px rgba(0,0,0,0.55); background: #000; display: block; }
  #overlay { position: absolute; inset: 0; pointer-events: none; }
  #empty { position: absolute; color: #8c96ab; font-size: 14px; text-align: center; padding: 16px 24px; background: rgba(22,25,34,0.85); border: 1px solid #2a3142; border-radius: 10px; }
  #action-badge { position: absolute; left: 16px; bottom: 16px; background: rgba(15,18,26,0.86); border: 1px solid #30394d; padding: 6px 10px; border-radius: 8px; font-size: 12px; color: #d8e1f0; opacity: 0; transition: opacity 0.25s; pointer-events: none; }
  #action-badge.show { opacity: 1; }
</style>
</head>
<body>
<header>
  <strong>DeskPort MCP</strong>
  <span class="pill ro">Read-Only</span>
  <span id="state-pill" class="pill">Connecting…</span>
  <span id="host-info" class="pill">—</span>
  <span id="size-info" class="pill">—</span>
  <span class="spacer"></span>
  <a class="btn" href="/frame.jpg?token=__TOKEN__" target="_blank" rel="noopener">Snapshot</a>
</header>
<main>
  <div class="stage">
    <img id="screen" src="/stream?token=__TOKEN__" alt="Remote DeskPort screen">
    <svg id="overlay" viewBox="0 0 1280 800" preserveAspectRatio="none"></svg>
  </div>
  <div id="empty">Waiting for DeskPort MCP session frames…</div>
  <div id="action-badge"></div>
</main>
<script>
const token = "__TOKEN__";
const img = document.getElementById("screen");
const empty = document.getElementById("empty");
const statePill = document.getElementById("state-pill");
const hostInfo = document.getElementById("host-info");
const sizeInfo = document.getElementById("size-info");
const overlay = document.getElementById("overlay");
const badge = document.getElementById("action-badge");
let lastActionTs = 0;
img.addEventListener("load", () => { empty.style.display = "none"; });
function drawAction(ev) {
  if (!ev || !ev.timestamp_ms || ev.timestamp_ms === lastActionTs) return;
  lastActionTs = ev.timestamp_ms;
  badge.textContent = ev.label || ev.kind || "";
  badge.classList.add("show");
  clearTimeout(window.__badgeTimer);
  window.__badgeTimer = setTimeout(() => badge.classList.remove("show"), 2200);
  const w = ev.stream_width || img.naturalWidth || 1280;
  const h = ev.stream_height || img.naturalHeight || 800;
  overlay.setAttribute("viewBox", `0 0 ${w} ${h}`);
  overlay.innerHTML = "";
  if (ev.x >= 0 && ev.y >= 0) {
    const ns = "http://www.w3.org/2000/svg";
    if (ev.x2 >= 0 && ev.y2 >= 0) {
      const line = document.createElementNS(ns, "line");
      line.setAttribute("x1", ev.x); line.setAttribute("y1", ev.y);
      line.setAttribute("x2", ev.x2); line.setAttribute("y2", ev.y2);
      line.setAttribute("stroke", "#38bdf8"); line.setAttribute("stroke-width", "3");
      overlay.appendChild(line);
    }
    const c = document.createElementNS(ns, "circle");
    c.setAttribute("cx", ev.x); c.setAttribute("cy", ev.y); c.setAttribute("r", "12");
    c.setAttribute("fill", "rgba(244,63,94,0.28)"); c.setAttribute("stroke", "#fb7185"); c.setAttribute("stroke-width", "2.5");
    overlay.appendChild(c);
    clearTimeout(window.__ovTimer);
    window.__ovTimer = setTimeout(() => { overlay.innerHTML = ""; }, 1400);
  }
}
async function pollMeta() {
  try {
    const r = await fetch(`/meta?token=${encodeURIComponent(token)}`, { cache: "no-store" });
    if (!r.ok) return;
    const m = await r.json();
    if (m.connected) {
      statePill.textContent = m.video_paused ? `${m.stream_mode} (paused)` : `${m.stream_mode} (live)`;
      statePill.className = "pill " + (m.video_paused ? "paused" : "live");
      hostInfo.textContent = m.host_os ? `${m.host_name} · ${m.host_os}` : (m.host_name || "remote");
      sizeInfo.textContent = `${m.stream_width}×${m.stream_height}@${m.scale || 1}x`;
      if (m.decoded_frames > 0) empty.style.display = "none";
    } else {
      statePill.textContent = "Disconnected";
      statePill.className = "pill";
      hostInfo.textContent = "No active host";
      sizeInfo.textContent = "—";
      empty.style.display = "block";
    }
    if (m.last_action) drawAction(m.last_action);
  } catch (_) {}
}
setInterval(pollMeta, 500);
pollMeta();
</script>
</body>
</html>)HTML";
    html.replace("__TOKEN__", tok);
    return html;
}

void writeSimpleHttp(QTcpSocket* socket, int statusCode, const char* reason,
                     const char* contentType, const QByteArray& body) {
    QByteArray header;
    header += "HTTP/1.1 " + QByteArray::number(statusCode) + ' ' + reason + "\r\n";
    header += "Content-Type: " + QByteArray(contentType) + "\r\n";
    header += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    header += "Cache-Control: no-store\r\n";
    header += "X-Content-Type-Options: nosniff\r\n";
    header += "Referrer-Policy: no-referrer\r\n";
    header += "Content-Security-Policy: default-src 'self' 'unsafe-inline'; img-src 'self' data:;\r\n";
    header += "Connection: close\r\n\r\n";
    socket->write(header);
    if (!body.isEmpty()) socket->write(body);
    socket->disconnectFromHost();
}

void writeMjpegFrame(QTcpSocket* socket, const QByteArray& jpeg) {
    if (!socket || socket->state() != QAbstractSocket::ConnectedState || jpeg.isEmpty()) return;
    if (socket->bytesToWrite() > kMaxSocketBackpressure) return;
    QByteArray chunk;
    chunk.reserve(jpeg.size() + 128);
    chunk += "--deskportframe\r\nContent-Type: image/jpeg\r\nContent-Length: ";
    chunk += QByteArray::number(jpeg.size());
    chunk += "\r\n\r\n";
    chunk += jpeg;
    chunk += "\r\n";
    socket->write(chunk);
}

} // namespace

class McpPreviewServer::WorkerThread final : public QThread {
public:
    WorkerThread(quint16 preferredPort, QString token, ViewerCallback cb, int zeroDebounceMs)
        : m_PreferredPort(preferredPort),
          m_Token(std::move(token)),
          m_ViewerCallback(std::move(cb)),
          m_ZeroDebounceMs(std::max(0, zeroDebounceMs)) {}

    bool waitStarted(quint16* outPort, QString* outError, int timeoutMs = 3000) {
        std::unique_lock<std::mutex> lock(m_StartMutex);
        m_StartCv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] { return m_StartDone; });
        if (!m_StartDone) {
            if (outError) *outError = QStringLiteral("Timed out starting local preview server.");
            return false;
        }
        if (!m_StartOk) {
            if (outError) *outError = m_StartError;
            return false;
        }
        if (outPort) *outPort = m_ActualPort;
        return true;
    }

    PreviewStatus status() const {
        PreviewStatus st;
        st.active = m_Running.load();
        st.port = m_ActualPort;
        st.viewers = m_StreamClients.load();
        if (st.active && st.port > 0) {
            st.url = QStringLiteral("http://127.0.0.1:%1/?token=%2").arg(st.port).arg(m_Token);
        }
        return st;
    }

    void pushFrameRgb24(const uint8_t* rgb24, int width, int height, uint64_t generation, bool isKeyFrame) {
        if (!m_Running.load() || !rgb24 || width <= 0 || height <= 0) return;
        const int viewers = m_StreamClients.load();
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        // Skip JPEG encoding when no viewer is streaming unless we need a fresh snapshot cache.
        if (viewers == 0 && !isKeyFrame && (nowMs - m_LastEncodedMs.load()) < 500) {
            return;
        }
        QImage img(rgb24, width, height, width * 3, QImage::Format_RGB888);
        QImage scaled = (width > 1600) ? img.scaledToWidth(1600, Qt::FastTransformation) : img;
        QByteArray jpeg;
        QBuffer buf(&jpeg);
        if (!buf.open(QIODevice::WriteOnly) || !scaled.save(&buf, "JPEG", kJpegQuality)) return;

        m_LastEncodedMs.store(nowMs);
        {
            std::lock_guard<std::mutex> lock(m_FrameMutex);
            m_LatestJpeg = std::move(jpeg);
            m_LatestGeneration = generation;
        }
        if (viewers > 0 && !m_FlushQueued.exchange(true)) {
            QPointer<QObject> dispatcher = m_Dispatcher;
            if (dispatcher) {
                QMetaObject::invokeMethod(dispatcher, [this] { flushStreams(); }, Qt::QueuedConnection);
            } else {
                m_FlushQueued.store(false);
            }
        }
    }

    void updateSessionMeta(const SessionStatus& status) {
        std::lock_guard<std::mutex> lock(m_MetaMutex);
        m_MetaStatus = status;
    }

    void recordAction(const PreviewActionEvent& action) {
        std::lock_guard<std::mutex> lock(m_MetaMutex);
        m_LastAction = action;
    }

    void requestStop() {
        QPointer<QObject> dispatcher = m_Dispatcher;
        if (dispatcher) {
            QMetaObject::invokeMethod(dispatcher, [this] {
                if (m_DebounceTimer) m_DebounceTimer->stop();
                for (QTcpSocket* s : m_Streams) {
                    if (s) s->disconnectFromHost();
                }
                m_Streams.clear();
                m_StreamClients.store(0);
                if (m_Server) m_Server->close();
                quit();
            }, Qt::QueuedConnection);
        } else {
            quit();
        }
    }

protected:
    void run() override {
        QTcpServer server;
        QObject dispatcher;
        QTimer debounceTimer;
        debounceTimer.setSingleShot(true);
        m_Server = &server;
        m_Dispatcher = &dispatcher;
        m_DebounceTimer = &debounceTimer;

        const bool ok = server.listen(QHostAddress::LocalHost, m_PreferredPort);
        {
            std::lock_guard<std::mutex> lock(m_StartMutex);
            m_StartDone = true;
            m_StartOk = ok;
            if (ok) {
                m_ActualPort = server.serverPort();
                m_Running.store(true);
            } else {
                m_StartError = QStringLiteral("Could not listen on 127.0.0.1:%1: %2")
                                   .arg(m_PreferredPort).arg(server.errorString());
            }
        }
        m_StartCv.notify_all();
        if (!ok) {
            m_Server = nullptr;
            m_Dispatcher = nullptr;
            m_DebounceTimer = nullptr;
            return;
        }

        const QByteArray tokenBytes = m_Token.toUtf8();
        const QByteArray viewerHtml = buildViewerHtml(m_Token);

        QObject::connect(&debounceTimer, &QTimer::timeout, &dispatcher, [this] {
            if (m_StreamClients.load() == 0 && m_ReportedViewers > 0) {
                m_ReportedViewers = 0;
                if (m_ViewerCallback) m_ViewerCallback(0);
            }
        });

        QObject::connect(&server, &QTcpServer::newConnection, &dispatcher, [this, &server, &dispatcher, &debounceTimer, tokenBytes, viewerHtml] {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                if (m_OpenSockets >= kMaxConnections) {
                    sock->abort();
                    sock->deleteLater();
                    continue;
                }
                ++m_OpenSockets;
                auto reqBuf = std::make_shared<QByteArray>();
                auto handled = std::make_shared<bool>(false);
                auto isStream = std::make_shared<bool>(false);

                auto* hdrTimeout = new QTimer(sock);
                hdrTimeout->setSingleShot(true);
                QObject::connect(hdrTimeout, &QTimer::timeout, sock, [sock, handled] {
                    if (!*handled) sock->abort();
                });
                hdrTimeout->start(5000);

                QObject::connect(sock, &QTcpSocket::disconnected, &dispatcher, [this, sock, isStream, &debounceTimer] {
                    if (*isStream) {
                        m_Streams.removeAll(sock);
                        const int count = int(m_Streams.size());
                        m_StreamClients.store(count);
                        if (count == 0) {
                            if (m_ZeroDebounceMs <= 0) {
                                if (m_ReportedViewers > 0) {
                                    m_ReportedViewers = 0;
                                    if (m_ViewerCallback) m_ViewerCallback(0);
                                }
                            } else {
                                debounceTimer.start(m_ZeroDebounceMs);
                            }
                        } else if (count != m_ReportedViewers) {
                            m_ReportedViewers = count;
                            if (m_ViewerCallback) m_ViewerCallback(count);
                        }
                    }
                    --m_OpenSockets;
                    sock->deleteLater();
                });

                QObject::connect(sock, &QTcpSocket::readyRead, &dispatcher,
                    [this, sock, reqBuf, handled, isStream, hdrTimeout, &debounceTimer, tokenBytes, viewerHtml] {
                    if (*handled) {
                        sock->readAll();
                        return;
                    }
                    reqBuf->append(sock->read(kMaxRequestBytes - reqBuf->size() + 1));
                    if (reqBuf->size() > kMaxRequestBytes) {
                        *handled = true;
                        hdrTimeout->stop();
                        writeSimpleHttp(sock, 431, "Request Header Fields Too Large", "text/plain", "Headers too large");
                        return;
                    }
                    const int hdrEnd = reqBuf->indexOf("\r\n\r\n");
                    if (hdrEnd < 0) return;

                    *handled = true;
                    hdrTimeout->stop();

                    const int lineEnd = reqBuf->indexOf("\r\n");
                    const QByteArray requestLine = lineEnd > 0 ? reqBuf->left(lineEnd) : QByteArray();
                    const QList<QByteArray> parts = requestLine.split(' ');
                    if (parts.size() < 2) {
                        writeSimpleHttp(sock, 400, "Bad Request", "text/plain", "Bad request");
                        return;
                    }
                    if (parts.at(0) != "GET") {
                        writeSimpleHttp(sock, 405, "Method Not Allowed", "text/plain", "Read-only preview accepts GET only");
                        return;
                    }

                    const QUrl url = QUrl::fromEncoded(parts.at(1));
                    const QUrlQuery query(url);
                    const QByteArray provided = query.queryItemValue(QStringLiteral("token"), QUrl::FullyDecoded).toUtf8();
                    if (!constantTimeEqual(provided, tokenBytes)) {
                        writeSimpleHttp(sock, 403, "Forbidden", "text/plain", "Invalid preview token");
                        return;
                    }

                    const QString path = url.path();
                    if (path == QStringLiteral("/") || path == QStringLiteral("/index.html")) {
                        writeSimpleHttp(sock, 200, "OK", "text/html; charset=utf-8", viewerHtml);
                        return;
                    }
                    if (path == QStringLiteral("/meta")) {
                        writeSimpleHttp(sock, 200, "OK", "application/json; charset=utf-8", buildMetaJson());
                        return;
                    }
                    if (path == QStringLiteral("/frame.jpg")) {
                        QByteArray jpeg;
                        {
                            std::lock_guard<std::mutex> lock(m_FrameMutex);
                            jpeg = m_LatestJpeg;
                        }
                        if (jpeg.isEmpty()) {
                            writeSimpleHttp(sock, 204, "No Content", "text/plain", {});
                        } else {
                            writeSimpleHttp(sock, 200, "OK", "image/jpeg", jpeg);
                        }
                        return;
                    }
                    if (path == QStringLiteral("/stream")) {
                        if (m_Streams.size() >= kMaxStreamViewers) {
                            writeSimpleHttp(sock, 503, "Service Unavailable", "text/plain", "Too many preview viewers");
                            return;
                        }
                        *isStream = true;
                        m_Streams.append(sock);
                        const int count = int(m_Streams.size());
                        m_StreamClients.store(count);
                        debounceTimer.stop();

                        QByteArray hdr;
                        hdr += "HTTP/1.1 200 OK\r\n";
                        hdr += "Content-Type: multipart/x-mixed-replace; boundary=deskportframe\r\n";
                        hdr += "Cache-Control: no-store\r\n";
                        hdr += "X-Content-Type-Options: nosniff\r\n";
                        hdr += "Connection: close\r\n\r\n";
                        sock->write(hdr);

                        QByteArray jpeg;
                        {
                            std::lock_guard<std::mutex> lock(m_FrameMutex);
                            jpeg = m_LatestJpeg;
                        }
                        if (!jpeg.isEmpty()) writeMjpegFrame(sock, jpeg);

                        if (count != m_ReportedViewers) {
                            m_ReportedViewers = count;
                            if (m_ViewerCallback) m_ViewerCallback(count);
                        }
                        return;
                    }
                    writeSimpleHttp(sock, 404, "Not Found", "text/plain", "Not found");
                });
            }
        });

        exec();

        m_Running.store(false);
        if (m_ReportedViewers > 0) {
            m_ReportedViewers = 0;
            if (m_ViewerCallback) m_ViewerCallback(0);
        }
        m_Server = nullptr;
        m_Dispatcher = nullptr;
        m_DebounceTimer = nullptr;
    }

private:
    void flushStreams() {
        m_FlushQueued.store(false);
        if (m_Streams.isEmpty()) return;
        QByteArray jpeg;
        {
            std::lock_guard<std::mutex> lock(m_FrameMutex);
            jpeg = m_LatestJpeg;
        }
        if (jpeg.isEmpty()) return;
        for (QTcpSocket* sock : m_Streams) {
            writeMjpegFrame(sock, jpeg);
        }
    }

    QByteArray buildMetaJson() const {
        SessionStatus st;
        PreviewActionEvent act;
        {
            std::lock_guard<std::mutex> lock(m_MetaMutex);
            st = m_MetaStatus;
            act = m_LastAction;
        }
        QJsonObject obj{
            {QStringLiteral("connected"), st.connected},
            {QStringLiteral("host_name"), st.hostName},
            {QStringLiteral("host_os"), st.hostOs},
            {QStringLiteral("stream_width"), st.streamWidth},
            {QStringLiteral("stream_height"), st.streamHeight},
            {QStringLiteral("scale"), st.scale},
            {QStringLiteral("stream_mode"), st.streamMode},
            {QStringLiteral("video_paused"), st.videoPaused},
            {QStringLiteral("decoded_frames"), qint64(st.decodedFrames)},
            {QStringLiteral("viewers"), m_StreamClients.load()},
        };
        if (act.timestampMs > 0) {
            obj.insert(QStringLiteral("last_action"), QJsonObject{
                {QStringLiteral("kind"), act.kind},
                {QStringLiteral("label"), act.label},
                {QStringLiteral("x"), act.x},
                {QStringLiteral("y"), act.y},
                {QStringLiteral("x2"), act.x2},
                {QStringLiteral("y2"), act.y2},
                {QStringLiteral("stream_width"), act.streamWidth},
                {QStringLiteral("stream_height"), act.streamHeight},
                {QStringLiteral("timestamp_ms"), qint64(act.timestampMs)},
            });
        }
        return QJsonDocument(obj).toJson(QJsonDocument::Compact);
    }

    quint16 m_PreferredPort = 0;
    quint16 m_ActualPort = 0;
    QString m_Token;
    ViewerCallback m_ViewerCallback;
    int m_ZeroDebounceMs = 2000;

    std::mutex m_StartMutex;
    std::condition_variable m_StartCv;
    bool m_StartDone = false;
    bool m_StartOk = false;
    QString m_StartError;

    std::atomic<bool> m_Running{false};
    std::atomic<int> m_StreamClients{0};
    std::atomic<bool> m_FlushQueued{false};
    std::atomic<qint64> m_LastEncodedMs{0};
    int m_OpenSockets = 0;
    int m_ReportedViewers = 0;

    QTcpServer* m_Server = nullptr;
    QPointer<QObject> m_Dispatcher;
    QTimer* m_DebounceTimer = nullptr;
    QList<QTcpSocket*> m_Streams;

    mutable std::mutex m_FrameMutex;
    QByteArray m_LatestJpeg;
    uint64_t m_LatestGeneration = 0;

    mutable std::mutex m_MetaMutex;
    SessionStatus m_MetaStatus;
    PreviewActionEvent m_LastAction;
};

McpPreviewServer::McpPreviewServer() = default;

McpPreviewServer::~McpPreviewServer() {
    stop();
}

void McpPreviewServer::setViewerCallback(ViewerCallback cb) {
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_ViewerCallback = std::move(cb);
}

void McpPreviewServer::setZeroViewerDebounceMs(int ms) {
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_ZeroDebounceMs = std::max(0, ms);
}

bool McpPreviewServer::start(quint16 preferredPort, PreviewStatus* out, QString* error) {
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (m_Thread && m_Thread->isRunning()) {
        if (out) *out = m_Thread->status();
        return true;
    }
    const QString token = generateRandomToken();
    auto thread = std::make_unique<WorkerThread>(preferredPort, token, m_ViewerCallback, m_ZeroDebounceMs);
    thread->start();
    quint16 boundPort = 0;
    if (!thread->waitStarted(&boundPort, error)) {
        thread->requestStop();
        thread->wait(2000);
        return false;
    }
    m_Thread = std::move(thread);
    if (out) *out = m_Thread->status();
    return true;
}

void McpPreviewServer::stop() {
    std::unique_ptr<WorkerThread> thread;
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        thread = std::move(m_Thread);
    }
    if (thread) {
        thread->requestStop();
        thread->wait(3000);
    }
}

PreviewStatus McpPreviewServer::status() const {
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (!m_Thread) return {};
    return m_Thread->status();
}

void McpPreviewServer::pushFrameRgb24(const uint8_t* rgb24, int width, int height, uint64_t generation, bool isKeyFrame) {
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (m_Thread) m_Thread->pushFrameRgb24(rgb24, width, height, generation, isKeyFrame);
}

void McpPreviewServer::updateSessionMeta(const SessionStatus& status) {
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (m_Thread) m_Thread->updateSessionMeta(status);
}

void McpPreviewServer::recordAction(const PreviewActionEvent& action) {
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (m_Thread) m_Thread->recordAction(action);
}

} // namespace DeskPortMcp
