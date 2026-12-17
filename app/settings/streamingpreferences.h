#pragma once

#include <QObject>
#include "../../shared/deskport-core/portable/include/deskport/catalog.h"
#include <QRect>
#include <QVariantList>
#include <QStringList>
#include <QQmlEngine>

class StreamingPreferences : public QObject
{
    Q_OBJECT

public:
    static StreamingPreferences* get(QQmlEngine *qmlEngine = nullptr);

    Q_INVOKABLE static int
    getDefaultBitrate(int width, int height, int fps, bool yuv444);

    Q_INVOKABLE void save();

    void reload();
    Q_INVOKABLE StreamingPreferences* forDevice(const QString& hostId);
    StreamingPreferences* snapshot(const QString& hostId, QObject* owner, bool copyCurrent = false) const;
    Q_PROPERTY(QString deviceId READ deviceId CONSTANT)
    QString deviceId() const { return m_DeviceId; }
    Q_PROPERTY(bool remoteAudio MEMBER remoteAudio NOTIFY remoteAudioChanged)
    bool remoteAudio = true;
    Q_PROPERTY(int displayPolicy MEMBER displayPolicy NOTIFY displayPolicyChanged)
    int displayPolicy = DP_CATALOG_POLICY_DEFAULT;
    Q_PROPERTY(bool displayPolicyExplicit MEMBER displayPolicyExplicit NOTIFY displayPolicyChanged)
    bool displayPolicyExplicit = false;
    Q_PROPERTY(double desktopAdjustment MEMBER desktopAdjustment NOTIFY desktopAdjustmentChanged)
    double desktopAdjustment = dp_catalog_tuning_values[DP_CATALOG_TUNING_DEFAULT_INDEX];
    Q_PROPERTY(QVariantList desktopAdjustmentChoices READ desktopAdjustmentChoices CONSTANT)
    Q_PROPERTY(QStringList desktopAdjustmentLabels READ desktopAdjustmentLabels CONSTANT)
    QVariantList desktopAdjustmentChoices() const;
    QStringList desktopAdjustmentLabels() const;
    static bool validDesktopAdjustment(double value);
    static bool saveDesktopAdjustment(const QString& hostId, double value);
    Q_PROPERTY(bool remoteInput MEMBER remoteInput NOTIFY remoteInputChanged)
    bool remoteInput = true;


    enum AudioConfig
    {
        AC_STEREO,
        AC_51_SURROUND,
        AC_71_SURROUND
    };
    Q_ENUM(AudioConfig)

    enum VideoCodecConfig
    {
        VCC_AUTO,
        VCC_FORCE_H264,
        VCC_FORCE_HEVC,
        VCC_FORCE_HEVC_HDR_DEPRECATED, // Kept for backwards compatibility
        VCC_FORCE_AV1
    };
    Q_ENUM(VideoCodecConfig)

    enum VideoDecoderSelection
    {
        VDS_AUTO,
        VDS_FORCE_HARDWARE,
        VDS_FORCE_SOFTWARE
    };
    Q_ENUM(VideoDecoderSelection)

    enum WindowMode
    {
        WM_FULLSCREEN,
        WM_FULLSCREEN_DESKTOP,
        WM_WINDOWED
    };
    Q_ENUM(WindowMode)

    enum StreamingMode
    {
        SM_STANDARD = 0,
        SM_GAME = 1,
        SM_DATA_SAVER = 2
    };
    Q_ENUM(StreamingMode)

    enum UIDisplayMode
    {
        UI_WINDOWED,
        UI_MAXIMIZED,
        UI_FULLSCREEN
    };
    Q_ENUM(UIDisplayMode)

