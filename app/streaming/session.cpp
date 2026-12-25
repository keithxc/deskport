#include "../backend/inputtestprofile.h"
#include "video/remotedecoder.h"
#include "../backend/sessionfailure.h"
#include "backend/diagnostics.h"
#include "connectionwait.h"
#include "resumewatchdog.h"
#include "resizetrace.h"
#include "windowvisibility.h"
#include "vieweractivity.h"
#include <QElapsedTimer>
#include <QHostInfo>
#include "session.h"
#include <QPointer>
#include "backend/hostalias.h"
#define DP_TRAFFIC_IMPLEMENTATION
#include "../../moonlight-common-c/traffic.h"
#include "backend/clipboardtraffic.h"
#ifdef Q_OS_MACOS
#include "backend/macdock.h"
#endif
#include "backend/sleepmonitor.h"
#include "backend/peerstore.h"
#include "backend/streambudget.h"
#include "backend/sessionwindowstate.h"
#include <QDataStream>
#include "backend/identitymanager.h"
#include <QStandardPaths>
#include "settings/streamingpreferences.h"
#include "streaming/streamutils.h"
#include "backend/richpresencemanager.h"

#include <Limelight.h>
#ifdef DESKPORT_ENABLE_TSNETKIT
#include "backend/tailscalemanager.h"
#endif
#include <SDL.h>
#include "utils.h"

#ifdef HAVE_FFMPEG
#include "video/ffmpeg.h"
#endif

#ifdef HAVE_SLVIDEO
#include "video/slvid.h"
#endif

#ifdef Q_OS_WIN32
// Scaling the icon down on Win32 looks dreadful, so render at lower res
#define ICON_SIZE 32
#else
#define ICON_SIZE 64
#endif

// HACK: Remove once proper Dark Mode support lands in SDL
#ifdef Q_OS_WIN32
#include <SDL_syswm.h>
#include <dwmapi.h>
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE_OLD
#define DWMWA_USE_IMMERSIVE_DARK_MODE_OLD 19
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#endif

#include "session-events.h"

#include <openssl/rand.h>

#include <QtEndian>
#include <QCoreApplication>
#include <QThreadPool>
#include <QSvgRenderer>
#include <QPainter>
#include <QImage>
#include <QGuiApplication>
#include <QCursor>
#include <QWindow>
#include <QScreen>

static void setDeskPortWindowIcon(SDL_Window* window)
{
#ifndef Q_OS_DARWIN
    // macOS has no per-window icon; SDL would replace the Dock icon instead.
    QSvgRenderer renderer(QString(":/res/deskport.svg"));
    QImage image(ICON_SIZE, ICON_SIZE, QImage::Format_RGBA8888);
    image.fill(0);
    QPainter painter(&image);
    renderer.render(&painter);
    painter.end();
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom((void*)image.constBits(),
                                                              image.width(), image.height(), 32,
                                                              4 * image.width(), SDL_PIXELFORMAT_RGBA32);
    if (surface != nullptr) {
        // SDL copies the pixels, so the surface can be released immediately.
        SDL_SetWindowIcon(window, surface);
        SDL_FreeSurface(surface);
    }
#else
    Q_UNUSED(window);
#endif
}

Session::Session(NvComputer* computer, NvApp& app, StreamingPreferences *preferences)
    : m_Preferences((preferences ? preferences : StreamingPreferences::get())->snapshot(computer->uuid, this, preferences != nullptr)),
      m_IsFullScreen(m_Preferences->windowMode != StreamingPreferences::WM_WINDOWED || !WMUtils::isRunningDesktopEnvironment()),
      m_Computer(computer),
      m_App(app),
      m_Window(nullptr),
      m_VideoDecoder(nullptr),
      m_DecoderLock(0),
      m_AudioMuted(false),
      m_QtWindow(nullptr),
      m_UnexpectedTermination(true), // Failure prior to streaming is unexpected
      m_InputHandler(nullptr),
      m_MouseEmulationRefCount(0),
      m_FlushingWindowEventsRef(0),
      m_AsyncConnectionSuccess(false),
      m_PortTestResults(0),
      m_OpusDecoder(nullptr),
      m_AudioRenderer(nullptr),
      m_AudioSampleCount(0),
      m_DropAudioEndTime(0)
{
    m_TrafficReceivedBase = DpTrafficReceived() + DeskPortTraffic::clipboardReceived().load(std::memory_order_relaxed);
    m_TrafficSentBase = DpTrafficSent() + DeskPortTraffic::clipboardSent().load(std::memory_order_relaxed);
    connect(this, &Session::transportCleanupFinished, this, [this] {
        m_Lifetime.cleanupFinished();
    }, Qt::QueuedConnection);
}

bool Session::initialize()
{
    m_DecoderProbes.clear();
    m_PrestartedAdaptiveTarget = {};
    m_PrestartedAdaptiveScale = 1;
    // Overlap control-channel mTLS + initial virtual-display request with local
    // SDL video and TransitionWindow startup when embedded canvas geometry is
    // already known.
    prestartAdaptiveDisplay();
#ifdef Q_OS_DARWIN
    if (qEnvironmentVariableIntValue("I_WANT_BUGGY_FULLSCREEN") == 0) {
        // If we have a notch and the user specified one of the two native display modes
        // (notched or notchless), override the fullscreen mode to ensure it works as expected.
        // - SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES=0 will place the video underneath the notch
        // - SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES=1 will place the video below the notch
        bool shouldUseFullScreenSpaces = m_Preferences->windowMode != StreamingPreferences::WM_FULLSCREEN;
        SDL_DisplayMode desktopMode;
        SDL_Rect safeArea;
        for (int displayIndex = 0; StreamUtils::getNativeDesktopMode(displayIndex, &desktopMode, &safeArea); displayIndex++) {
            // Check if this display has a notch (safeArea != desktopMode)
            if (desktopMode.h != safeArea.h || desktopMode.w != safeArea.w) {
                // Check if we're trying to stream at the full native resolution (including notch)
                if (m_Preferences->width == desktopMode.w && m_Preferences->height == desktopMode.h) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                "Overriding default fullscreen mode for native fullscreen resolution");
                    shouldUseFullScreenSpaces = false;
                    break;
                }
                else if (m_Preferences->width == safeArea.w && m_Preferences->height == safeArea.h) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                "Overriding default fullscreen mode for native safe area resolution");
                    shouldUseFullScreenSpaces = true;
                    break;
                }
            }
        }

        // Using modesetting on modern versions of macOS is extremely unreliable
        // and leads to hangs, deadlocks, and other nasty stuff. The only time
        // people seem to use it is to get the full screen on notched Macs,
        // which setting SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES=1 also accomplishes
        // with much less headache.
        //
        // https://github.com/moonlight-stream/moonlight-qt/issues/973
        // https://github.com/moonlight-stream/moonlight-qt/issues/999
        // https://github.com/moonlight-stream/moonlight-qt/issues/1211
        // https://github.com/moonlight-stream/moonlight-qt/issues/1218
        SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, shouldUseFullScreenSpaces ? "1" : "0");
    }
#endif

    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_VIDEO) failed: %s",
                     SDL_GetError());
        m_AdaptiveDisplay.reset();
        return false;
    }

    LiInitializeStreamConfiguration(&m_StreamConfig);
    m_StreamConfig.width = m_Preferences->width;
    m_StreamConfig.height = m_Preferences->height;
    restoreAdaptiveWindow();
    if (CanvasBridge::enabled()) m_IsFullScreen = CanvasBridge::fullscreen();

    int x, y, width, height;
    getWindowDimensions(x, y, width, height);

    // Negotiate from the mapped viewer, after the compositor has tiled it.
    // A hidden probe window has only the requested geometry and can otherwise
    // cause an immediate full reconnect as soon as the first frame arrives.
    if (!m_TransitionWindow && (m_Preferences->adaptiveResolution || CanvasBridge::enabled())) {
        Uint32 flags = SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN;
        if (!CanvasBridge::enabled() && !m_IsFullScreen && (m_AdaptiveMaximized ||
            (!m_RestoredWindow && m_QtWindow && (m_QtWindow->windowState() & Qt::WindowMaximized))))
            flags |= SDL_WINDOW_MAXIMIZED;
        const auto title = m_Computer->name.toUtf8();
        auto viewer = SDL_CreateWindow(title.constData(), x, y, width, height,
                                       flags | StreamUtils::getPlatformWindowFlags());
        if (!viewer) viewer = SDL_CreateWindow(title.constData(), x, y, width, height, flags);
        if (!viewer) { m_AdaptiveDisplay.reset(); SDL_QuitSubSystem(SDL_INIT_VIDEO); return false; }
        CanvasBridge::registerWindow(viewer);
        setDeskPortWindowIcon(viewer);
        if (!CanvasBridge::enabled() && m_IsFullScreen && m_ViewerRequested) SDL_SetWindowFullscreen(viewer, m_FullScreenFlag);
        m_TransitionWindow = std::make_shared<TransitionWindow>(viewer, tr("Connecting to desktop…"));
        if (!m_TransitionWindow->rendering()) {
            m_TransitionWindow.reset(); m_AdaptiveDisplay.reset(); SDL_QuitSubSystem(SDL_INIT_VIDEO); return false;
        }
        if (m_ViewerRequested) recallDesktopWindow(viewer);
        setViewerReady(true);
        ResizeSettler settling;
        const auto started = SDL_GetTicks();
        if (CanvasBridge::owns(viewer) && desktopWindowVisible(viewer)) {
            // The embedded shell canvas already published its mapped geometry;
            // seed the settler so a static window does not wait 500 ms before
            // requesting the remote mode. Any concurrent resize still resets it.
            pumpTransitionWindow();
            const auto initial = workspaceForWindow(viewer);
            if (initial.pixels.isValid()) {
                settling.settled(initial.pixels, initial.scale, SDL_GetTicks());
            }
        }
        while (!m_TransitionWindow->cancelled() && desktopWindowVisible(viewer) &&
               SDL_GetTicks() - started < 1500) {
            pumpTransitionWindow();
            const auto current = workspaceForWindow(viewer);
            if (settling.update(current.pixels, current.scale, SDL_GetTicks(), false)) break;
            if (!m_ThreadedExec) QCoreApplication::processEvents(QEventLoop::AllEvents, 2);
            SDL_Delay(10);
        }
        deskportResizeStage("viewer-geometry-ready");
        if (m_TransitionWindow->cancelled()) {
            m_TransitionWindow.reset(); m_AdaptiveDisplay.reset(); SDL_QuitSubSystem(SDL_INIT_VIDEO); return false;
        }
    }

    // Create a hidden window to use for decoder initialization tests
    SDL_Window* testWindow = SDL_CreateWindow("", x, y, width, height,
                                              SDL_WINDOW_HIDDEN | SDL_WINDOW_ALLOW_HIGHDPI | StreamUtils::getPlatformWindowFlags());
    if (!testWindow) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Failed to create test window with platform flags: %s",
                    SDL_GetError());

        testWindow = SDL_CreateWindow("", x, y, width, height, SDL_WINDOW_HIDDEN | SDL_WINDOW_ALLOW_HIGHDPI);
        if (!testWindow) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "Failed to create window for hardware decode test: %s",
                         SDL_GetError());
            m_AdaptiveDisplay.reset();
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            return false;
        }
    }

    if (!m_AdaptiveGeometry.isValid()) m_AdaptiveGeometry = QRect(x, y, width, height);
    initializeAdaptiveDisplay(m_TransitionWindow ? m_TransitionWindow->window() : testWindow,
        [this, testWindow](QSize target) {
            // Overlap local hardware-decoder capability probing and SDL gamepad
            // subsystem initialization with the host's network/virtual-display
            // round-trip. probeDecoder() caches by (window, display, vds, format,
            // w, h, fps), so the post-resize probe hits cache when selected == target.
            if (target.isValid() && !m_RecoveryCancelled &&
                (!m_TransitionWindow || !m_TransitionWindow->cancelled())) {
                const int probeFormat =
                    m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_H264
                        ? (m_Preferences->enableYUV444 ? VIDEO_FORMAT_H264_HIGH8_444 : VIDEO_FORMAT_H264)
                    : m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_AV1
                        ? (m_Preferences->enableYUV444
                               ? (m_Preferences->enableHdr ? VIDEO_FORMAT_AV1_HIGH10_444 : VIDEO_FORMAT_AV1_HIGH8_444)
                               : (m_Preferences->enableHdr ? VIDEO_FORMAT_AV1_MAIN10 : VIDEO_FORMAT_AV1_MAIN8))
                        : (m_Preferences->enableYUV444
                               ? (m_Preferences->enableHdr ? VIDEO_FORMAT_H265_REXT10_444 : VIDEO_FORMAT_H265_REXT8_444)
                               : (m_Preferences->enableHdr ? VIDEO_FORMAT_H265_MAIN10 : VIDEO_FORMAT_H265));
                probeDecoder(testWindow, m_Preferences->videoDecoderSelection,
                             probeFormat, target.width(), target.height(), m_Preferences->fps);
                if (m_TransitionWindow) pumpTransitionWindow();
                if (!m_ThreadedExec) QCoreApplication::processEvents(QEventLoop::AllEvents, 2);
            }
            if (!m_RecoveryCancelled && (!m_TransitionWindow || !m_TransitionWindow->cancelled()) &&
                !s_InputSubsystemsRetained) {
                s_InputSubsystemsRetained = SdlInputHandler::preinitializeSubsystems(*m_Preferences);
            }
        });
    if (m_SessionAdmissionFailed) {
        Diagnostics::instance().record("client", "DeskPort failure stage=session-prepare code=" + m_SessionTopologyError);
        emit displayLaunchError(m_SessionTakenOver
            ? tr("This connection was taken over by another device.")
            : DeskPortSessionFailure::message(m_SessionTopologyError));
        SDL_DestroyWindow(testWindow); SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return false;
    }
    if (m_Preferences->displayPolicy != 0 && !m_AdaptiveDisplay) {
        emit displayLaunchError(tr("The selected virtual screen mode is unavailable. Update the host or choose another mode."));
        SDL_DestroyWindow(testWindow); SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return false;
    }

    deskportResizeStage("probe-begin");
    qInfo() << "Server GPU:" << m_Computer->gpuModel;
    qInfo() << "Server GFE version:" << m_Computer->gfeVersion;

    LiInitializeVideoCallbacks(&m_VideoCallbacks);
    m_VideoCallbacks.setup = drSetup;

    m_StreamConfig.fps = m_Preferences->fps;
    const int initialMode = DeskPortStream::normalizeStreamingMode(m_Preferences->streamingMode, m_Preferences->dataSaver);
    m_NegotiatedMediaSettings = DeskPortStream::sessionMediaSettingsForMode(
        initialMode, m_Preferences->remoteAudio, m_Preferences->smartStreaming, m_Preferences->framePacing);
    m_AutomaticKbps = DeskPortStream::automaticBitrate(m_StreamConfig.width, m_StreamConfig.height,
                                                       m_StreamConfig.fps, m_Preferences->enableYUV444);
    m_LiveRateNegotiated = m_AdaptiveDisplay && m_AdaptiveDisplay->liveRateSupported();
    // A host with live ceilings negotiates the full budget once. Only saver
    // switches with unchanged audio/cadence options can change the ceiling live.
    m_StreamConfig.bitrate = DeskPortStream::sessionBitrate(m_Preferences->smartStreaming,
                                                            m_Preferences->dataSaver && !m_LiveRateNegotiated,
                                                            m_Preferences->bitrateKbps, m_StreamConfig.width,
                                                            m_StreamConfig.height, m_StreamConfig.fps,
                                                            m_Preferences->enableYUV444);
    m_RateCapKbps = 0;
    if (m_LiveRateNegotiated && m_Preferences->dataSaver) {
        const int cap = std::min(m_StreamConfig.bitrate, DeskPortStream::dataSaverBitrate(m_StreamConfig.width, m_StreamConfig.height));
        if (cap < m_StreamConfig.bitrate) m_RateCapKbps = cap;
    }
    m_LiveRateCapKbps.store(m_RateCapKbps, std::memory_order_relaxed);
    m_DataSaverActive.store(m_Preferences->dataSaver, std::memory_order_relaxed);
    if (m_AdaptiveDisplay)
        m_AdaptiveDisplay->beginRateStream(m_RateCapKbps, m_Preferences->dataSaver, m_Preferences->isGameMode());

