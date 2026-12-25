#include <atomic>
#include <functional>
#include <QMap>
#pragma once
#include "clipboardsync.h"
#include "sessionlifetime.h"
#include "sessionrecovery.h"
#include "resizesettler.h"
#include "streamsnapshot.h"
#include "videoformats.h"

#include <QSemaphore>
#include <QMutex>
#include <QWindow>
#include "backend/adaptivedisplay.h"
#include "backend/streambudget.h"
#include "transitionwindow.h"
#include <QTimer>
#include "backend/workspaceresolution.h"

#include <Limelight.h>
#include <opus_multistream.h>
#include "settings/streamingpreferences.h"
#include "input/input.h"
#include "video/decoder.h"
#include "audio/renderers/renderer.h"
#include "video/overlaymanager.h"

class Session : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool viewerReady READ viewerReady NOTIFY viewerReadyChanged)
    Q_PROPERTY(QString hostId READ hostId CONSTANT)
    Q_PROPERTY(QString hostName READ hostName CONSTANT)
    Q_PROPERTY(double desktopAdjustment READ desktopAdjustment CONSTANT)

    friend class SdlInputHandler;
    friend class DeferredSessionCleanupTask;
    friend class AsyncConnectionStartThread;
    friend class ExecThread;

public:
    explicit Session(NvComputer* computer, NvApp& app, StreamingPreferences *preferences = nullptr);

    // NB: This may not get destroyed for a long time! Don't put any cleanup here.
    // Use Session::exec() or DeferredSessionCleanupTask instead.
    virtual ~Session() {};

    bool viewerReady() const { return m_ViewerReady.load(); }
    bool inputDispatching() const { return m_InputDispatching.load(); }
    Q_INVOKABLE void setViewerRequested(bool visible) { m_ViewerRequested = visible; if (visible) m_LifecycleQuiet = false; }
    Q_INVOKABLE bool quietRecovery() const { return m_LifecycleQuiet.load(); }
    QString hostId() const;
    QString hostName() const;
    Q_INVOKABLE QVariantMap traffic() const;
private:
    quint64 m_TrafficReceivedBase = 0, m_TrafficSentBase = 0;
public:
    Q_INVOKABLE void exec(QWindow* qtWindow);
    Q_INVOKABLE bool adaptiveRestartPending() const;
    Q_INVOKABLE Session* adaptiveContinuation();
private:
    Session* continuationSession();
public:
    // The transport cannot survive client sleep; stop without quitting the host app.
    void endForSystemSleep();
    void releaseForClientLock();
    void setClientBlocked(bool blocked) { m_ClientBlocked = blocked; }
    Q_INVOKABLE void requestReconnect();
    // Applies the global streaming mode (Standard / Game / Data saver) live when
    // only the video ceiling changes; audio, cadence or pacing changes reconnect.
    Q_INVOKABLE void setStreamingMode(int mode);
    Q_INVOKABLE void setDataSaver(bool on);
    bool leaveFullscreen();
    // Asks a multi-session shell to present its next connected desktop.
    void requestNextViewer();
    void requestShortcutToggle();
    Q_INVOKABLE int retryDelay() const { return m_RecoveryDeadline ? DeskPortRecovery::retryDelayMs(m_RecoveryAttempt) : 0; }
    Q_INVOKABLE void cancelRecovery() { m_SystemSleep = false; m_RecoveryCancelled = true; m_NetworkRetry = false; }
private:
    bool scheduleNetworkRecovery();
    std::atomic<bool> m_LifecycleQuiet{false};
    std::atomic<bool> m_ClientBlocked{false};
    std::atomic<bool> m_SystemSleep{false};
    bool m_SystemResume = false;
    std::atomic<bool> m_NetworkRetry{false};
    std::atomic<bool> m_RecoveryCancelled{false};
    std::atomic<qint64> m_RecoveryDeadline{0}, m_StreamStartedAt{0};
    int m_RecoveryAttempt = 0;
    QString m_ResumeToken;
public:
    double desktopAdjustment() const { return m_Preferences->desktopAdjustment; }
    Q_INVOKABLE void setDesktopAdjustment(double value);
    // True while the host's minimum desktop prevents the requested enlargement.
    bool desktopTuningLimited() const { return m_DesktopTuningLimited.load(); }
    // Applies an already saved tuning value to the running stream. The stream
    // restarts only if the resulting desktop differs from the current one.
    void applyDesktopAdjustment(double value) { m_PendingDesktopAdjustment = value; }
private:
    bool applyPendingDesktopAdjustment();
    mutable std::atomic<bool> m_DesktopTuningLimited{false};
    std::atomic<double> m_PendingDesktopAdjustment{0};
public:

    static
    void getDecoderInfo(SDL_Window* window,
                        bool& isHardwareAccelerated, bool& isFullScreenOnly,
                        bool& isHdrSupported, QSize& maxResolution);

    static Session* get()
    {
        return s_ActiveSession;
    }

    Overlay::OverlayManager& getOverlayManager()
    {
        return m_OverlayManager;
    }

    void flushWindowEvents();

