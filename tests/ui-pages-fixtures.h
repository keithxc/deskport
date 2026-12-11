#pragma once
#include "trafficbudget.h"
#include "backend/shortcutbinding.h"
#include <QSignalSpy>
#include "diagnostics.h"
#include <QDesktopServices>
#include <algorithm>
#include <cmath>
#include <QtTest>
#include <QRegularExpression>
#include <QDateTime>
#include <QApplication>
#include <QSettings>
#include <QQmlEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QQuickItem>
#include <QPointer>
#include <QTranslator>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <functional>
#include <QAbstractListModel>
#include <QDir>
#include "peermanager.h"
#include "hostlayout.h"
#include "manual.h"
#include "peerstore.h"
#include "singleinstance.h"
#include "../shared/deskport-core/portable/include/deskport/catalog.h"

inline QQuickItem* findVisual(QQuickItem* item, const QString& name, bool visibleOnly = false) {
    if (item->objectName() == name && (!visibleOnly || item->isVisible())) return item;
    for (auto child : item->childItems()) if (auto found = findVisual(child, name, visibleOnly)) return found;
    return nullptr;
}
inline QByteArray credential(const char* name) {
    QFile f(qEnvironmentVariable(name)); if (!f.open(QIODevice::ReadOnly)) return {}; return f.readAll();
}
class TestGlobalShortcut : public QObject {
    Q_OBJECT
public:
    bool recording = false;
    QPointer<QWindow> recordingWindow;
    Q_INVOKABLE void setRecording(bool value) { recording = value; }
    Q_INVOKABLE void setRecordingWindow(QWindow* window) { recordingWindow = window; }
};
class TestUpdates : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status MEMBER status CONSTANT)
    Q_PROPERTY(QString latestVersion MEMBER version CONSTANT)
    Q_PROPERTY(QString releaseNotes MEMBER notes CONSTANT)
    Q_PROPERTY(QString publishedAt MEMBER date CONSTANT)
    Q_PROPERTY(QString releaseUrl MEMBER url CONSTANT)
public:
    QString status = "available", version = "0.4.6", notes = "Release notes", date = "2026-09-21", url = "https://github.com/keithxc/deskport/releases/tag/v0.4.6";
    Q_INVOKABLE void start() {}
};
class TestPresentation : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString backdrop MEMBER backdrop NOTIFY backdropChanged)
public:
    QString backdrop;
signals:
    void backdropChanged();
};
// QML wiring fixture; the native renderer is exercised by --canvas-self-test.
class TestCanvas : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QObject* presentation MEMBER presentation)
    Q_PROPERTY(bool frameReady MEMBER ready NOTIFY readyChanged)
    Q_PROPERTY(bool transitionWaiting MEMBER waiting)
    Q_PROPERTY(bool textInputEnabled MEMBER textInput)
    Q_PROPERTY(bool cursorHidden MEMBER cursorHidden)
    Q_PROPERTY(bool captureRequested MEMBER capture)
    Q_PROPERTY(bool relativePointer MEMBER relative)
    Q_PROPERTY(QVariantMap pointerRegion MEMBER pointerRegion)
public:
    using QQuickItem::QQuickItem;
    QObject* presentation = nullptr;
    bool ready = false, waiting = false, textInput = false, cursorHidden = false, capture = false, relative = false;
    QVariantMap pointerRegion;
signals:
    void readyChanged();
    void viewportChanged(QJsonObject state);
    void input(QJsonObject event);
    void transitionCancelRequested();
};
class TestSession : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_PROPERTY(QString hostId READ hostId CONSTANT)
    Q_PROPERTY(QString hostName READ hostName CONSTANT)
    QString hostId() const { return "device-a"; }
    QString hostName() const { return "Studio"; }
    Q_INVOKABLE QVariantMap traffic() const { return {{"received",862000000.0},{"sent",18000000.0}}; }
    Q_PROPERTY(bool viewerReady READ viewerReady NOTIFY viewerReadyChanged)
    bool nativeReady = false, viewerRequested = true;
    bool viewerReady() const { return nativeReady; }
    Q_INVOKABLE void setViewerRequested(bool visible) { viewerRequested = visible; }
    void makeViewerReady() { nativeReady = true; emit viewerReadyChanged(); }
    bool quiet = false;
    Q_INVOKABLE bool quietRecovery() const { return quiet; }
    int delay = 0; bool cancelled = false;
    Q_INVOKABLE int retryDelay() const { return delay; }
    Q_INVOKABLE void cancelRecovery() { cancelled = true; }
    int executions = 0;
    QQuickWindow* receivedWindow = nullptr;
    TestSession* next = nullptr;
    bool refuseContinuation = false;
    std::function<void()> duringExec;
    Q_INVOKABLE bool adaptiveRestartPending() const { return next != nullptr; }
    Q_INVOKABLE TestSession* adaptiveContinuation() { auto value = refuseContinuation ? nullptr : next; next = nullptr; return value; }
    Q_INVOKABLE void exec(QQuickWindow* window) { receivedWindow = window; ++executions; if (duringExec) duringExec(); }
    int lastMode = -1;
    Q_INVOKABLE void setStreamingMode(int mode) { lastMode = mode; }
    Q_INVOKABLE void setDataSaver(bool on) { lastMode = on ? 2 : 0; }