#ifndef STEAM_LINK
    // Opt-in to all encryption features if we detect that the platform
    // has AES cryptography acceleration instructions and more than 2 cores.
    if (StreamUtils::hasFastAes() && SDL_GetCPUCount() > 2) {
        m_StreamConfig.encryptionFlags = ENCFLG_ALL;
    }
    else {
        // Enable audio encryption as long as we're not on Steam Link.
        // That hardware can hardly handle Opus decoding at all.
        m_StreamConfig.encryptionFlags = ENCFLG_AUDIO;
    }
#endif

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Video bitrate: %d kbps",
                m_StreamConfig.bitrate);

    RAND_bytes(reinterpret_cast<unsigned char*>(m_StreamConfig.remoteInputAesKey),
               sizeof(m_StreamConfig.remoteInputAesKey));

    // Only the first 4 bytes are populated in the RI key IV
    RAND_bytes(reinterpret_cast<unsigned char*>(m_StreamConfig.remoteInputAesIv), 4);

    switch (m_Preferences->audioConfig)
    {
    case StreamingPreferences::AC_STEREO:
        m_StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_STEREO;
        break;
    case StreamingPreferences::AC_51_SURROUND:
        m_StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_51_SURROUND;
        break;
    case StreamingPreferences::AC_71_SURROUND:
        m_StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_71_SURROUND;
        break;
    }

    LiInitializeAudioCallbacks(&m_AudioCallbacks);
    m_AudioCallbacks.init = arInit;
    m_AudioCallbacks.cleanup = arCleanup;
    m_AudioCallbacks.decodeAndPlaySample = arDecodeAndPlaySample;
    m_AudioCallbacks.capabilities = getAudioRendererCapabilities(m_StreamConfig.audioConfiguration);

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Audio channel count: %d",
                CHANNEL_COUNT_FROM_AUDIO_CONFIGURATION(m_StreamConfig.audioConfiguration));
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Audio channel mask: %X",
                CHANNEL_MASK_FROM_AUDIO_CONFIGURATION(m_StreamConfig.audioConfiguration));

    // Start with all codecs and profiles in priority order
    m_SupportedVideoFormats.append(VIDEO_FORMAT_AV1_HIGH10_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_AV1_MAIN10);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H265_REXT10_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H265_MAIN10);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_AV1_HIGH8_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_AV1_MAIN8);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H265_REXT8_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H265);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H264_HIGH8_444);
    m_SupportedVideoFormats.append(VIDEO_FORMAT_H264);

    switch (m_Preferences->videoCodecConfig)
    {
    case StreamingPreferences::VCC_AUTO:
    {
        // Codecs are checked in order of ascending decode complexity to ensure
        // the the deprioritized list prefers lighter codecs for software decoding

        // H.264 is already the lowest priority codec, so we don't need to do
        // any probing for deprioritization for it here.

        auto hevcDA = getDecoderAvailability(testWindow,
                                             m_Preferences->videoDecoderSelection,
                                             m_Preferences->enableYUV444 ?
                                                 (m_Preferences->enableHdr ? VIDEO_FORMAT_H265_REXT10_444 : VIDEO_FORMAT_H265_REXT8_444) :
                                                 (m_Preferences->enableHdr ? VIDEO_FORMAT_H265_MAIN10 : VIDEO_FORMAT_H265),
                                             m_StreamConfig.width,
                                             m_StreamConfig.height,
                                             m_StreamConfig.fps);
        if (hevcDA == DecoderAvailability::None && m_Preferences->enableHdr) {
            // Remove all 10-bit HEVC profiles
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_H265 & VIDEO_FORMAT_MASK_10BIT);

            // Check if we have 10-bit AV1 support
            auto av1DA = getDecoderAvailability(testWindow,
                                                m_Preferences->videoDecoderSelection,
                                                m_Preferences->enableYUV444 ? VIDEO_FORMAT_AV1_HIGH10_444 : VIDEO_FORMAT_AV1_MAIN10,
                                                m_StreamConfig.width,
                                                m_StreamConfig.height,
                                                m_StreamConfig.fps);
            if (av1DA == DecoderAvailability::None) {
                // Remove all 10-bit AV1 profiles
                m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_AV1 & VIDEO_FORMAT_MASK_10BIT);

                // There are no available 10-bit profiles, so reprobe for 8-bit HEVC
                // and we'll proceed as normal for an SDR streaming scenario.
                SDL_assert(!(m_SupportedVideoFormats & VIDEO_FORMAT_MASK_10BIT));
                hevcDA = getDecoderAvailability(testWindow,
                                                m_Preferences->videoDecoderSelection,
                                                m_Preferences->enableYUV444 ? VIDEO_FORMAT_H265_REXT8_444 : VIDEO_FORMAT_H265,
                                                m_StreamConfig.width,
                                                m_StreamConfig.height,
                                                m_StreamConfig.fps);
            }
        }

        // Prefer HEVC whenever this client can decode it, even in software: it
        // keeps quality at lower bitrates and has no 4096-pixel encoder limit.
        if (hevcDA == DecoderAvailability::None) {
            m_SupportedVideoFormats.deprioritizeByMask(VIDEO_FORMAT_MASK_H265);
        }

#if 0
        // TODO: Determine if AV1 is better depending on the decoder
        if (getDecoderAvailability(testWindow,
                                   m_Preferences->videoDecoderSelection,
                                   m_Preferences->enableYUV444 ?
                                        (m_Preferences->enableHdr ? VIDEO_FORMAT_AV1_HIGH10_444 : VIDEO_FORMAT_AV1_HIGH8_444) :
                                        (m_Preferences->enableHdr ? VIDEO_FORMAT_AV1_MAIN10 : VIDEO_FORMAT_AV1_MAIN8),
                                   m_StreamConfig.width,
                                   m_StreamConfig.height,
                                   m_StreamConfig.fps) != DecoderAvailability::Hardware) {
            // Deprioritize AV1 unless we can't hardware decode HEVC and have HDR enabled.
            // We want to keep AV1 at the top of the list for HDR with software decoding
            // because dav1d is higher performance than FFmpeg's HEVC software decoder.
            if (hevcDA == DecoderAvailability::Hardware || !m_Preferences->enableHdr) {
                m_SupportedVideoFormats.deprioritizeByMask(VIDEO_FORMAT_MASK_AV1);
            }
        }
#else
        // Deprioritize AV1 unless we can't hardware decode HEVC and have HDR enabled.
        // We want to keep AV1 at the top of the list for HDR with software decoding
        // because dav1d is higher performance than FFmpeg's HEVC software decoder.
        if (hevcDA == DecoderAvailability::Hardware || !m_Preferences->enableHdr) {
            m_SupportedVideoFormats.deprioritizeByMask(VIDEO_FORMAT_MASK_AV1);
        }
#endif

#ifdef Q_OS_DARWIN
        {
            // Prior to GFE 3.11, GFE did not allow us to constrain
            // the number of reference frames, so we have to fixup the SPS
            // to allow decoding via VideoToolbox on macOS. Since we don't
            // have fixup code for HEVC, just avoid it if GFE is too old.
            QVector<int> gfeVersion = NvHTTP::parseQuad(m_Computer->gfeVersion);
            if (gfeVersion.isEmpty() || // Very old versions don't have GfeVersion at all
                    gfeVersion[0] < 3 ||
                    (gfeVersion[0] == 3 && gfeVersion[1] < 11)) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Disabling HEVC on macOS due to old GFE version");
                m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_H265);
            }
        }
#endif
        break;
    }
    case StreamingPreferences::VCC_FORCE_H264:
        m_SupportedVideoFormats.removeByMask(~VIDEO_FORMAT_MASK_H264);
        break;
    case StreamingPreferences::VCC_FORCE_HEVC:
    case StreamingPreferences::VCC_FORCE_HEVC_HDR_DEPRECATED:
        m_SupportedVideoFormats.removeByMask(~VIDEO_FORMAT_MASK_H265);
        break;
    case StreamingPreferences::VCC_FORCE_AV1:
        // We'll try to fall back to HEVC first if AV1 fails. We'd rather not fall back
        // straight to H.264 if the user asked for AV1 and the host doesn't support it.
        m_SupportedVideoFormats.removeByMask(~(VIDEO_FORMAT_MASK_AV1 | VIDEO_FORMAT_MASK_H265));
        break;
    }

    // NB: Since deprioritization puts codecs in reverse order (at the bottom of the list),
    // we want to deprioritize for the most critical attributes last to ensure they are the
    // lowest priority codecs during server negotiation. Here we do that with YUV 4:4:4 and
    // HDR to ensure we never pick a codec profile that doesn't meet the user's requirement
    // if we can avoid it.

    // Mask off YUV 4:4:4 codecs if the option is not enabled
    if (!m_Preferences->enableYUV444) {
        m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_YUV444);
    }
    else {
        // Deprioritize YUV 4:2:0 codecs if the user wants YUV 4:4:4
        //
        // NB: Since this happens first before deprioritizing HDR, we will
        // pick a YUV 4:4:4 profile instead of a 10-bit profile if they
        // aren't both available together for any codec.
        m_SupportedVideoFormats.deprioritizeByMask(~VIDEO_FORMAT_MASK_YUV444);
    }

    // Mask off 10-bit codecs if HDR is not enabled
    if (!m_Preferences->enableHdr) {
        m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_10BIT);
    }
    else {
        // Deprioritize 8-bit codecs if HDR is enabled
        m_SupportedVideoFormats.deprioritizeByMask(~VIDEO_FORMAT_MASK_10BIT);
    }

    switch (m_Preferences->windowMode)
    {
    default:
    case StreamingPreferences::WM_FULLSCREEN_DESKTOP:
        // Only use full-screen desktop mode if we're running a desktop environment
        if (WMUtils::isRunningDesktopEnvironment()) {
            m_FullScreenFlag = SDL_WINDOW_FULLSCREEN_DESKTOP;
            break;
        }
        // Fall-through
    case StreamingPreferences::WM_FULLSCREEN:
#ifdef Q_OS_DARWIN
        if (qEnvironmentVariableIntValue("I_WANT_BUGGY_FULLSCREEN") == 0) {
            // Don't use "real" fullscreen on macOS by default. See comments above.
            m_FullScreenFlag = SDL_WINDOW_FULLSCREEN_DESKTOP;
        }
        else {
            m_FullScreenFlag = SDL_WINDOW_FULLSCREEN;
        }
#else
        m_FullScreenFlag = SDL_WINDOW_FULLSCREEN;
#endif
        break;
    }

