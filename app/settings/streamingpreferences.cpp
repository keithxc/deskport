#include "streamingpreferences.h"
#include "../../shared/deskport-core/include/deskport/protocol.h"
#ifndef DP_DISABLE_LOCAL_INPUT_ALIASES
#define DP_DISABLE_LOCAL_INPUT_ALIASES
#endif
#include "../../shared/deskport-core/portable/include/deskport/contracts.h"
#include "utils.h"
#include "backend/shortcutbinding.h"

#include <QSettings>
#include <QCryptographicHash>
#include <QMetaProperty>
#include <QTranslator>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QReadWriteLock>
#include <QtMath>

#include <QtDebug>

#define SER_STREAMSETTINGS "streamsettings"
#define SER_WIDTH "width"
#define SER_HEIGHT "height"
#define SER_FPS "fps"
#define SER_BITRATE "bitrate"
#define SER_UNLOCK_BITRATE "unlockbitrate"
#define SER_FULLSCREEN "fullscreen"
#define SER_VSYNC "vsync"
#define SER_GAMEOPTS "gameopts"
#define SER_HOSTAUDIO "hostaudio"
#define SER_MULTICONT "multicontroller"
#define SER_AUDIOCFG "audiocfg"
#define SER_VIDEOCFG "videocfg"
#define SER_HDR "hdr"
#define SER_YUV444 "yuv444"
#define SER_VIDEODEC "videodec"
#define SER_WINDOWMODE "windowmode"
#define SER_MDNS "mdns"
#define SER_QUITAPPAFTER "quitAppAfter"
#define SER_ABSMOUSEMODE "mouseacceleration"
#define SER_ABSTOUCHMODE "abstouchmode"
#define SER_STARTWINDOWED "startwindowed"
#define SER_FRAMEPACING "framepacing"
#define SER_CONNWARNINGS "connwarnings"
#define SER_UIDISPLAYMODE "uidisplaymode"
#define SER_RICHPRESENCE "richpresence"
#define SER_GAMEPADMOUSE "gamepadmouse"
#define SER_DEFAULTVER "defaultver"
#define SER_PACKETSIZE "packetsize"
#define SER_DETECTNETBLOCKING "detectnetblocking"
#define SER_SHOWPERFOVERLAY "showperfoverlay"
#define SER_SWAPMOUSEBUTTONS "swapmousebuttons"
#define SER_MUTEONFOCUSLOSS "muteonfocusloss"
#define SER_BACKGROUNDGAMEPAD "backgroundgamepad"
#define SER_REVERSESCROLL "reversescroll"
#define SER_SWAPFACEBUTTONS "swapfacebuttons"
#define SER_CAPTURESYSKEYS "capturesyskeys"
#define SER_KEEPAWAKE "keepawake"
#define SER_LANGUAGE "language"

#define CURRENT_DEFAULT_VER 3

static StreamingPreferences* s_GlobalPrefs;
static QReadWriteLock s_GlobalPrefsLock;

namespace {
// Application identity, discovery and presentation stay local. Everything else
// serialized by StreamingPreferences is a connection preference.
bool localSetting(const QString& key) {
    return key == "language" || key.startsWith("ui/") || key == "uidisplaymode" ||
        key == "startwindowed" || key == "mdns" || key == "defaultver" ||
        key == "datasaver" || key == "streamingMode"; // Global streaming mode applies to every device.
}
class DeviceSettings : public QSettings {
public:
    explicit DeviceSettings(const QString& id) : prefix(id.isEmpty() ? QString() :
        "devices/" + QString::fromLatin1(QCryptographicHash::hash(id.toLower().toUtf8(), QCryptographicHash::Sha256).toHex()) + "/") {}
    QVariant value(const QString& key, const QVariant& fallback = QVariant()) const {
        const auto inherited = QSettings::value(key, fallback);
        return prefix.isEmpty() || localSetting(key) ? inherited : QSettings::value(prefix + key, inherited);
    }
    void setValue(const QString& key, const QVariant& value) {
        if (!prefix.isEmpty() && localSetting(key)) return;
        QSettings::setValue(prefix + key, value);
    }
private:
    QString prefix;
};
}
StreamingPreferences::StreamingPreferences(QQmlEngine *qmlEngine, const QString& deviceId)
    : m_DeviceId(deviceId), m_QmlEngine(qmlEngine)
{
    reload();
}