    // New entries must go at the end of the enum
    // to avoid renumbering existing entries (which
    // would affect existing user preferences).
    enum Language
    {
        LANG_AUTO,
        LANG_EN,
        LANG_FR,
        LANG_ZH_CN,
        LANG_DE,
        LANG_NB_NO,
        LANG_RU,
        LANG_ES,
        LANG_JA,
        LANG_VI,
        LANG_TH,
        LANG_KO,
        LANG_HU,
        LANG_NL,
        LANG_SV,
        LANG_TR,
        LANG_UK,
        LANG_ZH_TW,
        LANG_PT,
        LANG_PT_BR,
        LANG_EL,
        LANG_IT,
        LANG_HI,
        LANG_PL,
        LANG_CS,
        LANG_HE,
        LANG_CKB,
        LANG_LT,
        LANG_ET,
        // Append only: saved language IDs must remain stable.
        LANG_AR,
        LANG_BO,
        LANG_ID,
        LANG_MS,
    };
    Q_ENUM(Language);

    enum CaptureSysKeysMode
    {
        CSK_OFF,
        CSK_FULLSCREEN,
        CSK_ALWAYS,
    };
    Q_ENUM(CaptureSysKeysMode);

    Q_PROPERTY(int width MEMBER width NOTIFY displayModeChanged)
    Q_PROPERTY(int height MEMBER height NOTIFY displayModeChanged)
    Q_PROPERTY(int fps MEMBER fps NOTIFY displayModeChanged)
    Q_PROPERTY(int bitrateKbps MEMBER bitrateKbps NOTIFY bitrateChanged)
    Q_PROPERTY(bool unlockBitrate MEMBER unlockBitrate NOTIFY unlockBitrateChanged)
    Q_PROPERTY(bool adaptiveResolution MEMBER adaptiveResolution NOTIFY adaptiveResolutionChanged)
    Q_PROPERTY(bool enableVsync MEMBER enableVsync NOTIFY enableVsyncChanged)
    Q_PROPERTY(bool gameOptimizations MEMBER gameOptimizations NOTIFY gameOptimizationsChanged)
    Q_PROPERTY(bool playAudioOnHost MEMBER playAudioOnHost NOTIFY playAudioOnHostChanged)
    Q_PROPERTY(bool multiController MEMBER multiController NOTIFY multiControllerChanged)
    Q_PROPERTY(bool enableMdns MEMBER enableMdns NOTIFY enableMdnsChanged)
    Q_PROPERTY(bool quitAppAfter MEMBER quitAppAfter NOTIFY quitAppAfterChanged)
    Q_PROPERTY(bool absoluteMouseMode MEMBER absoluteMouseMode NOTIFY absoluteMouseModeChanged)
    Q_PROPERTY(bool sharedClipboard MEMBER sharedClipboard NOTIFY sharedClipboardChanged)
    Q_PROPERTY(int uiTheme MEMBER uiTheme NOTIFY uiThemeChanged)
    Q_PROPERTY(int uiAccent MEMBER uiAccent NOTIFY uiAccentChanged)
    Q_PROPERTY(bool showTraffic MEMBER showTraffic NOTIFY showTrafficChanged)
    // Hide the window title bar while the remote picture is shown; off by default.
    Q_PROPERTY(bool hideStreamTitleBar MEMBER hideStreamTitleBar NOTIFY hideStreamTitleBarChanged)
    // Automatically maximize open and new windows on supporting hosts; off by default on desktop.
    Q_PROPERTY(bool autoMaximizeRemoteWindows MEMBER autoMaximizeRemoteWindows NOTIFY autoMaximizeRemoteWindowsChanged)
    Q_PROPERTY(bool globalShortcutEnabled MEMBER globalShortcutEnabled NOTIFY globalShortcutEnabledChanged)
    Q_PROPERTY(QString globalShortcutSequence MEMBER globalShortcutSequence NOTIFY globalShortcutSequenceChanged)
    Q_INVOKABLE QString shortcutFromKey(int key, int modifiers) const;
    Q_INVOKABLE QString shortcutDisplay(const QString& sequence) const;
    Q_INVOKABLE QVariantList shortcutKeys() const;
    Q_INVOKABLE QVariantMap shortcutParts(const QString& sequence) const;
    Q_PROPERTY(bool dataSaver READ isDataSaver WRITE setDataSaverProperty NOTIFY dataSaverChanged)
    Q_PROPERTY(int streamingMode READ getStreamingMode WRITE setStreamingModeProperty NOTIFY streamingModeChanged)
    Q_PROPERTY(bool gameMode READ isGameMode NOTIFY streamingModeChanged)
    bool isDataSaver() const { return dataSaver; }
    void setDataSaverProperty(bool on);
    int getStreamingMode() const { return dataSaver ? SM_DATA_SAVER : streamingMode; }
    void setStreamingModeProperty(int mode);
    bool isGameMode() const { return !dataSaver && streamingMode == SM_GAME; }
    Q_PROPERTY(bool compactDevices MEMBER compactDevices NOTIFY compactDevicesChanged)
    Q_PROPERTY(bool showLocalCursor MEMBER showLocalCursor NOTIFY showLocalCursorChanged)
    Q_PROPERTY(bool absoluteTouchMode MEMBER absoluteTouchMode NOTIFY absoluteTouchModeChanged)
    Q_PROPERTY(bool smartStreaming MEMBER smartStreaming NOTIFY smartStreamingChanged)
    Q_PROPERTY(bool framePacing MEMBER framePacing NOTIFY framePacingChanged)
    Q_PROPERTY(bool connectionWarnings MEMBER connectionWarnings NOTIFY connectionWarningsChanged)
    Q_PROPERTY(bool richPresence MEMBER richPresence NOTIFY richPresenceChanged)
    Q_PROPERTY(bool gamepadMouse MEMBER gamepadMouse NOTIFY gamepadMouseChanged)
    Q_PROPERTY(bool detectNetworkBlocking MEMBER detectNetworkBlocking NOTIFY detectNetworkBlockingChanged)
    Q_PROPERTY(bool showPerformanceOverlay MEMBER showPerformanceOverlay NOTIFY showPerformanceOverlayChanged)
    Q_PROPERTY(AudioConfig audioConfig MEMBER audioConfig NOTIFY audioConfigChanged)
    Q_PROPERTY(VideoCodecConfig videoCodecConfig MEMBER videoCodecConfig NOTIFY videoCodecConfigChanged)
    Q_PROPERTY(bool enableHdr MEMBER enableHdr NOTIFY enableHdrChanged)
    Q_PROPERTY(bool enableYUV444 MEMBER enableYUV444 NOTIFY enableYUV444Changed)
    Q_PROPERTY(VideoDecoderSelection videoDecoderSelection MEMBER videoDecoderSelection NOTIFY videoDecoderSelectionChanged)
    Q_PROPERTY(WindowMode windowMode MEMBER windowMode NOTIFY windowModeChanged)
    Q_PROPERTY(WindowMode recommendedFullScreenMode MEMBER recommendedFullScreenMode CONSTANT)
    Q_PROPERTY(UIDisplayMode uiDisplayMode MEMBER uiDisplayMode NOTIFY uiDisplayModeChanged)
    Q_PROPERTY(bool swapMouseButtons MEMBER swapMouseButtons NOTIFY mouseButtonsChanged)
    Q_PROPERTY(bool muteOnFocusLoss MEMBER muteOnFocusLoss NOTIFY muteOnFocusLossChanged)
    Q_PROPERTY(bool backgroundGamepad MEMBER backgroundGamepad NOTIFY backgroundGamepadChanged)
    Q_PROPERTY(bool reverseScrollDirection MEMBER reverseScrollDirection NOTIFY reverseScrollDirectionChanged)
    Q_PROPERTY(bool swapFaceButtons MEMBER swapFaceButtons NOTIFY swapFaceButtonsChanged)
    Q_PROPERTY(bool keepAwake MEMBER keepAwake NOTIFY keepAwakeChanged)
    Q_PROPERTY(bool localTextInput MEMBER localTextInput NOTIFY localTextInputChanged)
    Q_PROPERTY(CaptureSysKeysMode captureSysKeysMode MEMBER captureSysKeysMode NOTIFY captureSysKeysModeChanged)
    Q_PROPERTY(Language language MEMBER language NOTIFY languageChanged);
    Q_PROPERTY(QVariantList sharedLanguages READ sharedLanguages CONSTANT)
    QVariantList sharedLanguages() const;