#if !SDL_VERSION_ATLEAST(2, 0, 11)
    // HACK: Using a full-screen window breaks mouse capture on the Pi's LXDE
    // GUI environment. Force the session to use windowed mode (which won't
    // really matter anyway because the MMAL renderer always draws full-screen).
    if (qgetenv("DESKTOP_SESSION") == "LXDE-pi") {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Forcing windowed mode on LXDE-Pi");
        m_FullScreenFlag = 0;
    }
#endif

    // Check for validation errors/warnings and emit
    // signals for them, if appropriate
    const QSize negotiatedSize(m_StreamConfig.width, m_StreamConfig.height);
    bool ret = validateLaunch(testWindow);
    if (negotiatedSize != QSize(m_StreamConfig.width, m_StreamConfig.height) &&
        m_AdaptiveDisplay && !m_AdaptiveDisplay->admissionRequired()) m_AdaptiveDisplay.reset();

    deskportResizeStage("probe-end");
    if (ret) {
        // Video format is now locked in
        m_StreamConfig.supportedVideoFormats = m_SupportedVideoFormats.front();

        // Populate decoder-dependent properties.
        // Must be done after validateLaunch() since m_StreamConfig is finalized.
        ret = populateDecoderProperties(testWindow);
    }

    SDL_DestroyWindow(testWindow);

    if (!ret) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return false;
    }

    return true;
}

void Session::emitLaunchWarning(QString text)
{
    // The user already saw this warning when the session started. An
    // adaptive resize must not pause the picture for another 3.5 seconds.
    if (m_AdaptiveResume) {
        qInfo() << "Launch warning (adaptive resume):" << text;
        return;
    }

    // Emit the warning to the UI
    emit displayLaunchWarning(text);

    // Warnings are informational; the UI owns their display lifetime.

}

bool Session::validateLaunch(SDL_Window* testWindow)
{
    if (!m_Computer->isSupportedServerVersion) {
        emit displayLaunchError(tr("The version of GeForce Experience on %1 is not supported by this build of Moonlight. You must update Moonlight to stream from %1.").arg(m_Computer->name));
        return false;
    }

    if (m_Preferences->absoluteMouseMode && !m_App.isAppCollectorGame) {
        emitLaunchWarning(tr("Your selection to enable remote desktop mouse mode may cause problems in games."));
    }

    if (m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_FORCE_SOFTWARE) {
        emitLaunchWarning(tr("Your settings selection to force software decoding may cause poor streaming performance."));
    }

    if (m_SupportedVideoFormats & VIDEO_FORMAT_MASK_AV1) {
        if (m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & SCM_MASK_AV1) == 0) {
            if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_AV1) {
                emitLaunchWarning(tr("Your host software or GPU doesn't support encoding AV1."));
            }

            // Moonlight-common-c will handle this case already, but we want
            // to set this explicitly here so we can do our hardware acceleration
            // check below.
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_AV1);
        }
        else if (!m_Preferences->enableHdr && // HDR is checked below
                 m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_AUTO && // Force hardware decoding checked below
                 m_Preferences->videoCodecConfig != StreamingPreferences::VCC_AUTO && // Auto VCC is already checked in initialize()
                 getDecoderAvailability(testWindow,
                                        m_Preferences->videoDecoderSelection,
                                        VIDEO_FORMAT_AV1_MAIN8,
                                        m_StreamConfig.width,
                                        m_StreamConfig.height,
                                        m_StreamConfig.fps) != DecoderAvailability::Hardware) {
            emitLaunchWarning(tr("Using software decoding due to your selection to force AV1 without GPU support. This may cause poor streaming performance."));
        }
    }

    if (m_SupportedVideoFormats & VIDEO_FORMAT_MASK_H265) {
        // Sunshine reports HEVC support only after an encoder probe, which it
        // defers until a launch or repeats after a display change. Keep HEVC
        // for it: the RTSP DESCRIBE after launch is authoritative, and
        // moonlight-common-c falls back to H.264 when the host lacks HEVC.
        if (m_Computer->maxLumaPixelsHEVC == 0 && m_Computer->isNvidiaServerSoftware) {
            if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_HEVC) {
                emitLaunchWarning(tr("Your host PC doesn't support encoding HEVC."));
            }

            // Moonlight-common-c will handle this case already, but we want
            // to set this explicitly here so we can do our hardware acceleration
            // check below.
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_H265);
        }
        else if (!m_Preferences->enableHdr && // HDR is checked below
                 m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_AUTO && // Force hardware decoding checked below
                 m_Preferences->videoCodecConfig != StreamingPreferences::VCC_AUTO && // Auto VCC is already checked in initialize()
                 getDecoderAvailability(testWindow,
                                        m_Preferences->videoDecoderSelection,
                                        VIDEO_FORMAT_H265,
                                        m_StreamConfig.width,
                                        m_StreamConfig.height,
                                        m_StreamConfig.fps) != DecoderAvailability::Hardware) {
            emitLaunchWarning(tr("Using software decoding due to your selection to force HEVC without GPU support. This may cause poor streaming performance."));
        }
    }

    if (!(m_SupportedVideoFormats & VIDEO_FORMAT_MASK_H265) &&
            m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_AUTO &&
            getDecoderAvailability(testWindow,
                                   m_Preferences->videoDecoderSelection,
                                   VIDEO_FORMAT_H264,
                                   m_StreamConfig.width,
                                   m_StreamConfig.height,
                                   m_StreamConfig.fps) != DecoderAvailability::Hardware) {

        if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_H264) {
            emitLaunchWarning(tr("Using software decoding due to your selection to force H.264 without GPU support. This may cause poor streaming performance."));
        }
        else {
            if (m_Computer->maxLumaPixelsHEVC == 0 &&
                    getDecoderAvailability(testWindow,
                                           m_Preferences->videoDecoderSelection,
                                           VIDEO_FORMAT_H265,
                                           m_StreamConfig.width,
                                           m_StreamConfig.height,
                                           m_StreamConfig.fps) == DecoderAvailability::Hardware) {
                emitLaunchWarning(tr("Your host PC and client PC don't support the same video codecs. This may cause poor streaming performance."));
            }
            else {
                emitLaunchWarning(tr("Your client GPU doesn't support H.264 decoding. This may cause poor streaming performance."));
            }
        }
    }

    if (m_Preferences->enableHdr) {
        if (m_Preferences->videoCodecConfig == StreamingPreferences::VCC_FORCE_H264) {
            emitLaunchWarning(tr("HDR is not supported using the H.264 codec."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_10BIT);
        }
        else if (!(m_SupportedVideoFormats & VIDEO_FORMAT_MASK_10BIT)) {
            emitLaunchWarning(tr("This PC's GPU doesn't support 10-bit HEVC or AV1 decoding for HDR streaming."));
        }
        // Check that the server GPU supports HDR
        else if (m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & SCM_MASK_10BIT) == 0) {
            emitLaunchWarning(tr("Your host PC doesn't support HDR streaming."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_10BIT);
        }
        else if (m_Preferences->videoCodecConfig != StreamingPreferences::VCC_AUTO) { // Auto was already checked during init
            bool displayedHdrSoftwareDecodeWarning = false;

            // Check that the available HDR-capable codecs on the client and server are compatible
            if (m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & SCM_AV1_MAIN10)) {
                auto da = getDecoderAvailability(testWindow,
                                                 m_Preferences->videoDecoderSelection,
                                                 VIDEO_FORMAT_AV1_MAIN10,
                                                 m_StreamConfig.width,
                                                 m_StreamConfig.height,
                                                 m_StreamConfig.fps);
                if (da == DecoderAvailability::None) {
                    emitLaunchWarning(tr("This PC's GPU doesn't support AV1 Main10 decoding for HDR streaming."));
                    m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_AV1_MAIN10);
                }
                else if (da == DecoderAvailability::Software &&
                           m_Preferences->videoDecoderSelection != StreamingPreferences::VDS_FORCE_SOFTWARE &&
                           !displayedHdrSoftwareDecodeWarning) {
                    emitLaunchWarning(tr("Using software decoding due to your selection to force HDR without GPU support. This may cause poor streaming performance."));
                    displayedHdrSoftwareDecodeWarning = true;
                }
            }
            if (m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & SCM_HEVC_MAIN10)) {
                auto da = getDecoderAvailability(testWindow,
                                                 m_Preferences->videoDecoderSelection,
                                                 VIDEO_FORMAT_H265_MAIN10,
                                                 m_StreamConfig.width,
                                                 m_StreamConfig.height,
                                                 m_StreamConfig.fps);
                if (da == DecoderAvailability::None) {
                    emitLaunchWarning(tr("This PC's GPU doesn't support HEVC Main10 decoding for HDR streaming."));
                    m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_H265_MAIN10);
                }
                else if (da == DecoderAvailability::Software &&
                         m_Preferences->videoDecoderSelection != StreamingPreferences::VDS_FORCE_SOFTWARE &&
                         !displayedHdrSoftwareDecodeWarning) {
                    emitLaunchWarning(tr("Using software decoding due to your selection to force HDR without GPU support. This may cause poor streaming performance."));
                    displayedHdrSoftwareDecodeWarning = true;
                }
            }
        }

        // Check for compatibility between server and client codecs
        if ((m_SupportedVideoFormats & VIDEO_FORMAT_MASK_10BIT) && // Ignore this check if we already failed one above
            !(m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport) & VIDEO_FORMAT_MASK_10BIT)) {
            emitLaunchWarning(tr("Your host PC and client PC don't support the same HDR video codecs."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_10BIT);
        }
    }

    if (m_Preferences->enableYUV444) {
        if (!(m_Computer->serverCodecModeSupport & SCM_MASK_YUV444)) {
            emitLaunchWarning(tr("Your host PC doesn't support YUV 4:4:4 streaming."));
            m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_YUV444);
        }
        else {
            m_SupportedVideoFormats.removeByMask(~m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport));

            if (!m_SupportedVideoFormats.isEmpty() &&
                !(m_SupportedVideoFormats.front() & VIDEO_FORMAT_MASK_YUV444)) {
                emitLaunchWarning(tr("Your host PC doesn't support YUV 4:4:4 streaming for selected video codec."));
            }
            else if (m_Preferences->videoDecoderSelection != StreamingPreferences::VDS_FORCE_SOFTWARE) {
                while (!m_SupportedVideoFormats.isEmpty() &&
                       (m_SupportedVideoFormats.front() & VIDEO_FORMAT_MASK_YUV444) &&
                       getDecoderAvailability(testWindow,
                                              m_Preferences->videoDecoderSelection,
                                              m_SupportedVideoFormats.front(),
                                              m_StreamConfig.width,
                                              m_StreamConfig.height,
                                              m_StreamConfig.fps) != DecoderAvailability::Hardware) {
                    if (m_Preferences->videoDecoderSelection == StreamingPreferences::VDS_FORCE_HARDWARE) {
                        m_SupportedVideoFormats.removeFirst();
                    }
                    else {
                        emitLaunchWarning(tr("Using software decoding due to your selection to force YUV 4:4:4 without GPU support. This may cause poor streaming performance."));
                        break;
                    }
                }
                if (!m_SupportedVideoFormats.isEmpty() &&
                    !(m_SupportedVideoFormats.front() & VIDEO_FORMAT_MASK_YUV444)) {
                    emitLaunchWarning(tr("This PC's GPU doesn't support YUV 4:4:4 decoding for selected video codec."));
                }
            }
        }
    }

    if (m_StreamConfig.width >= 3840) {
        // Only allow 4K on GFE 3.x+
        if (m_Computer->gfeVersion.isEmpty() || m_Computer->gfeVersion.startsWith("2.")) {
            emitLaunchWarning(tr("GeForce Experience 3.0 or higher is required for 4K streaming."));

            m_StreamConfig.width = 1920;
            m_StreamConfig.height = 1080;
        }
    }

    // Test if audio works at the specified audio configuration
    bool audioTestPassed = testAudio(m_StreamConfig.audioConfiguration);

    // Gracefully degrade to stereo if surround sound doesn't work
    if (!audioTestPassed && CHANNEL_COUNT_FROM_AUDIO_CONFIGURATION(m_StreamConfig.audioConfiguration) > 2) {
        audioTestPassed = testAudio(AUDIO_CONFIGURATION_STEREO);
        if (audioTestPassed) {
            m_StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_STEREO;
            emitLaunchWarning(tr("Your selected surround sound setting is not supported by the current audio device."));
        }
    }

    // If nothing worked, warn the user that audio will not work
    if (!audioTestPassed) {
        emitLaunchWarning(tr("Failed to open audio device. Audio will be unavailable during this session."));
    }

    // Initial launches warn about missing mappings. Resize continuations still
    // initialize the real input handler (including hotplug) below; repeating this
    // throwaway controller discovery only delays every resize.
    if (!m_AdaptiveResume && !SdlInputHandler::getUnmappedGamepads().isEmpty()) {
        emitLaunchWarning(tr("An attached gamepad has no mapping and won't be usable. Visit the Moonlight help to resolve this."));
    }

    // Extended profiles require the host's exact profile bit. Main8 support
    // does not imply Main10, and one HDR codec does not qualify another one.
    const int knownHostProfiles = SCM_MASK_H264 | SCM_MASK_HEVC | SCM_MASK_AV1;
    const int hostProfiles = m_SupportedVideoFormats.maskByServerCodecModes(m_Computer->serverCodecModeSupport & knownHostProfiles);
    m_SupportedVideoFormats.removeByMask((VIDEO_FORMAT_MASK_10BIT | VIDEO_FORMAT_MASK_YUV444 | VIDEO_FORMAT_MASK_AV1) & ~hostProfiles);

    // If we removed all codecs with the checks above, use H.264 as the codec of last resort.
    if (m_SupportedVideoFormats.empty()) {
        m_SupportedVideoFormats.append(VIDEO_FORMAT_H264);
    }

    // Hardware H.264 encoders (VideoToolbox, NVENC, AMF, QSV) reject frames with
    // any dimension over 4096, which leaves the stream black. Prefer any other
    // codec the host and client share, even with software decoding.
    if ((m_StreamConfig.width > 4096 || m_StreamConfig.height > 4096) &&
        (m_SupportedVideoFormats & ~VIDEO_FORMAT_MASK_H264)) {
        m_SupportedVideoFormats.removeByMask(VIDEO_FORMAT_MASK_H264);
    }

    // NVENC will fail to initialize when any dimension exceeds 4096 using:
    // - H.264 on all versions of NVENC
    // - HEVC prior to Pascal
    //
    // However, if we aren't using Nvidia hosting software, don't assume anything about
    // encoding capabilities by using HEVC Main 10 support. It will likely be wrong.
    if ((m_StreamConfig.width > 4096 || m_StreamConfig.height > 4096) && m_Computer->isNvidiaServerSoftware) {
        // Pascal added support for 8K HEVC encoding support. Maxwell 2 could encode HEVC but only up to 4K.
        // We can't directly identify Pascal, but we can look for HEVC Main10 which was added in the same generation.
        if (m_Computer->maxLumaPixelsHEVC == 0 || !(m_Computer->serverCodecModeSupport & SCM_HEVC_MAIN10)) {
            emit displayLaunchError(tr("Your host PC's GPU doesn't support streaming video resolutions over 4K."));
            return false;
        }
        else if ((m_SupportedVideoFormats & ~VIDEO_FORMAT_MASK_H264) == 0) {
            emit displayLaunchError(tr("Video resolutions over 4K are not supported by the H.264 codec."));
            return false;
        }
    }

    // Probe the exact final profile, including HDR/4:4:4 and SDR fallback.
    // Earlier preference probes can describe another codec (notably AV1 after
    // HEVC Main10 fails); a capability bit cannot substitute for a real decoder.
    const bool qualified = m_SupportedVideoFormats.qualify([&](int format) {
        const auto availability = getDecoderAvailability(testWindow,
            m_Preferences->videoDecoderSelection, format,
            m_StreamConfig.width, m_StreamConfig.height, m_StreamConfig.fps);
        if (availability != DecoderAvailability::None &&
            (m_Preferences->videoDecoderSelection != StreamingPreferences::VDS_FORCE_HARDWARE ||
             availability == DecoderAvailability::Hardware)) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Qualified video profile: 0x%x, decoder=%s, requested_hdr=%d (active HDR follows host metadata)",
                format, availability == DecoderAvailability::Hardware ? "hardware" : "software",
                m_Preferences->enableHdr);
            return true;
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Rejecting unavailable video decoder profile: 0x%x", format);
        return false;
    });
    if (!qualified) {
        emit displayLaunchError(tr("Unable to initialize video decoder. Please check your streaming settings and try again."));
        return false;
    }

    return true;
}