StreamingPreferences* StreamingPreferences::get(QQmlEngine *qmlEngine)
{
    {
        QReadLocker readGuard(&s_GlobalPrefsLock);

        // If we have a preference object and it's associated with a QML engine or
        // if the caller didn't specify a QML engine, return the existing object.
        if (s_GlobalPrefs && (s_GlobalPrefs->m_QmlEngine || !qmlEngine)) {
            // The lifetime logic here relies on the QML engine also being a singleton.
            Q_ASSERT(!qmlEngine || s_GlobalPrefs->m_QmlEngine == qmlEngine);
            return s_GlobalPrefs;
        }
    }

    {
        QWriteLocker writeGuard(&s_GlobalPrefsLock);

        // If we already have an preference object but the QML engine is now available,
        // associate the QML engine with the preferences.
        if (s_GlobalPrefs) {
            if (!s_GlobalPrefs->m_QmlEngine) {
                s_GlobalPrefs->m_QmlEngine = qmlEngine;
            }
            else {
                // We could reach this codepath if another thread raced with us
                // and created the object while we were outside the pref lock.
                Q_ASSERT(!qmlEngine || s_GlobalPrefs->m_QmlEngine == qmlEngine);
            }
        }
        else {
            s_GlobalPrefs = new StreamingPreferences(qmlEngine);
        }

        return s_GlobalPrefs;
    }
}

StreamingPreferences* StreamingPreferences::forDevice(const QString& hostId) {
    auto prefs = new StreamingPreferences(nullptr, hostId);
    QQmlEngine::setObjectOwnership(prefs, QQmlEngine::JavaScriptOwnership);
    return prefs;
}
StreamingPreferences* StreamingPreferences::snapshot(const QString& hostId, QObject* owner, bool copyCurrent) const {
    auto prefs = new StreamingPreferences(nullptr, hostId);
    // Explicit CLI preferences and adaptive continuations retain their exact
    // values. Normal connections read the chosen device's saved profile.
    if (copyCurrent || this != s_GlobalPrefs) {
        for (int i = metaObject()->propertyOffset(); i < metaObject()->propertyCount(); ++i) {
            const auto property = metaObject()->property(i);
            if (property.isWritable()) property.write(prefs, property.read(this));
        }
        prefs->packetSize = packetSize;
    }
    prefs->setParent(owner);
    return prefs;
}

QVariantList StreamingPreferences::desktopAdjustmentChoices() const {
    QVariantList values;
    for (double choice : dp_catalog_tuning_values) values.append(choice);
    return values;
}
QStringList StreamingPreferences::desktopAdjustmentLabels() const {
    QStringList labels;
    for (const char *label : dp_catalog_tuning_labels) labels.append(QString::fromLatin1(label));
    return labels;
}

bool StreamingPreferences::validDesktopAdjustment(double value) {
    for (double choice : dp_catalog_tuning_values)
        if (qAbs(choice - value) < 0.000001) return true;
    return false;
}
bool StreamingPreferences::saveDesktopAdjustment(const QString& hostId, double value) {
    if (hostId.isEmpty() || !validDesktopAdjustment(value)) return false;
    DeviceSettings settings(hostId);
    settings.setValue("desktopAdjustment", value); settings.sync();
    return settings.status() == QSettings::NoError;
}

QString StreamingPreferences::shortcutFromKey(int key, int modifiers) const
{
    return ShortcutBinding::fromEvent(key, modifiers);
}

QString StreamingPreferences::shortcutDisplay(const QString& sequence) const
{
    return ShortcutBinding::display(sequence);
}

QVariantList StreamingPreferences::shortcutKeys() const
{
    QVariantList choices;
    for (const int key : ShortcutBinding::supportedKeys())
        choices.append(QVariantMap{{"key", key}, {"label", QKeySequence(key).toString(QKeySequence::NativeText)}});
    return choices;
}

QVariantMap StreamingPreferences::shortcutParts(const QString& sequence) const
{
    const auto binding = ShortcutBinding::parse(sequence);
    return {{"key", binding.key}, {"modifiers", int(ShortcutBinding::eventModifiers(binding.modifiers))}};
}