signals:
    void viewerReadyChanged();
    void stageStarting(QString stage);
    void stageFailed(QString stage, int error, QString ports);
    void connectionStarted();
    void displayLaunchError(QString text);
    void displayLaunchWarning(QString text);
    void quitStarting();
    void sessionFinished(int result);
    void readyForDeletion();
};
class TestComputers : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString currentGroup READ currentGroup WRITE setCurrentGroup NOTIFY currentGroupChanged)
public:
    using QAbstractListModel::QAbstractListModel;
    // Synthetic devices arranged by the real layout rules, stored in memory only.
    QStringList devices{"device-a","device-b"};
    Q_INVOKABLE void setDeviceCount(int count) {
        beginResetModel(); devices = {"device-a", "device-b"};
        for (int i=2; i<count; ++i) devices.append(QString("fixture-%1").arg(i));
        endResetModel();
    }
    // Shared by every model instance, like the saved layout, so a group's
    // folder model sees groups made on the device list.
    static inline QVariantList stored; static inline bool hasStored = false;
    static void resetLayout() { stored.clear(); hasStored = false; }
    QString group;
    // Screenshots show the trailing add card; behavior checks run without it.
    bool showAdd = false;
    // The second device's state for screenshots: 0 online, 1 checking, 2 offline.
    int secondState = 0;
    Q_INVOKABLE void setSecondState(int state) { beginResetModel(); secondState = state; endResetModel(); }
    bool hasAdd() const { return showAdd && group.isEmpty(); }
    Q_INVOKABLE void setShowAdd(bool value) { beginResetModel(); showAdd = value; endResetModel(); }
    HostLayout layout() { return HostLayout(stored, hasStored, {}, [](const QVariantList& items){ stored = items; hasStored = true; }); }
    QVector<HostLayout::Entry> rows() const { return const_cast<TestComputers*>(this)->layout().entries(devices, group); }
    Q_INVOKABLE QString hostIdAt(int index) const { const auto list=rows(); return index>=0 && index<list.size() ? list[index].id : QString(); }
    Q_INVOKABLE void initialize(QObject*) {}
    Q_INVOKABLE void refreshFavorites() {}
    QString currentGroup() const { return group; }
    void setCurrentGroup(const QString& value) { if (group == value) return; beginResetModel(); group = value; endResetModel(); emit currentGroupChanged(); }
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : rows().size() + (hasAdd() ? 1 : 0); }
    Q_INVOKABLE void moveComputer(int from,int to) {
        const int count = rows().size();
        if(from<0||to<0||from>=count||to>=count||from==to) return;
        beginMoveRows({},from,from,{},to>from?to+1:to); layout().move(from,to,devices,group); endMoveRows();
    }
    Q_INVOKABLE QString combine(int from,int to) {
        auto shown = rows();
        if(!group.isEmpty()||from<0||to<0||from>=shown.size()||to>=shown.size()||shown[from].group) return {};
        beginResetModel(); const QString id = layout().combine(shown[from].id, shown[to].id, devices, "Group"); endResetModel();
        return id;
    }
    Q_INVOKABLE QString addGroup(QString name) { beginResetModel(); const QString id = layout().addGroup(name, devices); endResetModel(); return id; }
    Q_INVOKABLE void renameGroup(QString id, QString name) { beginResetModel(); layout().rename(id, name); endResetModel(); }
    Q_INVOKABLE void deleteGroup(QString id) {
        beginResetModel(); layout().deleteGroup(id); if (group == id) group.clear(); endResetModel(); emit currentGroupChanged();
    }
    Q_INVOKABLE void moveOutOfGroup(int index) { auto shown = rows(); beginResetModel(); layout().moveOut(shown[index].id); endResetModel(); }
    Q_INVOKABLE QString groupName(QString id) { const QString name = layout().nameOf(id); return name.isEmpty() ? "Group" : name; }
    Q_INVOKABLE QString defaultGroupName() const { return "Group"; }
    Q_INVOKABLE bool canEdit() { return true; }
    QHash<int,QByteArray> roleNames() const override {
        return {{Qt::UserRole,"name"},{Qt::UserRole+1,"hostId"},{Qt::UserRole+2,"online"},
        {Qt::UserRole+3,"paired"},{Qt::UserRole+4,"statusUnknown"},{Qt::UserRole+5,"address"},
        {Qt::UserRole+6,"favorite"},{Qt::UserRole+7,"sourceIndex"},{Qt::UserRole+8,"details"},
        {Qt::UserRole+11,"operatingSystem"},{Qt::UserRole+9,"serverSupported"},{Qt::UserRole+10,"wakeable"},
        {Qt::UserRole+12,"isGroup"},{Qt::UserRole+13,"groupId"},{Qt::UserRole+14,"memberCount"},{Qt::UserRole+15,"memberSystems"},{Qt::UserRole+16,"isAdd"}};
    }
    QVariant data(const QModelIndex& index,int role) const override {
        const auto shown = rows();
        if (hasAdd() && index.row() == shown.size()) {
            switch(role-Qt::UserRole) {
            case 16: return true;
            case 2: case 3: case 4: case 9: case 10: case 6: case 12: return false;
            case 7: return -1;
            case 14: return 0;
            case 15: return QStringList();
            default: return QString();
            }
        }
        if (index.row() < 0 || index.row() >= shown.size()) return {};
        const auto entry = shown[index.row()];
        if (entry.group) {
            switch(role-Qt::UserRole) {
            case 0: return entry.name.isEmpty() ? QString("Group") : entry.name;
            case 1: case 5: case 8: case 11: return QString();
            case 2: case 3: case 4: case 9: case 10: case 6: return false;
            case 7: return -1;
            case 12: return true;
            case 13: return entry.id;
            case 14: return int(entry.devices.size());
            case 16: return false;
            case 15: { QStringList systems; for (const auto& id : entry.devices) systems << (id == "device-a" ? "macOS" : "NixOS"); return systems; }
            default: return {};
            }
        }
        const bool first = entry.id == "device-a";
        switch(role-Qt::UserRole) {
        case 0: return first ? "Studio" : "Travel laptop";
        case 1: return entry.id;
        case 2: return first || secondState == 0;
        case 3: case 9: return true;
        case 4: return !first && secondState == 1;
        case 10: return false;
        case 5: return "example.invalid";
        case 6: return first;
        case 7: return first ? 1 : 0;
        case 8: return "Synthetic device details";
        case 11: return first ? "macOS" : "NixOS";
        case 12: return false;
        case 13: return QString();
        case 14: return 0;
        case 15: return QStringList();
        case 16: return false;
        default: return {};
        }
    }