class DeferredSessionCleanupTask : public QRunnable
{
public:
    DeferredSessionCleanupTask(Session* session) :
        m_Session(session) {}

private:
    virtual ~DeferredSessionCleanupTask() override
    {
        // Allow another session to start now that we're cleaned up
        {
            QMutexLocker lock(&Session::s_ActiveSessionLock);
            Session::s_ActiveSession = nullptr;
            ++Session::s_ConnectionGeneration;
        }
        Session::s_ActiveSessionSemaphore.release();

        // Notify that the session is ready to be cleaned up
        emit m_Session->transportCleanupFinished();
    }

    void run() override
    {
        // Only quit the running app if our session terminated gracefully
        bool shouldQuit =
                !m_Session->adaptiveRestartPending() &&
                !m_Session->m_SystemSleep &&
                !m_Session->m_UnexpectedTermination &&
                m_Session->m_Preferences->quitAppAfter;

        // Notify the UI
        if (shouldQuit) {
            emit m_Session->quitStarting();
        }
        else {
            emit m_Session->sessionFinished(m_Session->m_PortTestResults);
        }

        // The video decoder must already be destroyed, since it could
        // try to interact with APIs that can only be called between
        // LiStartConnection() and LiStopConnection().
        SDL_assert(m_Session->m_VideoDecoder == nullptr);

        // Finish cleanup of the connection state
        LiStopConnection();
        if (m_Session->adaptiveRestartPending()) deskportResizeStage("stop-end");
        if (!m_Session->adaptiveRestartPending()) {
            QMutexLocker lock(&Session::s_ActiveSessionLock);
            m_Session->m_AdaptiveDisplay.reset();
        }

        // Perform a best-effort app quit
        if (shouldQuit) {
            NvHTTP http(m_Session->m_Computer);

            // Logging is already done inside NvHTTP
            try {
                http.quitApp();
            } catch (const GfeHttpResponseException&) {
            } catch (const QtNetworkReplyException&) {
            }

            // Session is finished now
            emit m_Session->sessionFinished(m_Session->m_PortTestResults);
        }
    }

    Session* m_Session;
};

class AsyncConnectionStartThread : public QThread
{
public:
    AsyncConnectionStartThread(Session* session) :
        QThread(nullptr),
        m_Session(session)
    {
        setObjectName("Async Conn Start");
    }

    void run() override
    {
        m_Session->m_AsyncConnectionSuccess = m_Session->startConnectionAsync();
    }

    Session* m_Session;
};

// Called in a non-main thread
// The host is resuming a desktop it is already running. Failing after two
// minutes of a blank transition window is worse than failing quickly and
// leaving the user at the device list, where reconnecting resumes the session.
#define ADAPTIVE_RESUME_TIMEOUT_MS 15000

bool Session::startConnectionAsync()
{
    if (m_RecoveryCancelled) return false;

    // The UI should have ensured the old game was already quit
    // if we decide to stream a different game.
    Q_ASSERT(m_Computer->currentGameId == 0 ||
             m_Computer->currentGameId == m_App.id);

    bool enableGameOptimizations;
    if (m_Computer->isNvidiaServerSoftware) {
        // GFE will set all settings to 720p60 if it doesn't recognize
        // the chosen resolution. Avoid that by disabling SOPS when it
        // is not streaming a supported resolution.
        enableGameOptimizations = false;
        for (const NvDisplayMode &mode : m_Computer->displayModes) {
            if (mode.width == m_StreamConfig.width &&
                    mode.height == m_StreamConfig.height) {
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "Found host supported resolution: %dx%d",
                            mode.width, mode.height);
                enableGameOptimizations = m_Preferences->gameOptimizations;
                break;
            }
        }
    }
    else {
        // Always send SOPS to Sunshine because we may repurpose the
        // option to control whether the display mode is adjusted
        enableGameOptimizations = m_Preferences->gameOptimizations;
    }

    QString rtspSessionUrl;
    NvAddress streamAddress;

    try {
        NvHTTP http(m_Computer);
#ifdef Q_OS_WIN
        // Qt can resolve local names that Winsock's narrow getaddrinfo() does
        // not resolve. Use one numeric endpoint for the authenticated launch
        // and media connection, rather than resolving the name a second time.
        const NvAddress endpoint = http.address();
        if (QHostAddress(endpoint.address()).isNull()) {
            const QHostInfo resolved = QHostInfo::fromName(endpoint.address());
            if (resolved.error() != QHostInfo::NoError || resolved.addresses().isEmpty()) {
                emit displayLaunchError(resolved.errorString());
                return false;
            }
            QHostAddress selected = resolved.addresses().first();
            for (const QHostAddress& candidate : resolved.addresses()) {
                if (candidate.protocol() == QAbstractSocket::IPv4Protocol) {
                    selected = candidate;
                    break;
                }
            }
            http.setAddress(NvAddress(selected, endpoint.port()));
        }
#endif
        streamAddress = http.address();
        http.setCancellationFlag(&m_RecoveryCancelled);
        deskportResizeStage("resume-request");
        bool resume = m_AdaptiveResume || m_ManualResume || m_Computer->currentGameId != 0;
        for (int attempt = 0; ; ++attempt) {
            (void)attempt;
            try {
                const int verifiedSessionSettings = m_Computer->deskportSessionSettingsVerified
                    ? (m_Computer->deskportSessionSettings ? 1 : 0) : -1;
                m_HostRtspKeepAlive = false;
                http.startApp(resume ? "resume" : "launch",
                              m_Computer->isNvidiaServerSoftware,
                              m_App.id, &m_StreamConfig,
                              enableGameOptimizations,
                              m_Preferences->playAudioOnHost,
                              m_InputHandler->getAttachedGamepadMask(),
                              !m_Preferences->multiController,
                              rtspSessionUrl,
                              m_RecoveryDeadline ? qBound(1, int(m_RecoveryDeadline - QDateTime::currentMSecsSinceEpoch()), ADAPTIVE_RESUME_TIMEOUT_MS) : m_AdaptiveResume ? ADAPTIVE_RESUME_TIMEOUT_MS : 0,
                              m_Preferences->remoteAudio, m_Preferences->remoteInput, m_Preferences->smartStreaming,
                              m_Preferences->dataSaver, m_RateCapKbps, &m_HostSessionSettings,
                              m_Preferences->isGameMode(), verifiedSessionSettings, &m_HostRtspKeepAlive);
                const int launchMode = DeskPortStream::normalizeStreamingMode(m_Preferences->streamingMode, m_Preferences->dataSaver);
                m_NegotiatedMediaSettings = DeskPortStream::sessionMediaSettingsForMode(
                    launchMode, m_Preferences->remoteAudio, m_Preferences->smartStreaming, m_Preferences->framePacing,
                    m_HostSessionSettings);
                break;
            } catch (const GfeHttpResponseException& e) {
                // A replacement supervisor has admitted this controller, but
                // its fresh Sunshine process has no application to resume.
                // Retry launch once, only for this precise authenticated reply
                // during bounded recovery, while our new admission is alive.
                if (resume && m_RecoveryDeadline && !m_RecoveryCancelled &&
                    QDateTime::currentMSecsSinceEpoch() < m_RecoveryDeadline &&
                    m_AdaptiveDisplay && !m_AdaptiveDisplay->failed() &&
                    !m_AdaptiveDisplay->resumeToken().isEmpty() &&
                    e.getStatusCode() == 503 && e.toQString().startsWith("No running app to resume")) {
                    resume = false;
                    continue;
                }
#ifdef Q_OS_WIN
                // A newly recreated host display may be acknowledged before
                // its capture backend is ready. Only retry this pre-stream
                // failure, preserving the same authenticated display lease.
                if (attempt >= 3 || !m_AdaptiveDisplay || m_RecoveryCancelled ||
                    e.getStatusCode() != 503 ||
                    !e.toQString().startsWith("Failed to initialize video capture/encoding.")) throw;
                for (int tick = 0; tick < 5; ++tick) {
                    if (m_RecoveryCancelled || (m_RecoveryDeadline &&
                        QDateTime::currentMSecsSinceEpoch() >= m_RecoveryDeadline)) throw;
                    QThread::msleep(100);
                }
#else
                throw;
#endif
            }
        }
        deskportResizeStage("resume-response");
    } catch (const GfeHttpResponseException& e) {
        if (m_RecoveryCancelled) return false;
        if (e.getStatusCode() == 409 && e.toQString().startsWith("Another device owns this DeskPort session")) {
            const bool takenOver = m_AdaptiveDisplay && m_AdaptiveDisplay->wasTakenOver(500);
            Diagnostics::instance().record("client", "DeskPort failure stage=stream-launch code=busy");
            emit displayLaunchError(takenOver
                ? tr("This connection was taken over by another device.")
                : DeskPortSessionFailure::message(QStringLiteral("busy")));
            return false;
        }
        // Fast route changes can re-admit this controller via resumeToken
        // before Sunshine's old dead ENet socket times out. Retry only while
        // this controller still holds the exclusive admitted lease.
        if (e.getStatusCode() == 409 && e.toQString().startsWith("The previous stream is still active") &&
            m_RecoveryDeadline && m_AdaptiveDisplay && !m_AdaptiveDisplay->failed() &&
            m_AdaptiveDisplay->retryable() && !m_AdaptiveDisplay->resumeToken().isEmpty()) {
            scheduleNetworkRecovery();
            emit displayLaunchError(DeskPortSessionFailure::message(QStringLiteral("busy")));
            return false;
        }
        if (e.getStatusCode() == 503 && e.toQString().startsWith("Failed to initialize video capture/encoding.")) {
            Diagnostics::instance().record("client", "DeskPort failure stage=stream-launch code=capture-encoder-failed");
            emit displayLaunchError(DeskPortSessionFailure::message("capture-encoder-failed"));
        } else emit displayLaunchError(tr("Host returned error: %1").arg(e.toQString()));
        return false;
    } catch (const QtNetworkReplyException& e) {
        if (m_RecoveryCancelled) return false;
        if (m_RecoveryDeadline && (e.getError() == QNetworkReply::TimeoutError ||
            e.getError() == QNetworkReply::RemoteHostClosedError || e.getError() == QNetworkReply::TemporaryNetworkFailureError ||
            e.getError() == QNetworkReply::NetworkSessionFailedError || e.getError() == QNetworkReply::UnknownNetworkError ||
            e.getError() == QNetworkReply::ConnectionRefusedError || e.getError() == QNetworkReply::HostNotFoundError)) scheduleNetworkRecovery();
        if (m_AdaptiveResume) {
            qWarning() << "Adaptive resize resume failed:" << e.toQString();
            emit displayLaunchError(tr("The host did not resume the desktop at the new size. Connect again to continue where you left off."));
        }
        else emit displayLaunchError(e.toQString());
        return false;
    }

    QByteArray hostnameStr = streamAddress.address().toLatin1();
    QByteArray siAppVersion = m_Computer->appVersion.toLatin1();

    SERVER_INFORMATION hostInfo = {};
    hostInfo.address = hostnameStr.data();
    hostInfo.serverInfoAppVersion = siAppVersion.data();
    hostInfo.serverCodecModeSupport = m_Computer->serverCodecModeSupport;

    // Older GFE versions didn't have this field
    QByteArray siGfeVersion;
    if (!m_Computer->gfeVersion.isEmpty()) {
        siGfeVersion = m_Computer->gfeVersion.toLatin1();
    }
    if (!siGfeVersion.isEmpty()) {
        hostInfo.serverInfoGfeVersion = siGfeVersion.data();
    }

    // Older GFE and Sunshine versions didn't have this field
    QByteArray rtspSessionUrlStr;
    if (!rtspSessionUrl.isEmpty()) {
        rtspSessionUrlStr = rtspSessionUrl.toLatin1();
        hostInfo.rtspSessionUrl = rtspSessionUrlStr.data();
    }
    hostInfo.rtspKeepAlive = m_HostRtspKeepAlive;

    if (m_Preferences->packetSize != 0) {
        // Override default packet size and remote streaming detection
        // NB: Using STREAM_CFG_AUTO will cap our packet size at 1024 for remote hosts.
        m_StreamConfig.streamingRemotely = STREAM_CFG_LOCAL;
        m_StreamConfig.packetSize = m_Preferences->packetSize;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Using custom packet size: %d bytes",
                    m_Preferences->packetSize);
    }
    else {
        // Keep video packets small enough for constrained VPN/mobile paths.
        // 896 is 16-byte aligned, as required by moonlight-common-c, and leaves
        // room for RTP, encryption, UDP/IP and tunnel encapsulation overhead.
        m_StreamConfig.packetSize = 896;

        // getActiveAddressReachability() does network I/O, so we only attempt to check
        // reachability if we've already contacted the PC successfully.
        switch (m_Computer->getActiveAddressReachability()) {
        case NvComputer::RI_LAN:
            // This address is on-link, so treat it as a local address
            // even if it's not in RFC 1918 space or it's an IPv6 address.
            m_StreamConfig.streamingRemotely = STREAM_CFG_LOCAL;
            break;
        case NvComputer::RI_VPN:
            // Keep the small-packet default on VPN routes too.
            // Treat it as remote even if the target address is in RFC 1918 address space.
            m_StreamConfig.streamingRemotely = STREAM_CFG_REMOTE;
            break;
        default:
            // Keep conservative remote behavior when reachability is unknown.
            // AUTO in moonlight-common-c replaces the requested packet size
            // with 1024/1184 on public routes, undoing our smaller default.
            m_StreamConfig.streamingRemotely = STREAM_CFG_REMOTE;
            break;
        }
    }

    // If the user has chosen YUV444 without adjusting the bitrate but the host doesn't
    // support YUV444 streaming, use the default non-444 bitrate for the stream instead.
    // This should provide equivalent image quality for YUV420 as the stream would have
    // had if the host supported YUV444 (though obviously with 4:2:0 subsampling).
    // If the user has adjusted the bitrate from default, we'll assume they really wanted
    // that value and not second guess them.
    if (m_Preferences->enableYUV444 &&
        !(m_StreamConfig.supportedVideoFormats & VIDEO_FORMAT_MASK_YUV444) &&
        m_StreamConfig.bitrate == StreamingPreferences::getDefaultBitrate(m_StreamConfig.width,
                                                                          m_StreamConfig.height,
                                                                          m_StreamConfig.fps,
                                                                          true)) {
        m_StreamConfig.bitrate = StreamingPreferences::getDefaultBitrate(m_StreamConfig.width,
                                                                         m_StreamConfig.height,
                                                                         m_StreamConfig.fps,
                                                                         false);
    }

    if (m_RecoveryCancelled) return false;
