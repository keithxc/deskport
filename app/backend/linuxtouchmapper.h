#pragma once
#include <QObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QFileSystemWatcher>
#include <QTimer>

namespace LinuxTouchMapping {

inline constexpr const char* kTouchDeviceBase = "DeskPort Touch";
inline constexpr const char* kPenDeviceBase = "DeskPort Pen";

inline bool isDeskPortPointerDevice(const QString& name) {
    const auto touch = QString::fromLatin1(kTouchDeviceBase);
    const auto pen = QString::fromLatin1(kPenDeviceBase);
    return name == touch || name == pen ||
           name.startsWith(touch + QLatin1String(" (")) ||
           name.startsWith(pen + QLatin1String(" ("));
}

inline QStringList deviceNamesForSeat(const QString& seat) {
    const QString suffix = (!seat.isEmpty() && seat != QLatin1String("seat0"))
        ? QStringLiteral(" (%1)").arg(seat) : QString();
    return {
        QString::fromLatin1(kTouchDeviceBase) + suffix,
        QString::fromLatin1(kPenDeviceBase) + suffix,
    };
}

inline QString hyprlandDeviceKey(const QString& deviceName) {
    QString key = deviceName.trimmed().toLower();
    key.replace(QLatin1Char(' '), QLatin1Char('-'));
    return key;
}

inline QStringList hyprlandBindArgs(const QString& deviceKey, const QString& outputName) {
    return {
        QStringLiteral("keyword"),
        QStringLiteral("device[%1]:output").arg(deviceKey),
        outputName,
    };
}

inline QStringList xinputBindArgs(const QString& deviceName, const QString& outputName) {
    return {
        QStringLiteral("map-to-output"),
        deviceName,
        outputName,
    };
}

inline bool validOutputName(const QString& output) {
    return !output.isEmpty() && output.size() <= 128 &&
           output != QLatin1String("DeskPort-pending") &&
           !output.contains(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")));
}

} // namespace LinuxTouchMapping

// Maps DeskPort's own virtual touch and pen devices to the active virtual
// display output on Linux compositors without touching physical input devices.
class LinuxTouchMapper : public QObject {
    Q_OBJECT
public:
    enum class Backend {
        None,
        KWin,
        Hyprland,
        X11,
        Gnome,
    };

    explicit LinuxTouchMapper(bool isolated, QObject* parent = nullptr);
    ~LinuxTouchMapper() override;

    void configure(Backend backend, const QString& outputName);
    void clear();

private slots:
    void onKWinDeviceAdded(const QString& sysName);
    void onInputDirectoryChanged();

private:
    void applyKWinAll();
    void applyKWinDevice(const QString& sysName);
    void applyHyprland(const QString& outputName);
    void applyX11();
    void runDetached(const QString& executable, const QStringList& args);

    bool m_Isolated = true;
    Backend m_Backend = Backend::None;
    QString m_OutputName;
    bool m_KWinConnected = false;
    QFileSystemWatcher m_InputWatcher;
    QTimer m_X11Debounce;
};