signals:
    void viewerReadyChanged();
    void stageStarting(QString stage);

    void stageFailed(QString stage, int errorCode, QString failingPorts);

    void connectionStarted();

    void displayLaunchError(QString text);

    void displayLaunchWarning(QString text);

    void quitStarting();

    void sessionFinished(int portTestResult);

    // Emitted after sessionFinished() when the session is ready to be destroyed
    void readyForDeletion();
    void transportCleanupFinished();
    void presentationHidden();
    // Keyboard focus of the viewer window, reported from the SDL thread.
    void viewerFocusChanged(bool focused);
    void presentationShown();
    void canvasFullscreenRequested();
    void canvasMinimizeRequested();

private:
    std::atomic<bool> m_InputDispatching{false};
    std::atomic<bool> m_ViewerReady{false}, m_ViewerRequested{true};
    // Live ceiling state: negotiated at the full budget with a capped start.
    bool m_LiveRateNegotiated = false;
    int m_AutomaticKbps = 0, m_RateCapKbps = 0;
    std::atomic<int> m_LiveRateCapKbps{0};
    std::atomic<bool> m_DataSaverActive{false};
    DeskPortStream::SessionMediaSettings m_NegotiatedMediaSettings{true, true, false, true};
    // Whether the host accepted per-session audio/cadence at the last launch.
    bool m_HostSessionSettings = true;
    bool m_HostRtspKeepAlive = false;
    void setViewerReady(bool ready) { if (m_ViewerReady.exchange(ready) != ready) emit viewerReadyChanged(); }
    ResizeSettler m_ResizeSettler;
    // Window state before a presentation hide. Wayland compositors can map a
    // re-shown window unmaximized; restoring it must not look like a resize.
    Uint32 m_HiddenWindowFlags = 0;
    Uint32 m_RecallGraceUntil = 0;
    void hideViewerWindow();
    bool m_ExecRequested = false;
    SessionLifetime m_Lifetime{this, [this] { emit readyForDeletion(); }};
    std::unique_ptr<ClipboardSync> m_Clipboard;
    void initializeClipboard();
    void pumpTransitionWindow();
    // Reports the viewer window's keyboard focus once per change.
    void reportViewerFocus(bool focused);
    int m_ReportedViewerFocus = -1;
    std::shared_ptr<AdaptiveDisplay> m_AdaptiveDisplay;
    bool m_SessionAdmissionFailed = false;
    bool m_SessionTakenOver = false;
    QString m_SessionTopologyError;
    std::shared_ptr<TransitionWindow> m_TransitionWindow;
    QTimer* m_TransitionTimer = nullptr;
    // Services a retained window while no SDL owner is running.
    void pumpTransitionWindowBetweenSessions();
    QSize m_AdaptiveNextSize, m_AdaptiveObservedSize, m_PrestartedAdaptiveTarget;
    QByteArray m_WindowOutputs;
    QString m_LastWindowRecord;
    bool m_RestoredWindow = false;
    QRect m_AdaptiveGeometry;
    int m_AdaptiveScale = 1, m_AdaptiveObservedScale = 1, m_PrestartedAdaptiveScale = 1;
    bool m_ManualReconnect = false, m_ManualResume = false;
    bool m_AdaptiveResume = false, m_AdaptiveMaximized = false;
    struct ClientScreen { QString name; QPoint origin; QSize logicalSize; qreal scale; };
    QVector<ClientScreen> m_ClientScreens;
    qreal m_ClientDefaultScale = 1.0;
    bool m_ClientWayland = false;
    DeskPortDisplay::Workspace workspaceForWindow(SDL_Window* window, bool initialFullscreen = false) const;
    // The desktop's scale for the output showing the window, from Qt's screens.
    qreal systemScaleForWindow(SDL_Window* window) const;
    void prestartAdaptiveDisplay();
    void initializeAdaptiveDisplay(SDL_Window* window, const std::function<void(QSize)>& whileWaiting = {});
    bool checkAdaptiveResize();
    void restoreAdaptiveWindow();
    void rememberAdaptiveWindow();
    void execInternal();

    bool initialize();

    bool startConnectionAsync();

    bool validateLaunch(SDL_Window* testWindow);

    void emitLaunchWarning(QString text);

    bool populateDecoderProperties(SDL_Window* window);

    IAudioRenderer* createAudioRenderer(const POPUS_MULTISTREAM_CONFIGURATION opusConfig);

    bool initializeAudioRenderer();

    void updateAudioPlayback(bool muted);
    void releaseAudioRenderer();

    bool testAudio(int audioConfiguration);

    int getAudioRendererCapabilities(int audioConfiguration);

    void getWindowDimensions(int& x, int& y,
                             int& width, int& height);

    void toggleFullscreen();

    void notifyMouseEmulationMode(bool enabled);

    void updateOptimalWindowDisplayMode();

    enum class DecoderAvailability {
        None,
        Software,
        Hardware
    };

    struct DecoderProbe {
        DecoderAvailability availability = DecoderAvailability::None;
        int capabilities = 0, colorSpace = 0, colorRange = 0;
        bool fullScreen = false;
    };
    // Scoped to one initialize() and its hidden window. Never reuse across
    // dimensions, displays, drivers, sessions, or changed decoder preferences.
    QMap<QString, DecoderProbe> m_DecoderProbes;
    DecoderProbe probeDecoder(SDL_Window* window, StreamingPreferences::VideoDecoderSelection vds,
                              int videoFormat, int width, int height, int frameRate);
    DecoderAvailability getDecoderAvailability(SDL_Window* window,
                                               StreamingPreferences::VideoDecoderSelection vds,
                                               int videoFormat, int width, int height, int frameRate);

    static
    bool chooseDecoder(StreamingPreferences::VideoDecoderSelection vds,
                       SDL_Window* window, int videoFormat, int width, int height,
                       int frameRate, bool enableVsync, bool enableFramePacing,
                       bool testOnly,
                       IVideoDecoder*& chosenDecoder,
                       bool lowLatency = false);

    static
    void clStageStarting(int stage);

    static
    void clStageFailed(int stage, int errorCode);

    static
    void clConnectionTerminated(int errorCode);

    static
    void clLogMessage(const char* format, ...);

    static
    void clRumble(unsigned short controllerNumber, unsigned short lowFreqMotor, unsigned short highFreqMotor);

    static
    void clConnectionStatusUpdate(int connectionStatus);

    static
    void clSetHdrMode(bool enabled);

    static
    void clRumbleTriggers(uint16_t controllerNumber, uint16_t leftTrigger, uint16_t rightTrigger);

    static
    void clSetMotionEventState(uint16_t controllerNumber, uint8_t motionType, uint16_t reportRateHz);

    static
    void clSetControllerLED(uint16_t controllerNumber, uint8_t r, uint8_t g, uint8_t b);

    static
    int arInit(int audioConfiguration,
               const POPUS_MULTISTREAM_CONFIGURATION opusConfig,
               void* arContext, int arFlags);

    static
    void arCleanup();

    static
    void arDecodeAndPlaySample(char* sampleData, int sampleLength);

    static
    int drSetup(int videoFormat, int width, int height, int frameRate, void*, int);

    static
    void drCleanup();

    static
    int drSubmitDecodeUnit(PDECODE_UNIT du);

    StreamingPreferences* m_Preferences;
    bool m_IsFullScreen;
    SupportedVideoFormatList m_SupportedVideoFormats; // Sorted in order of descending priority
    STREAM_CONFIGURATION m_StreamConfig;
    DECODER_RENDERER_CALLBACKS m_VideoCallbacks;
    AUDIO_RENDERER_CALLBACKS m_AudioCallbacks;
    NvComputer* m_Computer;
    NvApp m_App;
    SDL_Window* m_Window;
    IVideoDecoder* m_VideoDecoder;
    SDL_SpinLock m_DecoderLock;
    // Decode units handed to the decoder; the resume watchdog reads it.
    std::atomic<quint64> m_VideoUnitsSubmitted{0};
    bool m_AudioDisabled;
    std::atomic<bool> m_AudioMuted;
    Uint32 m_FullScreenFlag;
    QWindow* m_QtWindow;
    bool m_ThreadedExec;
    std::atomic<bool> m_UnexpectedTermination;
    std::atomic<bool> m_TerminationReported {false};
    SdlInputHandler* m_InputHandler;
    int m_MouseEmulationRefCount;
    int m_FlushingWindowEventsRef;

    bool m_AsyncConnectionSuccess;
    int m_PortTestResults;

    int m_ActiveVideoFormat;
    int m_ActiveVideoWidth;
    int m_ActiveVideoHeight;
    int m_ActiveVideoFrameRate;

    OpusMSDecoder* m_OpusDecoder;
    IAudioRenderer* m_AudioRenderer;
    OPUS_MULTISTREAM_CONFIGURATION m_ActiveAudioConfig;
    OPUS_MULTISTREAM_CONFIGURATION m_OriginalAudioConfig;
    int m_AudioSampleCount;
    Uint32 m_DropAudioEndTime;
    QMutex m_AudioControlLock;
    unsigned int m_AudioMuteGeneration = 0; // Protected by m_AudioControlLock.

    Overlay::OverlayManager m_OverlayManager;

    static CONNECTION_LISTENER_CALLBACKS k_ConnCallbacks;
    static Session* s_ActiveSession;
    static QSemaphore s_ActiveSessionSemaphore;
    // Guards s_ActiveSession against the detached termination callback thread.
    static QMutex s_ActiveSessionLock;
    static quint64 s_ConnectionGeneration;
    // Main-thread reference keeping gamepad subsystems alive between sessions.
    static bool s_InputSubsystemsRetained;
    static void releaseRetainedInputSubsystems();
};