#ifdef DESKPORT_ENABLE_TSNETKIT
    TailscaleManager::setActiveStreamHost(streamAddress.address());
    LiSetEndpointMapper(
        [](void*, const char* remoteHost, uint16_t remotePort, bool isUdp,
           char* outHost, uint32_t outHostCap, uint16_t* outPort) -> bool {
            if (!remoteHost || !remoteHost[0] || !remotePort || !outHost || outHostCap < 16 || !outPort) return false;
            const QString host = QString::fromUtf8(remoteHost);
            if (!isUdp) {
                QString mapped;
                uint16_t port = 0;
                if (!TailscaleManager::resolveTcp(host, remotePort, &mapped, &port)) return false;
                const QByteArray utf = mapped.toUtf8();
                if (static_cast<uint32_t>(utf.size()) + 1 > outHostCap) return false;
                memcpy(outHost, utf.constData(), static_cast<size_t>(utf.size()) + 1);
                *outPort = port;
                return true;
            }
            const uint16_t localPort = TailscaleManager::openUdpForward(host, remotePort);
            if (localPort == 0) return false;
            memcpy(outHost, "127.0.0.1", 10);
            *outPort = localPort;
            return true;
        },
        [](void*, uint16_t mappedPort) {
            TailscaleManager::closeUdpForward(mappedPort);
        },
        nullptr);
#endif
    int err = LiStartConnection(&hostInfo, &m_StreamConfig, &k_ConnCallbacks,
                                &m_VideoCallbacks, &m_AudioCallbacks,
                                NULL, 0, NULL, 0);
    if (err != 0) {
        // We already displayed an error dialog in the stage failure
        // listener.
        return false;
    }

    const uint32_t hostFlags = LiGetHostFeatureFlags();
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Host feature flags: 0x%x (native pen/touch=%d)",
                hostFlags,
                (hostFlags & LI_FF_PEN_TOUCH_EVENTS) ? 1 : 0);

    emit connectionStarted();
    return true;
}

class ExecThread : public QThread
{
public:
    ExecThread(Session* session) :
        QThread(nullptr),
        m_Session(session)
    {
        setObjectName("Session Exec");
    }

    void run() override
    {
        m_Session->execInternal();
    }

    Session* m_Session;
};

void Session::exec(QWindow* qtWindow)
{
    if (m_ExecRequested) return;
    // Preserve the session object and cancellation while no transport is active.
    // The recovery budget begins after wake/unlock, never during a long sleep.
    if (!m_RecoveryCancelled && (m_ClientBlocked || SleepMonitor::asleep() || ScreenLockMonitor::locked())) {
        m_LifecycleQuiet = true;
        m_ViewerRequested = false;
        if (m_RecoveryDeadline) { m_SystemResume = true; m_RecoveryAttempt = 0; }
        QPointer<QWindow> window(qtWindow);
        QTimer::singleShot(100, this, [this, window] { exec(window); });
        return;
    }
    if (m_SystemResume) { m_RecoveryDeadline = QDateTime::currentMSecsSinceEpoch() + DeskPortRecovery::WindowMs; m_SystemResume = false; }
    m_ExecRequested = true;
    // The SDL owner pumps a retained window from here on.
    if (m_TransitionTimer) { m_TransitionTimer->stop(); m_TransitionTimer->deleteLater(); m_TransitionTimer = nullptr; }
    if (!m_Lifetime.beginExec()) {
        emit displayLaunchError(tr("Another connection is still active. Wait for it to finish."));
        emit sessionFinished(0);
        emit transportCleanupFinished();
        return;
    }
    m_QtWindow = qtWindow;
    m_ClientScreens.clear();
    m_ClientWayland = QGuiApplication::platformName().startsWith("wayland");
    for (auto screen : QGuiApplication::screens()) {
        const qreal scale = qtWindow && qtWindow->screen() == screen ? qtWindow->devicePixelRatio() : screen->devicePixelRatio();
        m_ClientScreens.append({screen->name(), screen->geometry().topLeft(), screen->size(), scale});
    }
    if (qtWindow) m_ClientDefaultScale = qtWindow->devicePixelRatio();

    // Use a separate thread for the streaming session on X11 or Wayland
    // to ensure we don't stomp on Qt's GL context. This breaks when using
    // the Qt EGLFS backend, so we will restrict this to X11
    m_ThreadedExec = WMUtils::isRunningX11() || WMUtils::isRunningWayland();

    const auto finished = [this] {
        // SDL has released its window. Qt owns transition animation while
        // transport cleanup completes; lifetime waits for both completions.
        if (m_TransitionWindow && adaptiveRestartPending()) pumpTransitionWindowBetweenSessions();
        m_Lifetime.endExec();
    };
    if (m_ThreadedExec) {
        auto worker = new ExecThread(this);
        auto cancellation = new QTimer(this);
        connect(cancellation, &QTimer::timeout, this, [this] {
            if (m_RecoveryCancelled || (m_RecoveryDeadline && !m_StreamStartedAt && QDateTime::currentMSecsSinceEpoch() >= m_RecoveryDeadline)) {
                m_RecoveryCancelled = true; LiInterruptConnection();
            }
        });
        connect(worker, &QThread::finished, this, [finished, cancellation] {
            cancellation->stop(); cancellation->deleteLater();
            finished();
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        cancellation->start(10);
        worker->start();
        return;
    }
    // Cocoa and Windows SDL window operations still require the UI thread.
    execInternal();
    finished();
}

void Session::execInternal()
{
    // Complete initialization in this deferred context to avoid
    // calling expensive functions in the constructor (during the
    // process of loading the StreamSegue).
    //
    // NB: This initializes the SDL video subsystem, so it must be
    // called on the main thread.
    deskportResizeStage("initialize-begin");
    const bool recoveryExpired = !m_RecoveryCancelled && m_RecoveryDeadline &&
        QDateTime::currentMSecsSinceEpoch() >= m_RecoveryDeadline;
    if (recoveryExpired) {
        Diagnostics::instance().record("client", "DeskPort failure stage=session-prepare code=timeout");
        emit displayLaunchError(DeskPortSessionFailure::message(QStringLiteral("timeout")));
    }
    const bool initialized = !m_RecoveryCancelled && !recoveryExpired && (!m_TransitionWindow || !m_TransitionWindow->cancelled()) && initialize();
    if (!initialized || (m_TransitionWindow && m_TransitionWindow->cancelled())) {
        const bool continueSleep = m_SystemSleep && adaptiveRestartPending();
        if (initialized) SDL_QuitSubSystem(SDL_INIT_VIDEO);
        m_TransitionWindow.reset();
        releaseRetainedInputSubsystems();
        m_AdaptiveNextSize = {};
        if (!continueSleep) m_AdaptiveDisplay.reset();
        emit sessionFinished(0);
        emit transportCleanupFinished();
        return;
    }

    // Wait for any old session to finish cleanup
    s_ActiveSessionSemaphore.acquire();

    // We're now active
    {
        QMutexLocker lock(&s_ActiveSessionLock);
        s_ActiveSession = this;
    }

    // Initialize the gamepad code with our preferences
    // NB: m_InputHandler must be initialize before starting the connection.
    deskportResizeStage("input-init-begin");
    m_InputHandler = new SdlInputHandler(*m_Preferences, m_StreamConfig.width, m_StreamConfig.height);
    releaseRetainedInputSubsystems();
    deskportResizeStage("input-init-end");

    int x, y, width, height;
    getWindowDimensions(x, y, width, height);

#ifdef STEAM_LINK
    // We need a little delay before creating the window or we will trigger some kind
    // of graphics driver bug on Steam Link that causes a jagged overlay to appear in
    // the top right corner randomly.
    SDL_Delay(500);
#endif

    // Request at least 8 bits per color for GL
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);

    // We always want a resizable window with High DPI enabled
    Uint32 defaultWindowFlags = SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN;
    if ((m_AdaptiveResume || m_RestoredWindow) && !m_IsFullScreen && m_AdaptiveMaximized) defaultWindowFlags |= SDL_WINDOW_MAXIMIZED;

    // If we're starting in windowed mode and the Moonlight GUI is maximized or
    // minimized, match that with the streaming window.
    if (!m_AdaptiveResume && !m_RestoredWindow && !m_IsFullScreen && m_QtWindow != nullptr) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
        // Qt 5.10+ can propagate multiple states together
        if (m_QtWindow->windowStates() & Qt::WindowMaximized) {
            defaultWindowFlags |= SDL_WINDOW_MAXIMIZED;
        }
        if (m_QtWindow->windowStates() & Qt::WindowMinimized) {
            defaultWindowFlags |= SDL_WINDOW_MINIMIZED;
        }
#else
        // Qt 5.9 only supports a single state at a time
        if (m_QtWindow->windowState() == Qt::WindowMaximized) {
            defaultWindowFlags |= SDL_WINDOW_MAXIMIZED;
        }
        else if (m_QtWindow->windowState() == Qt::WindowMinimized) {
            defaultWindowFlags |= SDL_WINDOW_MINIMIZED;
        }
#endif
    }

    // We use only the computer name on macOS to match Apple conventions where the
    // app name is featured in the menu bar and the document name is in the title bar.
#ifdef Q_OS_DARWIN
    std::string windowName = QString(m_Computer->name).toStdString();
#else
    std::string windowName = QString(m_Computer->name + " - DeskPort").toStdString();
#endif

    const bool hadTransitionWindow = bool(m_TransitionWindow);
    // The loading window shown during connection continues the same picture
    // and message rather than switching to a plain "connecting" state.
    QImage transitionBackdrop;
    QString transitionLabel = tr("Connecting to desktop…");
    if (m_TransitionWindow) {
        transitionBackdrop = m_TransitionWindow->backdrop();
        transitionLabel = m_TransitionWindow->label();
        m_Window = m_TransitionWindow->takeWindow();
        m_TransitionWindow.reset();
        qInfo() << "Adaptive display retained client window:" << SDL_GetWindowID(m_Window);
    }
    else m_Window = SDL_CreateWindow(windowName.c_str(),
                                x,
                                y,
                                width,
                                height,
                                defaultWindowFlags | StreamUtils::getPlatformWindowFlags());
    if (!m_Window) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "SDL_CreateWindow() failed with platform flags: %s",
                    SDL_GetError());

        m_Window = SDL_CreateWindow(windowName.c_str(),
                                    x,
                                    y,
                                    width,
                                    height,
                                    defaultWindowFlags);
        if (!m_Window) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "SDL_CreateWindow() failed: %s",
                         SDL_GetError());

            delete m_InputHandler;
            m_InputHandler = nullptr;
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            QThreadPool::globalInstance()->start(new DeferredSessionCleanupTask(this));
            return;
        }
    }

    // HACK: Remove once proper Dark Mode support lands in SDL