void StreamingPreferences::reload()
{
    DeviceSettings settings(m_DeviceId);

    int defaultVer = settings.value(SER_DEFAULTVER, 0).toInt();

#ifdef Q_OS_DARWIN
    recommendedFullScreenMode = WindowMode::WM_FULLSCREEN_DESKTOP;
#else
    // Wayland doesn't support modesetting, so use fullscreen desktop mode.
    if (WMUtils::isRunningWayland()) {
        recommendedFullScreenMode = WindowMode::WM_FULLSCREEN_DESKTOP;
    }
    else {
        recommendedFullScreenMode = WindowMode::WM_FULLSCREEN;
    }
#endif

    remoteInput = settings.value("remoteInput", true).toBool();
    remoteAudio = settings.value("remoteAudio", true).toBool();
    width = settings.value(SER_WIDTH, 1280).toInt();
    height = settings.value(SER_HEIGHT, 720).toInt();
    fps = settings.value(SER_FPS, 60).toInt();
    enableYUV444 = settings.value(SER_YUV444, false).toBool();
    bitrateKbps = settings.value(SER_BITRATE, getDefaultBitrate(width, height, fps, enableYUV444)).toInt();
    unlockBitrate = settings.value(SER_UNLOCK_BITRATE, false).toBool();
    adaptiveResolution = settings.value("adaptiveResolution", true).toBool();
    desktopAdjustment = settings.value("desktopAdjustment", dp_catalog_tuning_values[DP_CATALOG_TUNING_DEFAULT_INDEX]).toDouble();
    if (!validDesktopAdjustment(desktopAdjustment)) desktopAdjustment = dp_catalog_tuning_values[DP_CATALOG_TUNING_DEFAULT_INDEX];
    displayPolicyExplicit = settings.contains("displayPolicy");
    displayPolicy = settings.value("displayPolicy", DP_CATALOG_POLICY_DEFAULT).toInt();
    if (!DPDisplayPolicyValid(displayPolicy)) displayPolicy = DP_CATALOG_POLICY_DEFAULT;
    enableVsync = settings.value(SER_VSYNC, true).toBool();
    gameOptimizations = settings.value(SER_GAMEOPTS, false).toBool();
    playAudioOnHost = settings.value(SER_HOSTAUDIO, true).toBool();
    multiController = settings.value(SER_MULTICONT, false).toBool();
    enableMdns = settings.value(SER_MDNS, true).toBool();
    quitAppAfter = settings.value(SER_QUITAPPAFTER, false).toBool();
    absoluteMouseMode = settings.value(SER_ABSMOUSEMODE, true).toBool();
    sharedClipboard = settings.value("sharedClipboard", true).toBool();
    uiTheme = settings.value("ui/uiTheme", 0).toInt();
    uiAccent = qBound(0, settings.value("ui/accent", 0).toInt(), 4);
    showTraffic = settings.value("ui/showTraffic", false).toBool();
    hideStreamTitleBar = settings.value("ui/hideStreamTitleBar", false).toBool();
    autoMaximizeRemoteWindows = settings.value("ui/autoMaximizeRemoteWindows", false).toBool();
    globalShortcutEnabled = settings.value("ui/globalShortcutEnabled", true).toBool();
    globalShortcutSequence = ShortcutBinding::parse(settings.value("ui/globalShortcutSequence",
        ShortcutBinding::defaultSequence()).toString()).portable();
    if (globalShortcutSequence.isEmpty()) globalShortcutSequence = ShortcutBinding::defaultSequence();
    dataSaver = settings.value("datasaver", false).toBool();
    if (settings.contains("streamingMode")) {
        const int loadedMode = settings.value("streamingMode", SM_STANDARD).toInt();
        streamingMode = dp_contract_stream_mode_valid(loadedMode) ? loadedMode : SM_STANDARD;
        dataSaver = (streamingMode == SM_DATA_SAVER);
    } else {
        streamingMode = dataSaver ? SM_DATA_SAVER : SM_STANDARD;
    }
    compactDevices = settings.value("ui/compactDevices", true).toBool();
    showLocalCursor = settings.value("showLocalCursor", true).toBool();
    absoluteTouchMode = settings.value(SER_ABSTOUCHMODE, true).toBool();
    smartStreaming = settings.value("smartStreaming", true).toBool();
    framePacing = settings.value(SER_FRAMEPACING, false).toBool();
    connectionWarnings = settings.value(SER_CONNWARNINGS, true).toBool();
    richPresence = settings.value(SER_RICHPRESENCE, false).toBool();
    gamepadMouse = settings.value(SER_GAMEPADMOUSE, false).toBool();
    detectNetworkBlocking = settings.value(SER_DETECTNETBLOCKING, true).toBool();
    showPerformanceOverlay = settings.value(SER_SHOWPERFOVERLAY, false).toBool();
    packetSize = settings.value(SER_PACKETSIZE, 0).toInt();
    swapMouseButtons = settings.value(SER_SWAPMOUSEBUTTONS, false).toBool();
    muteOnFocusLoss = settings.value(SER_MUTEONFOCUSLOSS, true).toBool();
    backgroundGamepad = settings.value(SER_BACKGROUNDGAMEPAD, false).toBool();
    reverseScrollDirection = settings.value(SER_REVERSESCROLL, false).toBool();
    swapFaceButtons = settings.value(SER_SWAPFACEBUTTONS, false).toBool();
    keepAwake = settings.value(SER_KEEPAWAKE, false).toBool();
    enableHdr = settings.value(SER_HDR, false).toBool();
    localTextInput = settings.value("localTextInput", false).toBool();
    captureSysKeysMode = static_cast<CaptureSysKeysMode>(settings.value(SER_CAPTURESYSKEYS,
                                                         static_cast<int>(CaptureSysKeysMode::CSK_ALWAYS)).toInt());
    audioConfig = static_cast<AudioConfig>(settings.value(SER_AUDIOCFG,
                                                  static_cast<int>(AudioConfig::AC_STEREO)).toInt());
    // The codec is always chosen automatically. Ignore a codec forced by an
    // older version, which no setting could change back.
    videoCodecConfig = VCC_AUTO;
    videoDecoderSelection = static_cast<VideoDecoderSelection>(settings.value(SER_VIDEODEC,
                                                  static_cast<int>(VideoDecoderSelection::VDS_AUTO)).toInt());
    windowMode = static_cast<WindowMode>(settings.value(SER_WINDOWMODE,
                                                        // Try to load from the old preference value too
                                                        static_cast<int>(settings.value(SER_FULLSCREEN, false).toBool() ?
                                                                             recommendedFullScreenMode : WindowMode::WM_WINDOWED)).toInt());
    uiDisplayMode = static_cast<UIDisplayMode>(settings.value(SER_UIDISPLAYMODE,
                                               static_cast<int>(settings.value(SER_STARTWINDOWED, true).toBool() ? UIDisplayMode::UI_WINDOWED
                                                                                                                 : UIDisplayMode::UI_MAXIMIZED)).toInt());
    language = static_cast<Language>(settings.value(SER_LANGUAGE,
                                                    static_cast<int>(Language::LANG_AUTO)).toInt());


    // Perform default settings updates as required based on last default version
    if (defaultVer < 1) {
#ifdef Q_OS_DARWIN
        // Update window mode setting on macOS from full-screen (old default) to borderless windowed (new default)
        if (windowMode == WindowMode::WM_FULLSCREEN) {
            windowMode = WindowMode::WM_FULLSCREEN_DESKTOP;
        }
#endif
    }
    if (defaultVer < 2) {
        if (windowMode == WindowMode::WM_FULLSCREEN && WMUtils::isRunningWayland()) {
            windowMode = WindowMode::WM_FULLSCREEN_DESKTOP;
        }
    }
    if (defaultVer < 3) {
        // DeskPort's desktop workflow expects remote shortcuts and plain-text
        // clipboard sharing to work without configuring both peers first.
        captureSysKeysMode = CaptureSysKeysMode::CSK_ALWAYS;
        sharedClipboard = true;
        settings.setValue(SER_CAPTURESYSKEYS, captureSysKeysMode);
        settings.setValue("sharedClipboard", sharedClipboard);
        settings.setValue(SER_DEFAULTVER, CURRENT_DEFAULT_VER);
    }

    // Fixup VCC value to the new settings format with codec and HDR separate
    if (settings.value(SER_VIDEOCFG).toInt() == VCC_FORCE_HEVC_HDR_DEPRECATED) {
        enableHdr = true;
    }
}

