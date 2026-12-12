#include "termsession.h"
#include "termmedia.h"

#include "backend/adaptivedisplay.h"
#include "backend/streambudget.h"
#include "backend/workspaceresolution.h"
#include "../../host/common/keyrepeat.h"

#include <Limelight.h>
#include <SDL.h>

#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QSslCertificate>
#include <QThread>
#include <QtGlobal>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace DeskPortTerm {
namespace {

void quietQtMessages(QtMsgType, const QMessageLogContext&, const QString&) {}

struct ScopedQuietLogs {
    QtMessageHandler prev = nullptr;
    bool installed = false;
    ScopedQuietLogs() {
        if (qEnvironmentVariableIsEmpty("DESKPORT_TERM_LOG")) {
            prev = qInstallMessageHandler(quietQtMessages);
            installed = true;
        }
    }
    ~ScopedQuietLogs() {
        if (installed) qInstallMessageHandler(prev);
    }
};

class LimelightInputSink final : public TerminalInputSink {
public:
    std::atomic<bool> quitRequested{false};
    std::atomic<bool> refreshRequested{false};
    std::atomic<bool> muteToggled{false};
    std::atomic<bool> dataSaverToggled{false};
    std::atomic<bool> statusBarToggled{false};
    std::atomic<bool> connected{false};
    std::atomic<int> reportedPxW{0};
    std::atomic<int> reportedPxH{0};
    const bool logEvents = !qEnvironmentVariableIsEmpty("DESKPORT_TERM_LOG");

    void sendKey(short vkCode, bool down, char modifiers, bool repeat) override {
        if (!connected.load()) return;
        const char flags = repeat ? char(deskport::key_repeat::kClientDriven) : 0;
        LiSendKeyboardEvent2(short(0x8000 | vkCode), down ? KEY_ACTION_DOWN : KEY_ACTION_UP, modifiers, flags);
    }
    void sendText(const QByteArray& utf8) override {
        if (!connected.load() || utf8.isEmpty()) return;
        LiSendUtf8TextEvent(utf8.constData(), static_cast<unsigned int>(utf8.size()));
    }
    void sendMouseMove(int x, int y, int refW, int refH) override {
        if (!connected.load() || refW <= 0 || refH <= 0) return;
        if (logEvents) qInfo() << "DeskPortTerm mouseMove:" << x << y << refW << refH;
        LiSendMousePositionEvent(short(x), short(y), short(refW), short(refH));
    }
    void sendMouseButton(int button, bool down) override {
        if (!connected.load()) return;
        if (logEvents) qInfo() << "DeskPortTerm mouseButton:" << button << (down ? "PRESS" : "RELEASE");
        LiSendMouseButtonEvent(down ? BUTTON_ACTION_PRESS : BUTTON_ACTION_RELEASE, button);
    }
    void sendMouseScroll(int verticalDelta, int horizontalDelta) override {
        if (!connected.load()) return;
        if (verticalDelta != 0) LiSendHighResScrollEvent(short(qBound(-32767, verticalDelta, 32767)));
        if (horizontalDelta != 0) LiSendHighResHScrollEvent(short(qBound(-32767, horizontalDelta, 32767)));
    }
    void onPixelSizeReport(int width, int height) override {
        reportedPxW.store(width);
        reportedPxH.store(height);
    }
    void onLocalAction(LocalAction action) override {
        if (action == LocalAction::Quit) quitRequested.store(true);
        else if (action == LocalAction::RefreshDisplay) refreshRequested.store(true);
        else if (action == LocalAction::ToggleMute) muteToggled.store(true);
        else if (action == LocalAction::ToggleDataSaver) dataSaverToggled.store(true);
        else if (action == LocalAction::ToggleStatusBar) statusBarToggled.store(true);
    }
};

QSize computeDesktopRequest(RenderBackend backend, const TerminalGeometry& geom,
                            int statusRows, bool dataSaver) {
    int rw = 0, rh = 0, vrows = 0;
    targetFrameSize(backend, geom, statusRows, &rw, &rh, &vrows);
    if (backend == RenderBackend::HalfBlock) {
        const double aspect = double(qMax(1, rw)) / double(qMax(1, rh));
        const int h = 540;
        const int w = qBound(640, int(h * aspect) & ~3, 1920);
        return AdaptiveDisplay::boundedSize(QSize(w, h));
    }
    auto ws = DeskPortDisplay::forClient(QSize(rw, rh), 1.0);
    if (dataSaver) ws = DeskPortDisplay::forDataSaver(ws);
    if (!ws.pixels.isEmpty()) return AdaptiveDisplay::boundedSize(ws.pixels);
    return AdaptiveDisplay::boundedSize(QSize(rw, rh));
}

} // namespace

