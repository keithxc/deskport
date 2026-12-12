// HostManager members for system tray menu creation, updates and palette events.
#include "hostmanager.h"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QIcon>
#include <QMenu>
#include <QMetaObject>
#include <QPalette>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVariant>
#include <QVariantMap>
#ifdef Q_OS_MACOS
#include "macdock.h"
#endif

void HostManager::initTrayMenu(bool interactive) {
    m_Menu = new QMenu;
    // Return to native menu tracking before dispatching any application work.
    // The target is captured when the item is chosen, not when work runs.
    const auto later = [this](std::function<void()> work) { QMetaObject::invokeMethod(this, std::move(work), Qt::QueuedConnection); };
    for (int i = 0; i < MaxTraySessions; ++i) {
        auto slot = m_Menu->addAction(QString());
        slot->setCheckable(true); slot->setVisible(false);
        connect(slot, &QAction::triggered, this, [this, slot, later] {
            slot->setChecked(slot->property("presenting").toBool()); // A checkmark reflects the viewer only.
            const auto id = slot->data().toString();
            if (!id.isEmpty()) later([this, id] { emit sessionSelected(id); });
        });
        m_SessionSlots.append(slot);
    }
    m_AllSessions = m_Menu->addAction(QString());
    m_AllSessions->setVisible(false);
    connect(m_AllSessions, &QAction::triggered, this, &HostManager::showDevicesRequested, Qt::QueuedConnection);
    m_SessionSeparator = m_Menu->addSeparator();
    m_SessionSeparator->setVisible(false);
    connect(m_Menu->addAction(tr("Open device list")), &QAction::triggered, this, &HostManager::showDevicesRequested, Qt::QueuedConnection);
    m_DisconnectSession = m_Menu->addAction(QString());
    m_DisconnectSession->setVisible(false);
    connect(m_DisconnectSession, &QAction::triggered, this, [this, later] {
        const auto id = m_CurrentSession;
        if (!id.isEmpty()) later([this, id] { emit sessionDisconnectRequested(id); });
    });
    m_StreamingModeMenu = m_Menu->addMenu(QString());
    auto* modeGroup = new QActionGroup(m_StreamingModeMenu);
    modeGroup->setExclusive(true);
    for (int i = 0; i < 3; ++i) {
        auto* action = m_StreamingModeMenu->addAction(QString());
        action->setCheckable(true);
        action->setActionGroup(modeGroup);
        connect(action, &QAction::triggered, this, [this, i, later] {
            later([this, i] { emit streamingModeSelected(i); });
        });
        m_StreamingModeActions.append(action);
    }
    setStreamingMode(m_StreamingMode);
    m_Menu->addSeparator();
    auto more = m_Menu->addMenu(tr("More"));
    m_ReconnectSession = more->addAction(QString());
    m_ReconnectSession->setVisible(false);
    connect(m_ReconnectSession, &QAction::triggered, this, [this, later] {
        const auto id = m_CurrentSession;
        if (!id.isEmpty()) later([this, id] { emit sessionReconnectRequested(id); });
    });
    m_StreamTitleBar = more->addAction(tr("Hide title bar while viewing a remote desktop"));
    m_StreamTitleBar->setCheckable(true);
    connect(m_StreamTitleBar, &QAction::triggered, this, [this, later](bool hidden) {
        later([this, hidden] { emit streamTitleBarToggled(hidden); });
    });
    // Restarting from the tray is how a remote viewer picks up a version that a
    // package upgrade already wrote to disk: the running process keeps the old
    // binary until it exits, and a clean exit never comes back on its own.
    connect(more->addAction(tr("Restart DeskPort")), &QAction::triggered, this, &HostManager::requestRestart, Qt::QueuedConnection);
    m_Menu->addSeparator();
    connect(m_Menu->addAction(tr("Quit")), &QAction::triggered, this, &HostManager::requestExit, Qt::QueuedConnection);
    // The device-list order can change while the menu is closed.
    connect(m_Menu, &QMenu::aboutToShow, this, &HostManager::trayMenuAboutToShow);
    // The left button shows and hides the window; the menu belongs to the right
    // one. A menu attached to a macOS status item is opened by either button and
    // suppresses the button action entirely, so it is popped up natively there.
#ifndef Q_OS_MACOS
    m_Tray.setContextMenu(m_Menu);
#endif
    connect(&m_Tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        // A double click arrives after its own Trigger. Toggling twice would
        // undo itself, so only the single click acts.
        if (reason == QSystemTrayIcon::Trigger) emit toggleWindowRequested();
#ifdef Q_OS_MACOS
        else if (reason == QSystemTrayIcon::Context) showTrayMenu();
#endif
    });
    updateTrayIcon();
    qApp->installEventFilter(this);
    m_Tray.setToolTip("DeskPort");
    if (!m_Isolated && interactive) m_Tray.show();
}

#ifdef Q_OS_MACOS
void HostManager::showTrayMenu() {
    if (m_NativeMenuPending || m_NativeMenuTracking || m_ExitRequested) return;
    m_NativeMenuPending = true;
    deskPortAfterStatusItemTracking(this, [this] {
        m_NativeMenuPending = false;
        if (m_ExitRequested) return;
        emit trayMenuAboutToShow();
        m_NativeMenuTracking = true;
        const QPointer<QAction> chosen = deskPortShowStatusMenu(m_Menu);
        // Queued handlers capture the selected session before refreshing rows.
        if (chosen) chosen->trigger();
        m_NativeMenuTracking = false;
        updateSessionMenu(m_PendingSessionRows);
    });
}
#endif

