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
inline constexpr const char* kGnomeTouchSchema = "org.gnome.desktop.peripherals.touchscreen";
inline constexpr const char* kGnomeTabletSchema = "org.gnome.desktop.peripherals.tablet";
inline constexpr const char* kGnomeTouchPath = "/org/gnome/desktop/peripherals/touchscreens/1209:0004/";
inline constexpr const char* kGnomeTabletPath = "/org/gnome/desktop/peripherals/tablets/1209:0006/";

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

inline bool validGnomeSpecField(const QString& field, bool allowEmpty) {
    if ((!allowEmpty && field.isEmpty()) || field.size() > 128) return false;
    for (const QChar ch : field) {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7F) return false;
    }
    return true;
}

inline bool validGnomeOutputSpec(const QStringList& spec) {
    return spec.size() == 3 &&
           validGnomeSpecField(spec[0], false) &&
           validGnomeSpecField(spec[1], false) &&
           validGnomeSpecField(spec[2], true);
}

inline QString escapeGVariantString(const QString& value) {
    QString out;
    out.reserve(value.size() + 2);
    out.append(QLatin1Char('\''));
    for (const QChar ch : value) {
        if (ch == QLatin1Char('\\') || ch == QLatin1Char('\'')) out.append(QLatin1Char('\\'));
        out.append(ch);
    }
    out.append(QLatin1Char('\''));
    return out;
}

inline QString gnomeOutputVariant(const QStringList& spec) {
    if (!validGnomeOutputSpec(spec)) return QString();
    return QStringLiteral("[%1, %2, %3]").arg(
        escapeGVariantString(spec[0]),
        escapeGVariantString(spec[1]),
        escapeGVariantString(spec[2]));
}

inline QStringList gnomeSetOutputArgs(const char* schema, const char* path, const QString& gvariant) {
    return {
        QStringLiteral("set"),
        QString::fromLatin1(schema) + QLatin1Char(':') + QString::fromLatin1(path),
        QStringLiteral("output"),
        gvariant,
    };
}

inline QStringList gnomeResetOutputArgs(const char* schema, const char* path) {
    return {
        QStringLiteral("reset"),
        QString::fromLatin1(schema) + QLatin1Char(':') + QString::fromLatin1(path),
        QStringLiteral("output"),
    };
}

inline QStringList gnomeTabletMappingArgs(bool absolute) {
    return {
        QStringLiteral("set"),
        QString::fromLatin1(kGnomeTabletSchema) + QLatin1Char(':') + QString::fromLatin1(kGnomeTabletPath),
        QStringLiteral("mapping"),
        absolute ? QStringLiteral("absolute") : QStringLiteral("relative"),
    };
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

    void configure(Backend backend, const QString& outputName, const QStringList& monitorSpec = {});
    void clear();

private slots:
    void onKWinDeviceAdded(const QString& sysName);
    void onInputDirectoryChanged();

private:
    void applyKWinAll();
    void applyKWinDevice(const QString& sysName);
    void applyHyprland(const QString& outputName);
    void applyX11();
    void applyGnome(const QStringList& monitorSpec);
    void runDetached(const QString& executable, const QStringList& args);

    bool m_Isolated = true;
    Backend m_Backend = Backend::None;
    QString m_OutputName;
    QStringList m_GnomeOutputSpec;
    bool m_KWinConnected = false;
    QFileSystemWatcher m_InputWatcher;
    QTimer m_X11Debounce;
};