bool StreamingPreferences::retranslate()
{
    static QTranslator* translator = nullptr;

#if QT_VERSION < QT_VERSION_CHECK(5, 10, 0)
    if (m_QmlEngine != nullptr) {
        // Dynamic retranslation is not supported until Qt 5.10
        return false;
    }
#endif

    QTranslator* newTranslator = new QTranslator();
    QString languageSuffix = getSuffixFromLanguage(language);
    QGuiApplication::setLayoutDirection(QLocale(languageSuffix).textDirection());

    // Remove the old translator, even if we can't load a new one.
    // Otherwise we'll be stuck with the old translated values instead
    // of defaulting to English.
    if (translator != nullptr) {
        QCoreApplication::removeTranslator(translator);
        delete translator;
        translator = nullptr;
    }

    if (newTranslator->load(QString(":/languages/qml_") + languageSuffix)) {
        qInfo() << "Successfully loaded translation for" << languageSuffix;

        translator = newTranslator;
        QCoreApplication::installTranslator(translator);
    }
    else {
        qInfo() << "No translation available for" << languageSuffix;
        delete newTranslator;
    }

    if (m_QmlEngine != nullptr) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
        // This is a dynamic retranslation from the settings page.
        // We have to kick the QML engine into reloading our text.
        m_QmlEngine->retranslate();
#else
        // Unreachable below Qt 5.10 due to the check above
        Q_ASSERT(false);
#endif
    }
    else {
        // This is a translation from a non-QML context, which means
        // it is probably app startup. There's nothing to refresh.
    }

    return true;
}