signals:
    void currentGroupChanged();
    void pairingCompleted(QVariant error);
    void connectionTestCompleted(int result,QString ports);
};
inline QString desktopTestState;
inline TestSession* desktopTestSession = nullptr;
inline int desktopCreateCalls = 0;
class TestDesktopApps : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE void initialize(QObject*, int, bool) {}
    Q_INVOKABLE QVariantMap desktopTarget() const {
        return {{"state", desktopTestState}, {"index", 0}, {"name", "Desktop"}, {"resume", false}};
    }
    Q_INVOKABLE TestSession* createSessionForApp(int) { ++desktopCreateCalls; return desktopTestSession; }
signals:
    void computerLost();
};
class TestPreferences : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QString shortcutFromKey(int key, int modifiers) const { return ShortcutBinding::fromEvent(key, modifiers); }
    Q_INVOKABLE QString shortcutDisplay(const QString& value) const { return ShortcutBinding::display(value); }
    Q_INVOKABLE QVariantList shortcutKeys() const {
        QVariantList choices;
        for (const int key : ShortcutBinding::supportedKeys())
            choices.append(QVariantMap{{"key", key}, {"label", QKeySequence(key).toString(QKeySequence::NativeText)}});
        return choices;
    }
    Q_INVOKABLE QVariantMap shortcutParts(const QString& value) const {
        const auto binding = ShortcutBinding::parse(value);
        return {{"key", binding.key}, {"modifiers", int(ShortcutBinding::eventModifiers(binding.modifiers))}};
    }
    Q_PROPERTY(QString globalShortcutSequence READ shortcutSequence WRITE setShortcutSequence NOTIFY shortcutSequenceChanged)
    QString shortcutSequence() const { return m_ShortcutSequence; }
    void setShortcutSequence(const QString& value) { m_ShortcutSequence = value; emit shortcutSequenceChanged(); }
    QString m_ShortcutSequence = ShortcutBinding::defaultSequence();