int runTerminalSession(const DeskPortCli::ResolvedHost& host,
                       const QByteArray& clientCertPem,
                       const QByteArray& clientKeyPem,
                       const TerminalSessionOptions& options,
                       QString* error) {
    if (options.enableAudio) {
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_APP_NAME, "DeskPort");
        SDL_InitSubSystem(SDL_INIT_AUDIO);
    }

    TtyPlatform tty;
    if (!tty.enterRawMode(error)) return 1;
    ScopedQuietLogs quietLogs;

    const TerminalCapabilities caps = tty.probeCapabilities();
    const RenderBackend backend = selectRenderBackend(options.renderer, caps);
    TerminalRenderer renderer(backend);
    TerminalGeometry geom = tty.queryGeometry();
    bool showBar = options.showStatusBar;
    bool dataSaver = options.dataSaver;
    const int fpsCap = qBound(5, options.maxFps, 60);
    auto effectiveFps = [&]() {
        return (dataSaver && !options.fpsExplicit) ? qMin(fpsCap, DeskPortStream::kDataSaverFps) : fpsCap;
    };
    const bool logEvents = !qEnvironmentVariableIsEmpty("DESKPORT_TERM_LOG");
    if (logEvents) {
        qInfo() << "DeskPortTerm caps: renderer=" << renderBackendName(backend)
                << "sgrPixelMouse=" << caps.sgrPixelMouse
                << "geom=" << geom.cols << "x" << geom.rows
                << "px=" << geom.effectivePixelWidth() << "x" << geom.effectivePixelHeight()
                << "dataSaver=" << dataSaver << "fps=" << effectiveFps();
    }

    if (showBar) {
        tty.writeAll(encodeStatusBar(
            geom.rows, geom.cols,
            QStringLiteral(" DeskPort | Connecting to %1 (%2) | Renderer: %3%4 | Ctrl+] Ctrl+] quit")
                .arg(host.name, host.address, renderBackendName(backend),
                     dataSaver ? QStringLiteral(" | saver") : QString())));
    }

    std::unique_ptr<AdaptiveDisplay> adaptive;
    QSize negotiatedSize = computeDesktopRequest(backend, geom, showBar ? 1 : 0, dataSaver);
    if (!host.bindingCertPem.isEmpty()) {
        adaptive.reset(new AdaptiveDisplay(host.address, host.bindingPort,
                                           QSslCertificate(host.bindingCertPem),
                                           clientCertPem, clientKeyPem,
                                           DP_CATALOG_POLICY_DEFAULT, {}, false));
        bool sawTakeoverPrompt = false;
        const bool ok = adaptive->resize(negotiatedSize, 1, {}, [&] {
            sawTakeoverPrompt = true;
            return options.allowTakeover;
        });
        if (!ok && adaptive->admissionRequired() && adaptive->failed()) {
            const QString topo = adaptive->topologyError();
            adaptive.reset();
            tty.leaveRawMode();
            if (error) {
                if (sawTakeoverPrompt && !options.allowTakeover) {
                    *error = QStringLiteral("Another client currently controls this host (use --takeover to replace the active session).");
                } else if (topo.isEmpty()) {
                    *error = QStringLiteral("Host session admission was declined or is busy (use --takeover to replace an active session).");
                } else {
                    *error = QStringLiteral("Host session admission failed (%1).").arg(topo);
                }
            }
            return 1;
        }
        if (ok && !adaptive->negotiatedSize().isEmpty()) {
            negotiatedSize = adaptive->negotiatedSize();
        }
    }

    ServerSnapshot snap;
    if (!queryServerWithRetry(host, options.appName, &snap, error)) {
        if (adaptive) adaptive->release();
        tty.leaveRawMode();
        return 1;
    }

    TerminalMediaState media;
    media.audioWanted = options.enableAudio && !dataSaver;
    media.minFrameIntervalMs.store(1000 / effectiveFps());

    int rw = 0, rh = 0, videoRows = 0;
    targetFrameSize(backend, geom, showBar ? 1 : 0, &rw, &rh, &videoRows);
    media.targetRenderW.store(rw);
    media.targetRenderH.store(rh);

    bool hostSessionSettings = true;
    DeskPortStream::SessionMediaSettings negotiatedMedia =
        DeskPortStream::sessionMediaSettings(dataSaver, options.enableAudio, true, hostSessionSettings);
    auto beginAndStartMedia = [&](bool resumeFlag, QString* errOut,
                                  const std::atomic<bool>* cancel = nullptr) -> bool {
        const int runFps = effectiveFps();
        const bool liveRate = adaptive && adaptive->liveRateSupported();
        int streamKbps = 0;
        int rateCapKbps = 0;
        computeTerminalRatePlan(negotiatedSize.width(), negotiatedSize.height(), runFps,
                                dataSaver, liveRate, &streamKbps, &rateCapKbps);
        if (adaptive) adaptive->beginRateStream(rateCapKbps, dataSaver);
        media.minFrameIntervalMs.store(1000 / runFps);
        if (!startTerminalMedia(&media, host, snap, negotiatedSize.width(), negotiatedSize.height(),
                                runFps, options.enableAudio, dataSaver, liveRate, resumeFlag,
                                &hostSessionSettings, errOut, cancel)) {
            return false;
        }
        negotiatedMedia = DeskPortStream::sessionMediaSettings(dataSaver, options.enableAudio, true, hostSessionSettings);
        if (adaptive) adaptive->markRateStreamReady();
        if (logEvents) {
            qInfo() << "DeskPortTerm stream started: size=" << negotiatedSize.width() << "x" << negotiatedSize.height()
                    << "fps=" << runFps << "dataSaver=" << dataSaver
                    << "liveRate=" << liveRate << "bitrateKbps=" << media.bitrateKbps.load()
                    << "rateCapKbps=" << rateCapKbps << "audio=" << negotiatedMedia.remoteAudio;
        }
        return true;
    };

    if (!beginAndStartMedia(snap.currentGameId != 0, error)) {
        if (adaptive) adaptive->release();
        tty.leaveRawMode();
        return 1;
    }

    LimelightInputSink sink;
    sink.connected.store(true);
    TerminalInputParser inputParser(&sink);
    inputParser.setViewport(geom.effectivePixelWidth(), geom.effectivePixelHeight(),
                            geom.cols, videoRows, geom.rows, caps.sgrPixelMouse);

    std::atomic<bool> stopRender{false};
    std::atomic<int> displayedFps{0};
    std::mutex geomMutex;
    std::mutex ttyWriteMutex;
    TerminalGeometry renderGeom = geom;
    bool renderShowBar = showBar;
    bool renderDataSaver = dataSaver;
    bool renderPrefixArmed = false;

    auto writeTtySafe = [&](const QByteArray& bytes) -> bool {
        std::lock_guard<std::mutex> lock(ttyWriteMutex);
        return tty.writeAll(bytes);
    };

    std::thread renderThread([&] {
        QElapsedTimer fpsClock;
        fpsClock.start();
        int framesInWindow = 0;
        while (!stopRender.load()) {
            std::vector<uint8_t> localRgb;
            int w = 0, h = 0;
            {
                std::unique_lock<std::mutex> lock(media.mailbox.mutex);
                media.mailbox.cv.wait_for(lock, std::chrono::milliseconds(50), [&] {
                    return media.mailbox.ready || stopRender.load();
                });
                if (stopRender.load()) break;
                if (!media.mailbox.ready) continue;
                localRgb.swap(media.mailbox.rgb24);
                w = media.mailbox.width;
                h = media.mailbox.height;
                media.mailbox.ready = false;
            }

            TerminalGeometry gCopy;
            bool barCopy = true, saverCopy = false, prefixCopy = false;
            {
                std::lock_guard<std::mutex> lock(geomMutex);
                gCopy = renderGeom;
                barCopy = renderShowBar;
                saverCopy = renderDataSaver;
                prefixCopy = renderPrefixArmed;
            }
            ++framesInWindow;
            if (fpsClock.elapsed() >= 1000) {
                displayedFps.store(int((framesInWindow * 1000) / qMax<qint64>(1, fpsClock.elapsed())));
                framesInWindow = 0;
                fpsClock.restart();
            }

            const QString barText = prefixCopy
                ? QStringLiteral(" [Ctrl+]]  Ctrl+]/q=quit  r=refresh  m=mute  s=saver  b=toggle bar  ]=send Ctrl+]")
                : QStringLiteral(" DeskPort | %1 | %2x%3 | %4 fps | %5%6%7 | Ctrl+] Ctrl+] quit")
                      .arg(host.name)
                      .arg(media.streamWidth.load()).arg(media.streamHeight.load())
                      .arg(displayedFps.load())
                      .arg(renderBackendName(backend))
                      .arg(saverCopy ? QStringLiteral(" | saver") : QString())
                      .arg(media.audioMuted.load() ? QStringLiteral(" | muted") : QString());

            const QByteArray payload = renderer.render(localRgb.data(), w, h, gCopy,
                                                       barCopy ? 1 : 0, barText, prefixCopy);
            if (!payload.isEmpty() && !writeTtySafe(payload)) {
                sink.quitRequested.store(true);
                break;
            }
        }
    });

    qint64 pendingResizeAt = 0;
    bool localLayoutDirty = false;
    QElapsedTimer escTimer;
    char inBuf[512];
    int exitCode = 0;
    bool takenOver = false;

    auto runCancellableTransition = [&](auto&& fn) -> bool {
        std::atomic<bool> cancelOp{false};
        std::atomic<bool> done{false};
        bool ok = false;
        std::unique_ptr<QThread> worker(QThread::create([&] {
            ok = fn(&cancelOp);
            done.store(true);
        }));
        worker->start();
        while (!done.load()) {
            if (tty.interrupted() || sink.quitRequested.load()) {
                cancelOp.store(true);
            }
            const int n = tty.readInput(inBuf, sizeof(inBuf), 25);
            if (n < 0) {
                sink.quitRequested.store(true);
                cancelOp.store(true);
            } else if (n > 0) {
                inputParser.feed(inBuf, n);
                if (sink.quitRequested.load()) cancelOp.store(true);
            }
        }
        worker->wait();
        if (cancelOp.load()) {
            sink.quitRequested.store(true);
            return true;
        }
        return ok;
    };

    while (!tty.interrupted() && !sink.quitRequested.load() && media.terminatedCode.load() == 0) {
        if (adaptive && adaptive->wasTakenOver(0)) {
            takenOver = true;
            if (error) *error = QStringLiteral("Session was taken over by another DeskPort client.");
            break;
        }

        const int n = tty.readInput(inBuf, sizeof(inBuf), 25);
        if (n < 0) break;
        if (n > 0) {
            inputParser.feed(inBuf, n);
            if (inputParser.hasPendingEscape()) escTimer.start();
        } else if (inputParser.hasPendingEscape() && escTimer.isValid() && escTimer.elapsed() >= 25) {
            inputParser.flushPendingEscape();
        }

        const int repW = sink.reportedPxW.exchange(0);
        const int repH = sink.reportedPxH.exchange(0);
        if (repW > 0 && repH > 0) {
            tty.updateProbedPixels(repW, repH);
            pendingResizeAt = QDateTime::currentMSecsSinceEpoch() + 250;
        }
        if (tty.takeResized()) {
            tty.requestPixelSizeQuery();
            pendingResizeAt = QDateTime::currentMSecsSinceEpoch() + 350;
        }
        if (sink.muteToggled.exchange(false)) media.audioMuted.store(!media.audioMuted.load());
        if (sink.statusBarToggled.exchange(false)) {
            // Toggling the local 1-row status bar rescales the local render target
            // in-place without tearing down the stream or resizing the remote display.
            showBar = !showBar;
            localLayoutDirty = true;
        }

        bool needRateReconnect = adaptive && adaptive->takeRateFallback();
        if (sink.dataSaverToggled.exchange(false)) {
            dataSaver = !dataSaver;
            media.minFrameIntervalMs.store(1000 / effectiveFps());
            {
                std::lock_guard<std::mutex> lock(geomMutex);
                renderDataSaver = dataSaver;
            }
            const auto requestedMedia = DeskPortStream::sessionMediaSettings(
                dataSaver, options.enableAudio, true, hostSessionSettings);
            const bool liveRate = adaptive && adaptive->liveRateSupported();
            if (!DeskPortStream::dataSaverNeedsReconnect(negotiatedMedia, requestedMedia, liveRate) && adaptive) {
                const int fullKbps = DeskPortStream::automaticBitrate(
                    negotiatedSize.width(), negotiatedSize.height(), effectiveFps(), false);
                const int cap = dataSaver
                    ? std::min(fullKbps, DeskPortStream::dataSaverBitrate(negotiatedSize.width(), negotiatedSize.height()))
                    : 0;
                adaptive->setRateCeiling(cap, dataSaver);
                media.bitrateKbps.store(cap > 0 ? cap : fullKbps);
                if (logEvents) qInfo() << "DeskPortTerm live dataSaver=" << dataSaver << "capKbps=" << cap;
            } else {
                needRateReconnect = true;
            }
        }
        if (needRateReconnect) {
            inputParser.releaseAll();
            sink.connected.store(false);
            QString resumeErr;
            const bool ok = runCancellableTransition([&](const std::atomic<bool>* cancel) {
                stopTerminalMedia();
                return beginAndStartMedia(true, &resumeErr, cancel);
            });
            if (sink.quitRequested.load() || tty.interrupted()) break;
            if (!ok) {
                if (error) *error = resumeErr;
                exitCode = 1;
                break;
            }
            sink.connected.store(true);
        }

        QByteArray prefixBarPayload;
        {
            std::lock_guard<std::mutex> lock(geomMutex);
            if (renderPrefixArmed != inputParser.prefixArmed()) {
                renderPrefixArmed = inputParser.prefixArmed();
                const QString text = renderPrefixArmed
                    ? QStringLiteral(" [Ctrl+]]  Ctrl+]/q=quit  r=refresh  m=mute  s=saver  b=toggle bar  ]=send Ctrl+]")
                    : QStringLiteral(" DeskPort | %1%2 | Ctrl+] Ctrl+] quit")
                          .arg(host.name, dataSaver ? QStringLiteral(" | saver") : QString());
                if (showBar) prefixBarPayload = encodeStatusBar(geom.rows, geom.cols, text, renderPrefixArmed);
            }
        }
        if (!prefixBarPayload.isEmpty()) writeTtySafe(prefixBarPayload);

        if (localLayoutDirty) {
            localLayoutDirty = false;
            geom = tty.queryGeometry();
            targetFrameSize(backend, geom, showBar ? 1 : 0, &rw, &rh, &videoRows);
            media.targetRenderW.store(rw);
            media.targetRenderH.store(rh);
            {
                std::lock_guard<std::mutex> lock(geomMutex);
                renderGeom = geom;
                renderShowBar = showBar;
                renderDataSaver = dataSaver;
            }
            inputParser.setViewport(geom.effectivePixelWidth(), geom.effectivePixelHeight(),
                                    geom.cols, videoRows, geom.rows, caps.sgrPixelMouse);
            if (!showBar) {
                writeTtySafe(QStringLiteral("\x1b[%1;1H\x1b[0m\x1b[2K").arg(geom.rows).toUtf8());
            } else {
                const QString text = QStringLiteral(" DeskPort | %1 | %2x%3 | %4 fps | %5%6%7 | Ctrl+] Ctrl+] quit")
                    .arg(host.name)
                    .arg(media.streamWidth.load()).arg(media.streamHeight.load())
                    .arg(displayedFps.load())
                    .arg(renderBackendName(backend))
                    .arg(dataSaver ? QStringLiteral(" | saver") : QString())
                    .arg(media.audioMuted.load() ? QStringLiteral(" | muted") : QString());
                writeTtySafe(encodeStatusBar(geom.rows, geom.cols, text, false));
            }
        }

        const bool forceRefresh = sink.refreshRequested.exchange(false);
        if (forceRefresh || (pendingResizeAt > 0 && QDateTime::currentMSecsSinceEpoch() >= pendingResizeAt)) {
            pendingResizeAt = 0;
            geom = tty.queryGeometry();
            targetFrameSize(backend, geom, showBar ? 1 : 0, &rw, &rh, &videoRows);
            media.targetRenderW.store(rw);
            media.targetRenderH.store(rh);
            {
                std::lock_guard<std::mutex> lock(geomMutex);
                renderGeom = geom;
                renderShowBar = showBar;
                renderDataSaver = dataSaver;
            }
            inputParser.setViewport(geom.effectivePixelWidth(), geom.effectivePixelHeight(),
                                    geom.cols, videoRows, geom.rows, caps.sgrPixelMouse);

            const QSize desiredDesktop = computeDesktopRequest(backend, geom, showBar ? 1 : 0, dataSaver);
            if (options.enableAdaptiveResize && adaptive && !adaptive->failed() &&
                (forceRefresh || desiredDesktop != negotiatedSize)) {
                inputParser.releaseAll();
                sink.connected.store(false);
                QString resumeErr;
                const bool ok = runCancellableTransition([&](const std::atomic<bool>* cancel) {
                    stopTerminalMedia();
                    if (cancel && cancel->load()) return false;
                    if (adaptive->resize(desiredDesktop, 1, [&] {
                        if (cancel && cancel->load()) adaptive->cancel(false);
                    })) {
                        if (!adaptive->negotiatedSize().isEmpty()) negotiatedSize = adaptive->negotiatedSize();
                        else negotiatedSize = desiredDesktop;
                    }
                    if (cancel && cancel->load()) return false;
                    return beginAndStartMedia(true, &resumeErr, cancel);
                });
                if (sink.quitRequested.load() || tty.interrupted()) break;
                if (!ok) {
                    if (error) *error = resumeErr;
                    exitCode = 1;
                    break;
                }
                sink.connected.store(true);
            }
        }
    }

    inputParser.releaseAll();
    sink.connected.store(false);
    stopRender.store(true);
    media.mailbox.cv.notify_all();
    if (renderThread.joinable()) renderThread.join();

    stopTerminalMedia();
    renderer.cleanup();
    if (!takenOver && media.terminatedCode.load() == 0) {
        quitTerminalApp(host, snap);
    }
    if (adaptive) {
        adaptive->release();
        adaptive.reset();
    }
    tty.leaveRawMode();
    if (options.enableAudio) SDL_QuitSubSystem(SDL_INIT_AUDIO);

    if (media.terminatedCode.load() != 0 && error && error->isEmpty()) {
        *error = QStringLiteral("Remote session ended (code %1).").arg(media.terminatedCode.load());
    }
    return exitCode;
}

} // namespace DeskPortTerm