#ifdef Q_OS_WIN32
    if (m_QtWindow != nullptr) {
        BOOL darkModeEnabled;

        // Query whether dark mode is enabled for our Qt window (which tracks the OS dark mode state)
        if (FAILED(DwmGetWindowAttribute((HWND)m_QtWindow->winId(), DWMWA_USE_IMMERSIVE_DARK_MODE, &darkModeEnabled, sizeof(darkModeEnabled))) &&
            FAILED(DwmGetWindowAttribute((HWND)m_QtWindow->winId(), DWMWA_USE_IMMERSIVE_DARK_MODE_OLD, &darkModeEnabled, sizeof(darkModeEnabled)))) {
            darkModeEnabled = FALSE;
        }

        SDL_SysWMinfo info;
        SDL_VERSION(&info.version);

        if (SDL_GetWindowWMInfo(m_Window, &info) && info.subsystem == SDL_SYSWM_WINDOWS) {
            // If dark mode is enabled, propagate that to our SDL window
            if (darkModeEnabled) {
                if (FAILED(DwmSetWindowAttribute(info.info.win.window, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkModeEnabled, sizeof(darkModeEnabled)))) {
                    DwmSetWindowAttribute(info.info.win.window, DWMWA_USE_IMMERSIVE_DARK_MODE_OLD, &darkModeEnabled, sizeof(darkModeEnabled));
                }

                // Toggle non-client rendering off and back on to ensure dark mode takes effect on Windows 10.
                // DWM doesn't seem to correctly invalidate the non-client area after enabling dark mode.
                DWMNCRENDERINGPOLICY ncPolicy = DWMNCRP_DISABLED;
                DwmSetWindowAttribute(info.info.win.window, DWMWA_NCRENDERING_POLICY, &ncPolicy, sizeof(ncPolicy));
                ncPolicy = DWMNCRP_ENABLED;
                DwmSetWindowAttribute(info.info.win.window, DWMWA_NCRENDERING_POLICY, &ncPolicy, sizeof(ncPolicy));
            }
        }
    }
#endif

    // Establish a real, recallable loading window before host launch/RTSP can
    // block. The SDL owner keeps pumping it even on Linux's exec worker.
    if (!CanvasBridge::enabled() && m_IsFullScreen && m_ViewerRequested) SDL_SetWindowFullscreen(m_Window, m_FullScreenFlag);
    m_TransitionWindow = std::make_shared<TransitionWindow>(m_Window, transitionLabel, transitionBackdrop);
    m_Window = nullptr;
    if (!m_TransitionWindow->rendering()) {
        emit displayLaunchError(tr("Unable to display the connection window."));
        m_TransitionWindow.reset();
        delete m_InputHandler;
        m_InputHandler = nullptr;
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        QThreadPool::globalInstance()->start(new DeferredSessionCleanupTask(this));
        return;
    }
    if (!hadTransitionWindow) {
        if (m_ViewerRequested) recallDesktopWindow(m_TransitionWindow->window());
        else SDL_HideWindow(m_TransitionWindow->window());
    }
    setViewerReady(true);

    AsyncConnectionStartThread asyncConnThread(this);
    waitForDesktopConnection(asyncConnThread, [this] { pumpTransitionWindow(); }, !m_ThreadedExec, [this] {
        if (m_TransitionWindow->cancelled() || m_RecoveryCancelled ||
            (m_RecoveryDeadline && QDateTime::currentMSecsSinceEpoch() >= m_RecoveryDeadline)) {
            m_RecoveryCancelled = true;
            LiInterruptConnection();
        }
    });
    // If the connection failed, clean up and abort the connection.
    if (!m_AsyncConnectionSuccess || m_RecoveryCancelled || (m_TransitionWindow && m_TransitionWindow->cancelled())) {
        setViewerReady(false);
        m_TransitionWindow.reset();
        delete m_InputHandler;
        m_InputHandler = nullptr;
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        QThreadPool::globalInstance()->start(new DeferredSessionCleanupTask(this));
        return;
    }

    m_Window = m_TransitionWindow->takeWindow();
    m_TransitionWindow.reset();

    if (CanvasBridge::owns(m_Window)) CanvasBridge::waiting(false);

    m_InputHandler->setWindow(m_Window);

    // This must be called before entering full-screen mode on Windows
    // or our icon will not persist when toggling to windowed mode
    setDeskPortWindowIcon(m_Window);

    // Update the window display mode based on our current monitor
    // for if/when we enter full-screen mode.
    updateOptimalWindowDisplayMode();

    // Enter full screen if requested
    if (!CanvasBridge::enabled() && m_IsFullScreen && m_ViewerRequested) {
        SDL_SetWindowFullscreen(m_Window, m_FullScreenFlag);
    }

    // The loading window already received its first ENTER/SHOWN events. Capture
    // only after decoder creation, and only if the user still wants this window.
    bool needsPostDecoderCreationCapture = true;

    // Native text input is enabled only by the input handler while routing
    // to a visible, focused viewer with the opt-in local text mode.
    SDL_StopTextInput();

    // Disable the screen saver if requested
    if (m_Preferences->keepAwake) {
        SDL_DisableScreenSaver();
    }

    // Hide Qt's fake mouse cursor on EGLFS systems
    if (QGuiApplication::platformName() == "eglfs") {
        QGuiApplication::setOverrideCursor(QCursor(Qt::BlankCursor));
    }

    // Set timer resolution to 1 ms on Windows for greater
    // sleep precision and more accurate callback timing.
    SDL_SetHint(SDL_HINT_TIMER_RESOLUTION, "1");

    {
        // Reusing a visible window produces no SHOWN event. Trigger decoder setup
        // explicitly after disposing the temporary loading renderer.
        SDL_Event resizeEvent {}; resizeEvent.type = SDL_WINDOWEVENT;
        resizeEvent.window.windowID = SDL_GetWindowID(m_Window);
        resizeEvent.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
        SDL_GetWindowSize(m_Window, &resizeEvent.window.data1, &resizeEvent.window.data2);
        SDL_PushEvent(&resizeEvent);
    }
    int currentDisplayIndex = SDL_GetWindowDisplayIndex(m_Window);

    // Now that we're about to stream, any SDL_QUIT event is expected
    // unless it comes from the connection termination callback where
    // (m_UnexpectedTermination is set back to true).
    m_UnexpectedTermination = false;
    m_StreamStartedAt = QDateTime::currentMSecsSinceEpoch();

    // Start rich presence to indicate we're in game
    RichPresenceManager presence(*m_Preferences, m_App.name);

    // Toggle the stats overlay if requested by the user
    m_OverlayManager.setOverlayState(Overlay::OverlayDebug, m_Preferences->showPerformanceOverlay);

    if (m_ViewerRequested) initializeClipboard();

    // SDL owns streaming input, but Qt must continue servicing tray actions,
    // peer TLS connections, host supervision and single-instance activation.
    QElapsedTimer serviceEvents; serviceEvents.start();
    QString clipboardStatus;
    SDL_Event event;
    const auto showControlCenter = [this] {
        m_ViewerRequested = false;
        if (m_QtWindow) QMetaObject::invokeMethod(m_QtWindow, "showDevicesDuringSession", Qt::AutoConnection);
        m_InputHandler->suspendInput();
        reportViewerFocus(false);
        hideViewerWindow();
        m_Clipboard.reset();
    };
    m_InputDispatching = true;
    CanvasBridge::inputEnabled(m_ViewerRequested);
    // Pause the host's video only after the viewer has stayed hidden for a
    // while. Hiding and showing it again in quick succession, such as repeated
    // tray clicks, then never waits for the stream to resume.
    ViewerActivity activity;
    WindowVisibility visibility(m_Window);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Viewer visibility: %s", visibility.capability());
    QElapsedTimer activityClock; activityClock.start();
    ResumeWatchdog resumeWatchdog;
    bool initialRateChecked = false;
    bool gamepadAttached = SDL_NumJoysticks() > 0;
    for (;;) {
        if (!m_ThreadedExec && serviceEvents.elapsed() >= 20) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 2);
            serviceEvents.restart();
        }
        CanvasBridge::synchronize(m_Window);
        if (CanvasBridge::owns(m_Window)) m_IsFullScreen = CanvasBridge::fullscreen();
        // Hidden from the tray or closed, or the screen is locked.
        const bool screenLocked = m_ClientBlocked || ScreenLockMonitor::locked() || SleepMonitor::asleep();
        if (screenLocked && m_ViewerRequested.exchange(false)) {
            m_InputHandler->raiseAllKeys();
            m_InputHandler->suspendInput();
            m_Clipboard.reset();
            hideViewerWindow();
            emit presentationHidden();
        }
        activity.update(m_ViewerRequested, screenLocked || visibility.unavailable(),
                        CanvasBridge::flags(m_Window) & SDL_WINDOW_INPUT_FOCUS, activityClock.elapsed());
        if (activity.takeInputChange()) {
            if (!activity.available()) {
                m_InputHandler->suspendInput();
                reportViewerFocus(false);
                m_ResizeSettler.reset();
            } else {
                m_InputHandler->resumeInput();
                const bool focused = CanvasBridge::flags(m_Window) & SDL_WINDOW_INPUT_FOCUS;
                reportViewerFocus(focused);
                if (focused) m_InputHandler->notifyFocusGained();
            }
        }
        updateAudioPlayback(activity.audioMuted(m_Preferences->remoteAudio, m_Preferences->muteOnFocusLoss));
        CanvasBridge::inputEnabled(activity.available());
        if (m_AdaptiveDisplay && LiHasVideoKeyFrame()) {
            const bool paused = activity.videoPaused(activityClock.elapsed());
            if (!initialRateChecked) {
                initialRateChecked = true;
                m_AdaptiveDisplay->markRateStreamReady();
            }
            m_AdaptiveDisplay->setVideoPaused(paused);
            switch (resumeWatchdog.update(paused, m_VideoUnitsSubmitted, QDateTime::currentMSecsSinceEpoch())) {
            case ResumeWatchdog::Action::RequestKeyFrame:
                qWarning() << "DeskPort video resume recovery: no frame after resume; requesting a key frame";
                LiRequestIdrFrame();
                break;
            case ResumeWatchdog::Action::Reconnect:
                qWarning() << "DeskPort video resume recovery: still no frame; reconnecting";
                requestReconnect();
                break;
            case ResumeWatchdog::Action::None:
                break;
            }
        }
        if (m_AdaptiveDisplay && m_AdaptiveDisplay->takeRateFallback()) requestReconnect();
        if (m_Clipboard && m_ViewerRequested) {
            m_Clipboard->tick();
            if (m_Clipboard->status() != clipboardStatus) {
                clipboardStatus = m_Clipboard->status();
                m_OverlayManager.updateOverlayText(Overlay::OverlayStatusUpdate, clipboardStatus.toUtf8().constData());
                m_OverlayManager.setOverlayState(Overlay::OverlayStatusUpdate, !clipboardStatus.isEmpty());
            }
        }
        if (m_RecoveryCancelled) { m_NetworkRetry = false; goto DispatchDeferredCleanup; }
        if (m_AdaptiveDisplay && (m_Preferences->displayPolicy != 0 || m_AdaptiveDisplay->admissionRequired()) && m_AdaptiveDisplay->failed()) {
            const bool takenOver = m_AdaptiveDisplay->wasTakenOver();
            if (!takenOver) scheduleNetworkRecovery();
            if (!m_TerminationReported.exchange(true))
                emit displayLaunchError(takenOver
                    ? tr("This connection was taken over by another device.")
                    : tr("Virtual screen control ended. Reconnect to apply the selected mode."));
            goto DispatchDeferredCleanup;
        }
        if (m_AdaptiveDisplay && m_AdaptiveDisplay->takeLeaveFullscreen()) leaveFullscreen();
        if (applyPendingDesktopAdjustment()) goto DispatchDeferredCleanup;
        if (activity.available() && checkAdaptiveResize()) goto DispatchDeferredCleanup;
        const bool canvasViewer = CanvasBridge::owns(m_Window);
        const int idleWaitMs = CanvasBridge::idleWaitTimeout(gamepadAttached, activity.available(), canvasViewer);
        bool waitWithQt = !m_ThreadedExec && canvasViewer;