signals:
    void shortcutSequenceChanged();
public:
    Q_PROPERTY(QVariantList desktopAdjustmentChoices READ adjustmentChoices CONSTANT)
    Q_PROPERTY(QStringList desktopAdjustmentLabels READ adjustmentLabels CONSTANT)
    Q_PROPERTY(QVariantList sharedLanguages READ sharedLanguages CONSTANT)
    QVariantList sharedLanguages() const {
        QFile file(qEnvironmentVariable("TEST_GUI_DIR")+"/../../shared/deskport-core/i18n/languages.json");
        if (!file.open(QIODevice::ReadOnly)) return {};
        const QList<int> values = {LANG_EN, LANG_ZH_CN, LANG_ZH_TW, LANG_JA, LANG_FR, LANG_DE, LANG_AR, LANG_KO, LANG_PT, LANG_ES, LANG_BO, LANG_IT, LANG_RU, LANG_ID, LANG_TR, LANG_VI, LANG_TH, LANG_NL, LANG_PL, LANG_UK, LANG_HI, LANG_MS};
        QVariantList result;
        int index = 0;
        for (const auto &entry : QJsonDocument::fromJson(file.readAll()).array())
            result.append(QVariantMap{{"label", entry.toObject().value("name").toString()}, {"value", values.at(index++)}});
        return result;
    }
    QVariantList adjustmentChoices() const {
        QVariantList values;
        for (double value : dp_catalog_tuning_values) values.append(value);
        return values;
    }
    QStringList adjustmentLabels() const {
        QStringList labels;
        for (const char *label : dp_catalog_tuning_labels) labels.append(QString::fromLatin1(label));
        return labels;
    }
    enum Language { LANG_AUTO, LANG_EN, LANG_FR, LANG_ZH_CN, LANG_DE, LANG_NB_NO, LANG_RU, LANG_ES, LANG_JA, LANG_VI, LANG_TH, LANG_KO, LANG_HU, LANG_NL, LANG_SV, LANG_TR, LANG_UK, LANG_ZH_TW, LANG_PT, LANG_PT_BR, LANG_EL, LANG_IT, LANG_HI, LANG_PL, LANG_CS, LANG_HE, LANG_CKB, LANG_LT, LANG_ET, LANG_AR, LANG_BO, LANG_ID, LANG_MS };
    Q_ENUM(Language)
};
class PreviewHost : public HostManager {
    Q_OBJECT
    Q_PROPERTY(QString deviceName READ previewName CONSTANT)
    Q_PROPERTY(QVariantList permissions READ previewPermissions NOTIFY permissionsChanged)
    Q_PROPERTY(QString readiness READ previewReadiness NOTIFY permissionsChanged)
public:
    using HostManager::HostManager;
    QString previewName() const { return "This computer"; }
    QString previewReadiness() const { return "attention"; }
    QVariantList previewPermissions() const {
        return {QVariantMap{{"key","screen"},{"title","Screen recording"},{"purpose","Synthetic screen permission"},{"state","allowed"}},
                QVariantMap{{"key","input"},{"title","Keyboard and pointer"},{"purpose","Synthetic input permission"},{"state","needsSetup"}}};
    }
};
// Session fixtures already have saved devices. Avoid writing shared setup
// preferences, which would change subsequent first-run navigation tests.
class SessionPreviewHost : public PreviewHost {
    Q_OBJECT
    Q_PROPERTY(bool setupComplete READ sessionSetupComplete CONSTANT)
public:
    using PreviewHost::PreviewHost;
    bool sessionSetupComplete() const { return true; }
};