QString StreamingPreferences::manualLanguage()
{
    // The manual uses script names where the catalogs use regions.
    const QString suffix = getSuffixFromLanguage(language);
    if (suffix.startsWith("zh")) return suffix == "zh_TW" ? "zh-Hant" : "zh-Hans";
    return suffix.section('_', 0, 0);
}

QVariantList StreamingPreferences::sharedLanguages() const
{
    QFile file(":/i18n/languages.json");
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QMap<QString, Language> values = {
        {"en", LANG_EN}, {"zh_CN", LANG_ZH_CN}, {"zh_TW", LANG_ZH_TW},
        {"ja", LANG_JA}, {"fr", LANG_FR}, {"de", LANG_DE}, {"ar", LANG_AR},
        {"ko", LANG_KO}, {"pt", LANG_PT}, {"es", LANG_ES}, {"bo", LANG_BO},
        {"it", LANG_IT}, {"ru", LANG_RU}, {"id", LANG_ID}, {"tr", LANG_TR},
        {"vi", LANG_VI}, {"th", LANG_TH}, {"nl", LANG_NL}, {"pl", LANG_PL},
        {"uk", LANG_UK}, {"hi", LANG_HI}, {"ms", LANG_MS}
    };
    QVariantList result;
    for (const auto &entry : QJsonDocument::fromJson(file.readAll()).array()) {
        const auto locale = entry.toObject();
        const auto code = locale.value("qt").toString();
        if (values.contains(code))
            result.append(QVariantMap{{"label", locale.value("name").toString()}, {"value", static_cast<int>(values.value(code))}});
    }
    return result;
}

QString StreamingPreferences::getSuffixFromLanguage(StreamingPreferences::Language lang)
{
    switch (lang)
    {
    case LANG_DE:
        return "de";
    case LANG_EN:
        return "en";
    case LANG_FR:
        return "fr";
    case LANG_ZH_CN:
        return "zh_CN";
    case LANG_NB_NO:
        return "nb_NO";
    case LANG_RU:
        return "ru";
    case LANG_ES:
        return "es";
    case LANG_JA:
        return "ja";
    case LANG_VI:
        return "vi";
    case LANG_TH:
        return "th";
    case LANG_KO:
        return "ko";
    case LANG_HU:
        return "hu";
    case LANG_NL:
        return "nl";
    case LANG_SV:
        return "sv";
    case LANG_TR:
        return "tr";
    case LANG_UK:
        return "uk";
    case LANG_ZH_TW:
        return "zh_TW";
    case LANG_PT:
        return "pt";
    case LANG_PT_BR:
        return "pt_BR";
    case LANG_EL:
        return "el";
    case LANG_IT:
        return "it";
    case LANG_HI:
        return "hi";
    case LANG_PL:
        return "pl";
    case LANG_CS:
        return "cs";
    case LANG_HE:
        return "he";
    case LANG_CKB:
        return "ckb";
    case LANG_LT:
        return "lt";
    case LANG_ET:
        return "et";
    case LANG_AR:
        return "ar";
    case LANG_BO:
        return "bo";
    case LANG_ID:
        return "id";
    case LANG_MS:
        return "ms";
    case LANG_AUTO:
    default:
        // Regional Chinese locales must select a script, not fall back to English.
        // For example, zh_HK should use the Traditional Chinese catalog.
        const QLocale locale = QLocale::system();
        if (locale.language() == QLocale::Chinese) {
            return locale.script() == QLocale::TraditionalHanScript ? "zh_TW" : "zh_CN";
        }
        return locale.name();
    }
}