    Q_INVOKABLE bool retranslate();
    // The language code used by the shared manual (en, zh-Hans, ja, de, ...).
    Q_INVOKABLE QString manualLanguage();

    // Directly accessible members for preferences
    int width;
    int height;
    int fps;
    int bitrateKbps;
    bool unlockBitrate;
    bool adaptiveResolution;
    bool enableVsync;
    bool gameOptimizations;
    bool playAudioOnHost;
    bool multiController;
    bool enableMdns;
    bool quitAppAfter;
    bool absoluteMouseMode;
    bool sharedClipboard;
    int uiTheme;
    int uiAccent;
    bool showTraffic;
    bool hideStreamTitleBar;
    bool autoMaximizeRemoteWindows;
    bool globalShortcutEnabled;
    QString globalShortcutSequence;
    bool dataSaver;
    int streamingMode;
    bool compactDevices;
    bool showLocalCursor;
    bool absoluteTouchMode;
    bool smartStreaming;
    bool framePacing;
    bool connectionWarnings;
    bool richPresence;
    bool gamepadMouse;
    bool detectNetworkBlocking;
    bool showPerformanceOverlay;
    bool swapMouseButtons;
    bool muteOnFocusLoss;
    bool backgroundGamepad;
    bool reverseScrollDirection;
    bool swapFaceButtons;
    bool keepAwake;
    bool localTextInput;
    int packetSize;
    AudioConfig audioConfig;
    VideoCodecConfig videoCodecConfig;
    bool enableHdr;
    bool enableYUV444;
    VideoDecoderSelection videoDecoderSelection;
    WindowMode windowMode;
    WindowMode recommendedFullScreenMode;
    UIDisplayMode uiDisplayMode;
    Language language;
    CaptureSysKeysMode captureSysKeysMode;

signals:
    void remoteAudioChanged();
    void remoteInputChanged();
    void displayModeChanged();
    void bitrateChanged();
    void unlockBitrateChanged();
    void adaptiveResolutionChanged();
    void displayPolicyChanged();
    void desktopAdjustmentChanged();
    void enableVsyncChanged();
    void gameOptimizationsChanged();
    void playAudioOnHostChanged();
    void multiControllerChanged();
    void unsupportedFpsChanged();
    void enableMdnsChanged();
    void quitAppAfterChanged();
    void absoluteMouseModeChanged();
    void sharedClipboardChanged();
    void uiThemeChanged();
    void uiAccentChanged();
    void showTrafficChanged();
    void hideStreamTitleBarChanged();
    void autoMaximizeRemoteWindowsChanged();
    void globalShortcutEnabledChanged();
    void globalShortcutSequenceChanged();
    void dataSaverChanged();
    void streamingModeChanged();
    void compactDevicesChanged();
    void showLocalCursorChanged();
    void absoluteTouchModeChanged();
    void audioConfigChanged();
    void videoCodecConfigChanged();
    void enableHdrChanged();
    void enableYUV444Changed();
    void videoDecoderSelectionChanged();
    void uiDisplayModeChanged();
    void windowModeChanged();
    void smartStreamingChanged();
    void framePacingChanged();
    void connectionWarningsChanged();
    void richPresenceChanged();
    void gamepadMouseChanged();
    void detectNetworkBlockingChanged();
    void showPerformanceOverlayChanged();
    void mouseButtonsChanged();
    void muteOnFocusLossChanged();
    void backgroundGamepadChanged();
    void reverseScrollDirectionChanged();
    void swapFaceButtonsChanged();
    void captureSysKeysModeChanged();
    void localTextInputChanged();
    void keepAwakeChanged();
    void languageChanged();

private:
    explicit StreamingPreferences(QQmlEngine *qmlEngine, const QString& deviceId = QString());
    QString m_DeviceId;

    QString getSuffixFromLanguage(Language lang);

    QQmlEngine* m_QmlEngine;
};