void HostManager::setStreamTitleBarHidden(bool hidden) {
    if (m_StreamTitleBar) m_StreamTitleBar->setChecked(hidden);
}

void HostManager::setStreamingMode(int mode) {
    const int normalized = (mode == 1 || mode == 2) ? mode : 0;
    m_StreamingMode = normalized;
    const QString labels[3] = {
        QCoreApplication::translate("main", "Standard"),
        QCoreApplication::translate("main", "Game"),
        QCoreApplication::translate("main", "Data saver")
    };
    for (int i = 0; i < m_StreamingModeActions.size() && i < 3; ++i) {
        auto* action = m_StreamingModeActions.at(i);
        action->setText(labels[i]);
        action->setChecked(i == normalized);
    }
    if (m_StreamingModeMenu) {
        m_StreamingModeMenu->setTitle(QStringLiteral("%1 · %2").arg(
            QCoreApplication::translate("main", "Streaming mode"), labels[normalized]));
    }
}

void HostManager::updateSessionMenu(const QVariantList& sessions) {
    m_PendingSessionRows = sessions;
    if (m_NativeMenuTracking || m_Menu->isVisible()) {
        if (!m_SessionMenuRefreshQueued) {
            m_SessionMenuRefreshQueued = true;
            QTimer::singleShot(100, this, [this] { m_SessionMenuRefreshQueued=false; updateSessionMenu(m_PendingSessionRows); });
        }
        return;
    }
    // Rows arrive in device-list order. Only live connections are listed.
    QList<QVariantMap> live;
    for (const auto& value : sessions) {
        const auto row = value.toMap();
        const auto state = row.value("state").toString();
        if (state == "connected" || state == "starting" || state == "stopping") live.append(row);
    }
    // Actions address the presented desktop, else the selected or any remaining live session.
    QVariantMap current;
    for (const auto& row : live) if (row.value("visible").toBool()) current = row;
    if (current.isEmpty())
        for (const auto& row : live) if (row.value("selected").toBool() && row.value("state") != "stopping") current = row;
    if (current.isEmpty())
        for (const auto& row : live) if (row.value("state") == "connected") { current = row; break; }
    if (current.isEmpty())
        for (const auto& row : live) if (row.value("state") == "starting") { current = row; break; }
    QString key = current.value("id").toString();
    for (const auto& row : live)
        key += '\n' + row.value("id").toString() + '\t' + row.value("name").toString() + '\t' +
               row.value("state").toString() + '\t' + (row.value("visible").toBool() ? "1" : "0");
    if (key == m_SessionMenuKey && !m_SessionMenuKey.isNull()) return;
    m_SessionMenuKey = key;
    const auto label = [](QString name) { return name.replace('&', QStringLiteral("&&")); };
    for (int i = 0; i < m_SessionSlots.size(); ++i) {
        auto slot = m_SessionSlots.at(i);
        if (i >= live.size()) { slot->setVisible(false); slot->setData(QString()); continue; }
        const auto& row = live.at(i);
        const auto state = row.value("state").toString();
        const bool presenting = row.value("visible").toBool();
        slot->setText(label(row.value("name").toString()) + (state == "starting" ? QStringLiteral(" · ") + tr("Connecting…")
            : state == "stopping" ? QStringLiteral(" · ") + tr("Disconnecting…") : QString()));
        slot->setData(row.value("id").toString());
        slot->setProperty("presenting", presenting);
        slot->setChecked(presenting);
        slot->setEnabled(state != "stopping");
        slot->setVisible(true);
    }
    m_AllSessions->setText(tr("All connections (%1)…").arg(live.size()));
    m_AllSessions->setVisible(live.size() > MaxTraySessions);
    m_SessionSeparator->setVisible(!live.isEmpty());
    m_CurrentSession = current.value("id").toString();
    const auto name = label(current.value("name").toString());
    m_DisconnectSession->setText(tr("Disconnect “%1”").arg(name));
    m_DisconnectSession->setVisible(!m_CurrentSession.isEmpty());
    m_ReconnectSession->setText(tr("Reconnect “%1”").arg(name));
    m_ReconnectSession->setVisible(current.value("state") == "connected");
    int connected = 0;
    QString presented;
    for (const auto& row : live) {
        if (row.value("state") == "connected") ++connected;
        if (row.value("visible").toBool()) presented = row.value("name").toString();
    }
    m_Tray.setToolTip(!connected ? QStringLiteral("DeskPort")
        : presented.isEmpty() ? tr("DeskPort · %1 connected").arg(connected)
        : tr("DeskPort · %1 connected · showing %2").arg(connected).arg(presented));
}

void HostManager::updateTrayIcon() {
#ifdef Q_OS_MACOS
    // AppKit renders a template image with the menu bar's current contrast,
    // including wallpaper-dependent appearance and selected menu items.
    QIcon icon(":/res/deskport-tray-black.svg");
    icon.setIsMask(true);
#else
    const bool lightForeground = qApp->palette().color(QPalette::WindowText).lightness() > 127;
    QIcon icon(lightForeground ? ":/res/deskport-tray-white.svg" : ":/res/deskport-tray-black.svg");
#endif
    m_Tray.setIcon(icon);
}

bool HostManager::eventFilter(QObject* watched, QEvent* event) {
    if (watched == qApp && event->type() == QEvent::Quit && m_Resident && !m_ExitRequested && !qApp->isSavingSession()) {
        emit hideRequested(); return true;
    }
    if (watched == qApp && event->type() == QEvent::ApplicationPaletteChange) updateTrayIcon();
    return QObject::eventFilter(watched, event);
}