void StreamingPreferences::save()
{
    DeviceSettings settings(m_DeviceId);

    settings.setValue("remoteInput", remoteInput);
    settings.setValue("remoteAudio", remoteAudio);
    settings.setValue(SER_WIDTH, width);
    settings.setValue(SER_HEIGHT, height);
    settings.setValue(SER_FPS, fps);
    settings.setValue(SER_BITRATE, bitrateKbps);
    settings.setValue(SER_UNLOCK_BITRATE, unlockBitrate);
    settings.setValue("adaptiveResolution", adaptiveResolution);
    if (displayPolicyExplicit || displayPolicy != DP_CATALOG_POLICY_DEFAULT || settings.contains("displayPolicy")) {
        settings.setValue("displayPolicy", displayPolicy);
        displayPolicyExplicit = true;
    }
    settings.setValue("desktopAdjustment", validDesktopAdjustment(desktopAdjustment) ? desktopAdjustment : dp_catalog_tuning_values[DP_CATALOG_TUNING_DEFAULT_INDEX]);
    settings.setValue(SER_VSYNC, enableVsync);
    settings.setValue(SER_GAMEOPTS, gameOptimizations);
    settings.setValue(SER_HOSTAUDIO, playAudioOnHost);
    settings.setValue(SER_MULTICONT, multiController);
    settings.setValue(SER_MDNS, enableMdns);
    settings.setValue(SER_QUITAPPAFTER, quitAppAfter);
    settings.setValue(SER_ABSMOUSEMODE, absoluteMouseMode);
    settings.setValue("sharedClipboard", sharedClipboard);
    settings.setValue("ui/uiTheme", uiTheme);
    settings.setValue("ui/accent", uiAccent);
    settings.setValue("ui/showTraffic", showTraffic);
    settings.setValue("ui/hideStreamTitleBar", hideStreamTitleBar);
    settings.setValue("ui/autoMaximizeRemoteWindows", autoMaximizeRemoteWindows);
    settings.setValue("ui/globalShortcutEnabled", globalShortcutEnabled);
    const auto shortcut = ShortcutBinding::parse(globalShortcutSequence).portable();
    settings.setValue("ui/globalShortcutSequence", shortcut.isEmpty() ? ShortcutBinding::defaultSequence() : shortcut);
    const int normalizedMode = dataSaver ? SM_DATA_SAVER
        : (dp_contract_stream_mode_valid(streamingMode) && streamingMode != SM_DATA_SAVER ? streamingMode : SM_STANDARD);
    streamingMode = normalizedMode;
    settings.setValue("streamingMode", streamingMode);
    settings.setValue("datasaver", dataSaver);
    settings.setValue("ui/compactDevices", compactDevices);
    settings.setValue("showLocalCursor", showLocalCursor);
    settings.setValue(SER_ABSTOUCHMODE, absoluteTouchMode);
    settings.setValue("smartStreaming", smartStreaming);
    settings.setValue(SER_FRAMEPACING, framePacing);
    settings.setValue(SER_CONNWARNINGS, connectionWarnings);
    settings.setValue(SER_RICHPRESENCE, richPresence);
    settings.setValue(SER_GAMEPADMOUSE, gamepadMouse);
    settings.setValue(SER_PACKETSIZE, packetSize);
    settings.setValue(SER_DETECTNETBLOCKING, detectNetworkBlocking);
    settings.setValue(SER_SHOWPERFOVERLAY, showPerformanceOverlay);
    settings.setValue(SER_AUDIOCFG, static_cast<int>(audioConfig));
    settings.setValue(SER_HDR, enableHdr);
    settings.setValue(SER_YUV444, enableYUV444);
    settings.setValue(SER_VIDEOCFG, static_cast<int>(videoCodecConfig));
    settings.setValue(SER_VIDEODEC, static_cast<int>(videoDecoderSelection));
    settings.setValue(SER_WINDOWMODE, static_cast<int>(windowMode));
    settings.setValue(SER_UIDISPLAYMODE, static_cast<int>(uiDisplayMode));
    settings.setValue(SER_LANGUAGE, static_cast<int>(language));
    settings.setValue(SER_DEFAULTVER, CURRENT_DEFAULT_VER);
    settings.setValue(SER_SWAPMOUSEBUTTONS, swapMouseButtons);
    settings.setValue(SER_MUTEONFOCUSLOSS, muteOnFocusLoss);
    settings.setValue(SER_BACKGROUNDGAMEPAD, backgroundGamepad);
    settings.setValue(SER_REVERSESCROLL, reverseScrollDirection);
    settings.setValue(SER_SWAPFACEBUTTONS, swapFaceButtons);
    settings.setValue(SER_CAPTURESYSKEYS, captureSysKeysMode);
    settings.setValue("localTextInput", localTextInput);
    settings.setValue(SER_KEEPAWAKE, keepAwake);
}