#if SDL_VERSION_ATLEAST(2, 0, 18) && !defined(STEAM_LINK)
        // A hidden native window has no pointer input to pump. Service Qt while
        // idle there too; visible native windows retain SDL's native event wait.
        waitWithQt |= !m_ThreadedExec && !activity.available();
#endif
        if (waitWithQt) {
            // Qt keeps servicing IPC, timers and input while an SDL watch wakes
            // the same wait for any pushed event. Never wait on two queues in turn.
            if (!CanvasBridge::waitForEvent(&event, idleWaitMs)) {
                presence.runCallbacks();
                continue;
            }
        }
        else {
#if SDL_VERSION_ATLEAST(2, 0, 18) && !defined(STEAM_LINK)
        // SDL 2.0.18 has a proper wait event implementation that uses platform
        // support to block on events rather than polling on Windows, macOS, X11,
        // and Wayland. It will fall back to 1 ms polling if a joystick is
        // connected, so we don't use it for STEAM_LINK to ensure we only poll
        // every 10 ms.
        //
        // NB: This behavior was introduced in SDL 2.0.16, but had a few critical
        // issues that could cause indefinite timeouts, delayed joystick detection,
        // and other problems.
        // Visible native windows retain their existing 20 ms Qt service cadence.
        // Hidden main-thread owners use the unified Qt/SDL wait above.
        if (!SDL_WaitEventTimeout(&event, idleWaitMs)) {
            presence.runCallbacks();
            continue;
        }
#else
        // We explicitly use SDL_PollEvent() and SDL_Delay() because
        // SDL_WaitEvent() has an internal SDL_Delay(10) inside which
        // blocks this thread too long for high polling rate mice and high
        // refresh rate displays.
        if (!SDL_PollEvent(&event)) {
#ifndef STEAM_LINK
            SDL_Delay(1);
#else
            // Waking every 1 ms to process input is too much for the low performance
            // ARM core in the Steam Link, so we will wait 10 ms instead.
            SDL_Delay(10);
#endif
            presence.runCallbacks();
            continue;
        }
#endif
        }
        // Only hotplug changes the controller polling budget. Never enumerate
        // joysticks for each frame, pointer motion or controller input event.
        if (event.type == SDL_JOYDEVICEADDED || event.type == SDL_JOYDEVICEREMOVED)
            gamepadAttached = SDL_NumJoysticks() > 0;
        if (CanvasBridge::isWakeEvent(event)) {
            continue;
        }
#if SDL_VERSION_ATLEAST(2, 0, 22)
        // EXT owns heap text, even when a hidden viewer discards the event.
        if (event.type == SDL_TEXTEDITING_EXT) {
            if (m_ViewerRequested && activity.available()) m_InputHandler->handleTextEvent(event);
            SDL_free(event.editExt.text);
            continue;
        }
#endif
        CanvasBridge::decodeTextEvent(event);
        CanvasBridge::decodeWheelEvent(event);
        if (CanvasBridge::isTouchCancel(event)) {
            m_InputHandler->cancelTouchInput();
            continue;
        }
        CanvasBridge::PenEvent penEvent;
        if (CanvasBridge::decodePenEvent(event, penEvent)) {
            if (m_ViewerRequested && !screenLocked && !visibility.unavailable()) {
                m_InputHandler->handlePenEvent(penEvent);
            }
            continue;
        }
        // Background viewers keep media/transport alive but cannot forward
        // physical input, including globally delivered controller events.
        if ((!m_ViewerRequested || screenLocked || visibility.unavailable()) && ((event.type >= SDL_KEYDOWN && event.type <= SDL_MOUSEWHEEL) ||
            (event.type >= SDL_CONTROLLERAXISMOTION && event.type <= SDL_CONTROLLERBUTTONUP) ||
            (event.type >= SDL_FINGERDOWN && event.type <= SDL_MULTIGESTURE)
#if SDL_VERSION_ATLEAST(2, 0, 14)
            || (event.type >= SDL_CONTROLLERTOUCHPADDOWN && event.type <= SDL_CONTROLLERSENSORUPDATE)
#endif
            )) continue;
        switch (event.type) {
        case SDL_TEXTINPUT:
        case SDL_TEXTEDITING:
            m_InputHandler->handleTextEvent(event);
            break;
        case SDL_QUIT:
            showControlCenter();
            break;

        case SDL_USEREVENT:
            switch (event.user.code) {
            case DeskPortVisibilityChanged:
                // Native observers only wake this owner; state is sampled above.
                break;
            case DeskPortFullscreen:
                recallDesktopWindow(m_Window);
                toggleFullscreen();
                break;
            case DeskPortReconnect:
                if (m_UnexpectedTermination || adaptiveRestartPending()) break;
                rememberAdaptiveWindow();
                m_ManualReconnect = true;
                goto DispatchDeferredCleanup;
            case DeskPortEndSession:
                m_RecoveryCancelled = true; m_NetworkRetry = false;
                goto DispatchDeferredCleanup;
            case DeskPortTransportEnded:
                goto DispatchDeferredCleanup;
            case DeskPortHideWindow:
                m_InputHandler->suspendInput();
                reportViewerFocus(false);
                m_Clipboard.reset();
                hideViewerWindow();
                emit presentationHidden();
                break;
            case DeskPortShowDevices:
                showControlCenter();
                break;
            case DeskPortRecallWindow:
                m_ResizeSettler.reset();
                if (!CanvasBridge::enabled() && m_IsFullScreen && m_ViewerRequested) SDL_SetWindowFullscreen(m_Window, m_FullScreenFlag);
                if (!m_ViewerRequested) break;
                if (!m_Clipboard) initializeClipboard();
                recallDesktopWindow(m_Window, true);
                // Showing is a presentation change, never a new desktop size.
                if (!CanvasBridge::enabled() && !m_IsFullScreen && (m_HiddenWindowFlags & SDL_WINDOW_MAXIMIZED) &&
                    !(CanvasBridge::flags(m_Window) & SDL_WINDOW_MAXIMIZED)) SDL_MaximizeWindow(m_Window);
                m_RecallGraceUntil = SDL_GetTicks() + 1500;
                if (!m_RecallGraceUntil) m_RecallGraceUntil = 1;
                emit presentationShown();
                break;
            case DeskPortRestoreViewer:
                // Background recovery: keep the window exactly where the user left it.
                if (!m_ViewerRequested) break;
                if (!m_Clipboard) initializeClipboard();
                emit presentationShown();
                break;
            case DeskPortToggleWindow:
            case DeskPortShortcutToggleWindow:
                // The control center and the remote window are never shown at
                // the same time, so a hidden remote window means the tray click
                // is coming back from the control center. A window behind
                // others is brought forward rather than hidden.
                if (desktopWindowInFront(m_Window, event.user.code == DeskPortToggleWindow)) {
                    WindowActivation::setPending({});
                    m_InputHandler->suspendInput();
                    activity.inputSuspended();
                    reportViewerFocus(false);
                    m_ResizeSettler.reset();
                    SDL_HideWindow(m_Window);
                } else {
                    if (m_QtWindow) QMetaObject::invokeMethod(m_QtWindow, "prepareViewerRecall", Qt::QueuedConnection);
                    m_ResizeSettler.reset();
                    recallDesktopWindow(m_Window, true);
                    m_RecallGraceUntil = SDL_GetTicks() + 1500;
                    if (!m_RecallGraceUntil) m_RecallGraceUntil = 1;
                }
                break;
            case SDL_CODE_FRAME_READY:
                if (m_VideoDecoder != nullptr) {
                    m_VideoDecoder->renderFrameOnMainThread();
                }
                break;
            case SDL_CODE_FLUSH_WINDOW_EVENT_BARRIER:
                m_FlushingWindowEventsRef--;
                break;
            case SDL_CODE_GAMECONTROLLER_RUMBLE:
                m_InputHandler->rumble((uint16_t)(uintptr_t)event.user.data1,
                                       (uint16_t)((uintptr_t)event.user.data2 >> 16),
                                       (uint16_t)((uintptr_t)event.user.data2 & 0xFFFF));
                break;
            case SDL_CODE_GAMECONTROLLER_RUMBLE_TRIGGERS:
                m_InputHandler->rumbleTriggers((uint16_t)(uintptr_t)event.user.data1,
                                               (uint16_t)((uintptr_t)event.user.data2 >> 16),
                                               (uint16_t)((uintptr_t)event.user.data2 & 0xFFFF));
                break;
            case SDL_CODE_GAMECONTROLLER_SET_MOTION_EVENT_STATE:
                m_InputHandler->setMotionEventState((uint16_t)(uintptr_t)event.user.data1,
                                                    (uint8_t)((uintptr_t)event.user.data2 >> 16),
                                                    (uint16_t)((uintptr_t)event.user.data2 & 0xFFFF));
                break;
            case SDL_CODE_GAMECONTROLLER_SET_CONTROLLER_LED:
                m_InputHandler->setControllerLED((uint16_t)(uintptr_t)event.user.data1,
                                                 (uint8_t)((uintptr_t)event.user.data2 >> 16),
                                                 (uint8_t)((uintptr_t)event.user.data2 >> 8),
                                                 (uint8_t)((uintptr_t)event.user.data2));
                break;
            default:
                SDL_assert(false);
            }
            break;

        case SDL_WINDOWEVENT:
            if (event.window.windowID != SDL_GetWindowID(m_Window)) break;
            // Early handling of some events
            switch (event.window.event) {
            case SDL_WINDOWEVENT_CLOSE:
                showControlCenter();
                break;
            case SDL_WINDOWEVENT_HIDDEN:
            case SDL_WINDOWEVENT_MINIMIZED:
            case SDL_WINDOWEVENT_FOCUS_LOST:
                m_InputHandler->resetShortcutChord();
                noteDesktopWindowFocusLost();
                reportViewerFocus(false);
                if (event.window.event != SDL_WINDOWEVENT_FOCUS_LOST) {
                    m_InputHandler->suspendInput();
                    activity.inputSuspended();
                    m_ResizeSettler.reset();
                }
                m_InputHandler->notifyFocusLost();
                break;
            case SDL_WINDOWEVENT_SHOWN:
            case SDL_WINDOWEVENT_RESTORED:
                // Win32 can preserve focus across hide/show without another
                // FOCUS_GAINED event. Reattach the native IME when visible.
                if (m_Preferences->localTextInput && m_ViewerRequested && !screenLocked && !visibility.unavailable() &&
                    (CanvasBridge::flags(m_Window) & SDL_WINDOW_INPUT_FOCUS))
                    m_InputHandler->notifyFocusGained();
                break;
            case SDL_WINDOWEVENT_FOCUS_GAINED:
                if (!m_ViewerRequested || screenLocked || visibility.unavailable()) { reportViewerFocus(false); break; }
                reportViewerFocus(true);
                m_InputHandler->notifyFocusGained();
                break;
            case SDL_WINDOWEVENT_ENTER:
                if (!m_ViewerRequested) break;
                m_InputHandler->notifyPointerPosition();
                break;
            case SDL_WINDOWEVENT_LEAVE:
                m_InputHandler->notifyMouseLeave();
                break;
            }

            presence.runCallbacks();

            // We use SDL_WINDOWEVENT_SIZE_CHANGED rather than SDL_WINDOWEVENT_RESIZED because the latter doesn't
            // seem to fire when switching from windowed to full-screen on X11.
            if (event.window.event != SDL_WINDOWEVENT_SIZE_CHANGED &&
                (event.window.event != SDL_WINDOWEVENT_SHOWN || m_VideoDecoder != nullptr)) {
                // Check that the window display hasn't changed. If it has, we want
                // to recreate the decoder to allow it to adapt to the new display.
                // This will allow Pacer to pull the new display refresh rate.
#if SDL_VERSION_ATLEAST(2, 0, 18)
                // On SDL 2.0.18+, there's an event for this specific situation
                if (event.window.event != SDL_WINDOWEVENT_DISPLAY_CHANGED) {
                    break;
                }
#else
                // Prior to SDL 2.0.18, we must check the display index for each window event
                if (SDL_GetWindowDisplayIndex(m_Window) == currentDisplayIndex) {
                    break;
                }
#endif
            }
#ifdef Q_OS_WIN32
            // We can get a resize event after being minimized. Recreating the renderer at that time can cause
            // us to start drawing on the screen even while our window is minimized. Minimizing on Windows also
            // moves the window to -32000, -32000 which can cause a false window display index change. Avoid
            // that whole mess by never recreating the decoder if we're minimized.
            else if (CanvasBridge::flags(m_Window) & SDL_WINDOW_MINIMIZED) {
                break;
            }
#endif

            if (m_FlushingWindowEventsRef > 0) {
                // Ignore window events for renderer reset if flushing
                SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                            "Dropping window event during flush: %d (%d %d)",
                            event.window.event,
                            event.window.data1,
                            event.window.data2);
                break;
            }

            // Older sizes in a queued drag burst no longer describe this window.
            // Keep focus/close/display events intact; only skip stale size work.
            if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                int latestWidth, latestHeight;
                SDL_GetWindowSize(m_Window, &latestWidth, &latestHeight);
                if (event.window.data1 != latestWidth || event.window.data2 != latestHeight) break;
            }

            // Allow the renderer to handle the state change without being recreated
            if (m_VideoDecoder) {
                bool forceRecreation = false;

                WINDOW_STATE_CHANGE_INFO windowChangeInfo = {};
                windowChangeInfo.window = m_Window;

                if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                    windowChangeInfo.stateChangeFlags |= WINDOW_STATE_CHANGE_SIZE;

                    windowChangeInfo.width = event.window.data1;
                    windowChangeInfo.height = event.window.data2;
                }

                int newDisplayIndex = SDL_GetWindowDisplayIndex(m_Window);
                if (newDisplayIndex != currentDisplayIndex) {
                    windowChangeInfo.stateChangeFlags |= WINDOW_STATE_CHANGE_DISPLAY;

                    windowChangeInfo.displayIndex = newDisplayIndex;

                    // If the refresh rates have changed, we will need to go through the full
                    // decoder recreation path to ensure Pacer is switched to the new display
                    // and that we apply any V-Sync disablement rules that may be needed for
                    // this display.
                    SDL_DisplayMode oldMode, newMode;
                    if (SDL_GetCurrentDisplayMode(currentDisplayIndex, &oldMode) < 0 ||
                            SDL_GetCurrentDisplayMode(newDisplayIndex, &newMode) < 0 ||
                            oldMode.refresh_rate != newMode.refresh_rate) {
                        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                                    "Forcing renderer recreation due to refresh rate change between displays");
                        forceRecreation = true;
                    }
                }

                if (!forceRecreation && m_VideoDecoder->notifyWindowChanged(&windowChangeInfo)) {
                    // Update the window display mode based on our current monitor
                    // NB: Avoid a useless modeset by only doing this if it changed.
                    if (newDisplayIndex != currentDisplayIndex) {
                        currentDisplayIndex = newDisplayIndex;
                        updateOptimalWindowDisplayMode();
                    }

                    break;
                }
            }

            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Recreating renderer for window event: %d (%d %d)",
                        event.window.event,
                        event.window.data1,
                        event.window.data2);

            // Fall through
        case SDL_RENDER_DEVICE_RESET:
        case SDL_RENDER_TARGETS_RESET:

            if (event.type != SDL_WINDOWEVENT) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "Recreating renderer by internal request: %d",
                            event.type);
            }

            SDL_AtomicLock(&m_DecoderLock);

            // Destroy the old decoder
            delete m_VideoDecoder;

            // Insert a barrier to discard any additional window events
            // that could cause the renderer to be and recreated again.
            // We don't use SDL_FlushEvent() here because it could cause
            // important events to be lost.
            flushWindowEvents();

            // Update the window display mode based on our current monitor
            // NB: Avoid a useless modeset by only doing this if it changed.
            if (currentDisplayIndex != SDL_GetWindowDisplayIndex(m_Window)) {
                currentDisplayIndex = SDL_GetWindowDisplayIndex(m_Window);
                updateOptimalWindowDisplayMode();
            }

            // Now that the old decoder is dead, flush any events it may
            // have queued to reset itself (if this reset was the result
            // of state loss).
            SDL_PumpEvents();
            SDL_FlushEvent(SDL_RENDER_DEVICE_RESET);
            SDL_FlushEvent(SDL_RENDER_TARGETS_RESET);

            {
                // If the stream exceeds the display refresh rate (plus some slack),
                // forcefully disable V-sync to allow the stream to render faster
                // than the display.
                int displayHz = StreamUtils::getDisplayRefreshRate(m_Window);
                bool enableVsync = m_Preferences->enableVsync;
                if (!CanvasBridge::enabled() && displayHz + 5 < m_StreamConfig.fps) {
                    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                                "Disabling V-sync because refresh rate limit exceeded");
                    enableVsync = false;
                }

                // Choose a new decoder (hopefully the same one, but possibly
                // not if a GPU was removed or something).
                if (!chooseDecoder(m_Preferences->videoDecoderSelection,
                                   m_Window, m_ActiveVideoFormat, m_ActiveVideoWidth,
                                   m_ActiveVideoHeight, m_ActiveVideoFrameRate,
                                   enableVsync,
                                   enableVsync && m_NegotiatedMediaSettings.framePacing,
                                   false,
                                   s_ActiveSession->m_VideoDecoder,
                                   m_DataSaverActive.load(std::memory_order_relaxed))) {
                    SDL_AtomicUnlock(&m_DecoderLock);
                    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                                 "Failed to recreate decoder after reset");
                    emit displayLaunchError(tr("Unable to initialize video decoder. Please check your streaming settings and try again."));
                    goto DispatchDeferredCleanup;
                }

                // As of SDL 2.0.12, SDL_RecreateWindow() doesn't carry over mouse capture
                // or mouse hiding state to the new window. By capturing after the decoder
                // is set up, this ensures the window re-creation is already done.
                if (needsPostDecoderCreationCapture) {
                    const auto flags = CanvasBridge::flags(m_Window);
                    if (m_ViewerRequested && activity.available() && (flags & SDL_WINDOW_INPUT_FOCUS) && !(flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED)))
                        m_InputHandler->setCaptureActive(true);
                    needsPostDecoderCreationCapture = false;
                }
            }

            // Request an IDR frame to complete the reset
            LiRequestIdrFrame();

            // Set HDR mode. We may miss the callback if we're in the middle
            // of recreating our decoder at the time the HDR transition happens.
            m_VideoDecoder->setHdrMode(LiGetCurrentHostDisplayHdrMode());

            // After a window resize, we need to reset the pointer lock region
            m_InputHandler->updatePointerRegionLock();
            m_InputHandler->notifyPointerPosition();

            SDL_AtomicUnlock(&m_DecoderLock);
            break;

        case SDL_CLIPBOARDUPDATE:
            if (m_Clipboard) m_Clipboard->clipboardChanged();
            break;
        case SDL_KEYUP:
        case SDL_KEYDOWN:
            presence.runCallbacks();
            m_InputHandler->handleKeyEvent(&event.key);
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            presence.runCallbacks();
            m_InputHandler->handleMouseButtonEvent(&event.button);
            break;
        case SDL_MOUSEMOTION:
            m_InputHandler->handleMouseMotionEvent(&event.motion);
            break;
        case SDL_MOUSEWHEEL:
            m_InputHandler->handleMouseWheelEvent(&event.wheel);
            break;
        case SDL_CONTROLLERAXISMOTION:
            m_InputHandler->handleControllerAxisEvent(&event.caxis);
            break;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
            presence.runCallbacks();
            m_InputHandler->handleControllerButtonEvent(&event.cbutton);
            break;