void StreamingPreferences::setDataSaverProperty(bool on)
{
    const int nextMode = on ? SM_DATA_SAVER
        : (streamingMode == SM_DATA_SAVER ? SM_STANDARD : streamingMode);
    const bool saverFlipped = (dataSaver != on);
    const bool modeFlipped = (streamingMode != nextMode);
    dataSaver = on;
    streamingMode = nextMode;
    if (saverFlipped) emit dataSaverChanged();
    if (modeFlipped || saverFlipped) emit streamingModeChanged();
}

void StreamingPreferences::setStreamingModeProperty(int mode)
{
    const int normalized = dp_contract_stream_mode_valid(mode) ? mode : SM_STANDARD;
    const bool nextSaver = (normalized == SM_DATA_SAVER);
    const bool saverFlipped = (dataSaver != nextSaver);
    const bool modeFlipped = (streamingMode != normalized);
    streamingMode = normalized;
    dataSaver = nextSaver;
    if (saverFlipped) emit dataSaverChanged();
    if (modeFlipped || saverFlipped) emit streamingModeChanged();
}

int StreamingPreferences::getDefaultBitrate(int width, int height, int fps, bool yuv444)
{
    // Don't scale bitrate linearly beyond 60 FPS. It's definitely not a linear
    // bitrate increase for frame rate once we get to values that high.
    float frameRateFactor = (fps <= 60 ? fps : (qSqrt(fps / 60.f) * 60.f)) / 30.f;

    // TODO: Collect some empirical data to see if these defaults make sense.
    // We're just using the values that the Shield used, as we have for years.
    static const struct resTable {
        int pixels;
        int factor;
    } resTable[] {
        { 640 * 360, 1 },
        { 854 * 480, 2 },
        { 1280 * 720, 5 },
        { 1920 * 1080, 10 },
        { 2560 * 1440, 20 },
        { 3840 * 2160, 40 },
        { -1, -1 },
    };

    // Calculate the resolution factor by linear interpolation of the resolution table
    float resolutionFactor;
    int pixels = width * height;
    for (int i = 0;; i++) {
        if (pixels == resTable[i].pixels) {
            // We can bail immediately for exact matches
            resolutionFactor = resTable[i].factor;
            break;
        }
        else if (pixels < resTable[i].pixels) {
            if (i == 0) {
                // Never go below the lowest resolution entry
                resolutionFactor = resTable[i].factor;
            }
            else {
                // Interpolate between the entry greater than the chosen resolution (i) and the entry less than the chosen resolution (i-1)
                resolutionFactor = ((float)(pixels - resTable[i-1].pixels) / (resTable[i].pixels - resTable[i-1].pixels)) * (resTable[i].factor - resTable[i-1].factor) + resTable[i-1].factor;
            }
            break;
        }
        else if (resTable[i].pixels == -1) {
            // Never go above the highest resolution entry
            resolutionFactor = resTable[i-1].factor;
            break;
        }
    }

    if (yuv444) {
        // This is rough estimation based on the fact that 4:4:4 doubles the amount of raw YUV data compared to 4:2:0
        resolutionFactor *= 2;
    }

    return qRound(resolutionFactor * frameRateFactor) * 1000;
}