#if SDL_VERSION_ATLEAST(2, 0, 14)
        case SDL_CONTROLLERSENSORUPDATE:
            m_InputHandler->handleControllerSensorEvent(&event.csensor);
            break;
        case SDL_CONTROLLERTOUCHPADDOWN:
        case SDL_CONTROLLERTOUCHPADUP:
        case SDL_CONTROLLERTOUCHPADMOTION:
            m_InputHandler->handleControllerTouchpadEvent(&event.ctouchpad);
            break;
#endif
#if SDL_VERSION_ATLEAST(2, 24, 0)
        case SDL_JOYBATTERYUPDATED:
            m_InputHandler->handleJoystickBatteryEvent(&event.jbattery);
            break;
#endif
        case SDL_CONTROLLERDEVICEADDED:
        case SDL_CONTROLLERDEVICEREMOVED:
            m_InputHandler->handleControllerDeviceEvent(&event.cdevice);
            break;
        case SDL_JOYDEVICEADDED:
            m_InputHandler->handleJoystickArrivalEvent(&event.jdevice);
            break;
        case SDL_FINGERDOWN:
        case SDL_FINGERMOTION:
        case SDL_FINGERUP:
            m_InputHandler->handleTouchFingerEvent(&event.tfinger);
            break;
        }
    }

DispatchDeferredCleanup:
    updateAudioPlayback(true);
    CanvasBridge::inputEnabled(false);
    setViewerReady(false);
    m_Clipboard.reset();
    if (!adaptiveRestartPending()) rememberAdaptiveWindow();
    // Uncapture the mouse and hide the window immediately,
    // so we can return to the Qt GUI ASAP.
    m_InputHandler->suspendInput();
    SDL_EnableScreenSaver();
    SDL_SetHint(SDL_HINT_TIMER_RESOLUTION, "0");
    if (QGuiApplication::platformName() == "eglfs") {
        QGuiApplication::restoreOverrideCursor();
    }

    // Raise any keys that are still down
    m_InputHandler->raiseAllKeys();

    // A session that keeps its window comes straight back; keep the gamepad
    // subsystems so the next input handler need not enumerate devices again.
    if (m_Window && adaptiveRestartPending() && !m_ManualReconnect && !s_InputSubsystemsRetained)
        s_InputSubsystemsRetained = SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) == 0;

    // Destroy the input handler now. This must be destroyed
    // before allowwing the UI to continue execution or it could
    // interfere with SDLGamepadKeyNavigation.
    delete m_InputHandler;
    m_InputHandler = nullptr;
    m_InputDispatching = false;
    emit presentationHidden();

    // Destroy the decoder, since this must be done on the main thread
    // NB: This must happen before LiStopConnection() for pull-based
    // decoders.
    SDL_AtomicLock(&m_DecoderLock);
    delete m_VideoDecoder;
    m_VideoDecoder = nullptr;
    SDL_AtomicUnlock(&m_DecoderLock);

    // Propagate state changes from the SDL window back to the Qt window
    //
    // NB: We're making a conscious decision not to propagate the maximized
    // or normal state of the window here. The thinking is that users may
    // routinely maximize the streaming window simply to view the stream
    // in a larger window, but they don't necessarily want the UI in such
    // a large window.
    if (!m_IsFullScreen && m_QtWindow != nullptr && m_Window != nullptr) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
        if (CanvasBridge::flags(m_Window) & SDL_WINDOW_MINIMIZED) {
            m_QtWindow->setWindowStates(m_QtWindow->windowStates() | Qt::WindowMinimized);
        }
        else if (m_QtWindow->windowStates() & Qt::WindowMinimized) {
            m_QtWindow->setWindowStates(m_QtWindow->windowStates() & ~Qt::WindowMinimized);
        }
#else
        if (CanvasBridge::flags(m_Window) & SDL_WINDOW_MINIMIZED) {
            m_QtWindow->setWindowState(Qt::WindowMinimized);
        }
        else if (m_QtWindow->windowState() & Qt::WindowMinimized) {
            m_QtWindow->setWindowState(Qt::WindowNoState);
        }
#endif
    }

    // This must be called after the decoder is deleted, because
    // the renderer may want to interact with the window
    // Network recovery keeps the window too, so reconnecting never maps a new
    // one that the compositor would raise and focus.
    if (m_Window && adaptiveRestartPending() && !m_ManualReconnect) {
        if (m_SystemSleep) SDL_HideWindow(m_Window);
        m_TransitionWindow = std::make_shared<TransitionWindow>(m_Window,
            m_NetworkRetry ? tr("Connection interrupted. Reconnecting…") : tr("Adjusting resolution…"),
            m_SystemSleep ? QImage{} : StreamSnapshot::take());
        qInfo() << "Adaptive display keeping client window:" << SDL_GetWindowID(m_Window);
    }
    else { StreamSnapshot::clear(); SDL_DestroyWindow(m_Window); }
    m_Window = nullptr;

    SDL_QuitSubSystem(SDL_INIT_VIDEO);

#ifdef Q_OS_MACOS
    // Initializing SDL video turned us into a regular Dock application. Now that
    // the session is over, go back to the menu bar. An adaptive restart keeps the
    // window and comes straight back, so leave the Dock tile alone for that.
    if (!adaptiveRestartPending()) deskPortSetDockIconVisible(false);
#endif

    // Cleanup can take a while, so dispatch it to a worker thread.
    // When it is complete, it will release our s_ActiveSessionSemaphore
    // reference.
    QThreadPool::globalInstance()->start(new DeferredSessionCleanupTask(this));
}

QString Session::hostId() const { QReadLocker lock(&m_Computer->lock); return m_Computer->uuid; }
QString Session::hostName() const { QReadLocker lock(&m_Computer->lock); return HostAlias::displayName(m_Computer->uuid, m_Computer->name); }

