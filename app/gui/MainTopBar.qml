import QtQuick 2.9
import QtQuick.Controls 2.5
import QtQuick.Controls.impl 2.12
import QtQuick.Layouts 1.3
import QtQuick.Window 2.2

import ComputerManager 1.0
import AutoUpdateChecker 1.0
import StreamingPreferences 1.0
import SystemProperties 1.0

Rectangle {
    id: topBar
    objectName: "topBar"
    readonly property alias trafficSummary: trafficSummary
    readonly property alias memorySummary: memorySummary
    visible: navigationVisible
    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
    // 52 points matches the macOS unified title bar that centres the window buttons.
    height: window.unifiedTitleBar ? 52 : 56
    color: ui.surface
    // On macOS, empty parts of this bar move the window and a double-click
    // zooms it, handled natively by MacTitleBar (mactitlebar.mm).
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: ui.line }
    readonly property var devicesPage: qmltypeof(stackView.currentItem, "PcView") ? stackView.currentItem : null
    readonly property bool compact: window.width < 900
    // Very narrow windows drop the traffic chip so the right-hand buttons always fit.
    readonly property bool narrow: window.width < 720
    RowLayout {
        objectName: "titlebarContent"
        readonly property bool rtl: Qt.application.layoutDirection === Qt.RightToLeft
        readonly property real windowButtonsInset: window.unifiedTitleBar && window.visibility !== Window.FullScreen ? window.windowButtonsEnd + 16 : 12
        anchors.fill: parent; spacing: 8
        // Room for the close, minimize and zoom buttons, which full screen hides,
        // with the same gap as between the window edge and the close button.
        // Anchor margins mirror too; keep native Mac buttons' clearance on
        // the physical left while the toolbar content follows RTL.
        anchors.leftMargin: rtl ? 12 : windowButtonsInset
        anchors.rightMargin: rtl ? windowButtonsInset : 12
        Image {
            source: "qrc:/res/deskport.svg"; fillMode: Image.PreserveAspectFit
            Layout.preferredWidth: 28; Layout.preferredHeight: 28
            sourceSize.width: 84; sourceSize.height: 84
            MouseArea { anchors.fill: parent; onClicked: showDevices() }
        }
        Label {
            // Very narrow windows keep the logo and give the wordmark's room to the switches.
            visible: !topBar.narrow
            text: "DeskPort"; font.pixelSize: 17; font.weight: Font.DemiBold; color: ui.text
            MouseArea { anchors.fill: parent; onClicked: showDevices() }
        }
        UiButton {
            objectName: "versionUpdateButton"
            visible: !topBar.compact || AutoUpdateChecker.status === "available"
            text: topBar.compact ? qsTranslate("main", "Update available")
                : "v" + SystemProperties.versionString + (AutoUpdateChecker.status === "available" ? " · " + qsTranslate("main", "Update available") : "")
            flat: true; highlighted: AutoUpdateChecker.status === "available"
            font.pixelSize: ui.small
            onClicked: {
                statusDialogs.openUpdate()
                if (AutoUpdateChecker.status === "idle" || AutoUpdateChecker.status === "error") AutoUpdateChecker.start()
            }
        }
        UiButton {
            id: trafficSummary; objectName: "trafficSummary"
            // The budget leaves room for the data saver switch beside it.
            Layout.maximumWidth: Math.min(implicitWidth, Math.max(120, window.width - (topBar.compact ? 600 : 890)
                - (budgetChip.visible ? budgetChip.implicitWidth + 8 : 0)))
            Layout.fillWidth: true; Layout.minimumWidth: Math.min(implicitWidth, 120)
            visible: !topBar.narrow
            Layout.leftMargin: 4
            flat: true; font.pixelSize: ui.small
            readonly property bool connected: activeHostId.length > 0
            readonly property bool counting: connected && StreamingPreferences.showTraffic && Qt.platform.os !== "windows"
            // Daily budget: amber from 70%, red from 85% of the limit.
            readonly property bool budgeting: typeof trafficBudget !== "undefined" && trafficBudget.enabled && Qt.platform.os !== "windows"
            readonly property int budgetLevel: budgeting ? trafficBudget.level : 0

            property real received: 0
            property real sent: 0
            property real downRate: 0
            property real upRate: 0
            property real sampledAt: 0
            property string sampledHost: ""
            function amount(n) { return n >= 1000000000 ? (n / 1000000000).toFixed(2) + " GB" : n >= 1000000 ? (n / 1000000).toFixed(1) + " MB" : (n / 1000).toFixed(1) + " KB" }
            function sample() {
                var sample
                if (typeof sessionManager !== "undefined" && sessionManager.busy) sample = sessionManager.selectedTraffic
                else if (activeStreamPage && activeStreamPage.session) sample = activeStreamPage.session.traffic()
                else return
                if (sample.received === undefined || sample.sent === undefined) return
                var now = Date.now()
                var elapsed = (now - sampledAt) / 1000
                downRate = sampledHost === activeHostId && sampledAt > 0 && elapsed > 0 ? Math.max(0, sample.received - received) / elapsed : 0
                upRate = sampledHost === activeHostId && sampledAt > 0 && elapsed > 0 ? Math.max(0, sample.sent - sent) / elapsed : 0
                received = sample.received; sent = sample.sent; sampledAt = now; sampledHost = activeHostId
            }
            onCountingChanged: { sampledAt = 0; if (counting) sample() }
            // Narrow windows keep the connection and download speed only.
            // Rates only; the session total is in the panel, and today's
            // budget has its own chip so it is never the part that is elided.
            text: !connected ? "○  " + qsTranslate("main", "Not connected")
                : "●  " + activeHostName + (!counting ? "" : topBar.compact
                    ? "  ↓ " + amount(downRate) + "/s"
                    : "  ↓ " + amount(downRate) + "/s  ↑ " + amount(upRate) + "/s")
            Accessible.name: connected ? qsTranslate("main", "Session data") + " · " + activeHostName : qsTranslate("main", "Not connected")
            onClicked: statusDialogs.openTraffic()
            Timer { interval: 1000; repeat: true; running: trafficSummary.counting && window.visible; onTriggered: trafficSummary.sample() }
        }
        // Today's share of the daily budget: amber from 70%, red from 85%.
        UiButton {
            id: budgetChip; objectName: "trafficBudgetChip"
            visible: trafficSummary.budgeting && !topBar.narrow
            flat: true; font.pixelSize: ui.small
            implicitWidth: contentItem.implicitWidth + 20
            leftPadding: 10; rightPadding: 10
            readonly property color levelColor: trafficSummary.budgetLevel >= 2 ? ui.danger
                : trafficSummary.budgetLevel === 1 ? ui.warning : ui.accent
            labelColor: trafficSummary.budgetLevel >= 1 ? levelColor : ui.text
            text: visible ? qsTranslate("main", "Today %1%").arg(Math.floor(trafficBudget.fraction * 100)) : ""
            Accessible.name: qsTranslate("main", "Daily data budget") + " · " + text
            onClicked: statusDialogs.openTraffic()
            Rectangle {
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.leftMargin: 10; anchors.rightMargin: 10; anchors.bottomMargin: 6
                height: 3; radius: 1.5; color: ui.raised
                Rectangle {
                    width: parent.width * Math.min(1, trafficSummary.budgeting ? trafficBudget.fraction : 0)
                    height: parent.height; radius: 1.5; color: budgetChip.levelColor
                }
            }
        }
        // Global three-mode streaming selector (Standard / Game / Data saver)
        // for every device. Compatible video-only changes apply live; audio,
        // cadence or frame-pacing changes reconnect once cleanly.
        ToolButton {
            id: streamingModeButton
            objectName: "streamingModeButton"
            readonly property int currentMode: StreamingPreferences.streamingMode === 1 ? 1
                : (StreamingPreferences.streamingMode === 2 || StreamingPreferences.dataSaver === true) ? 2 : 0
            readonly property string modeLabel: currentMode === 1 ? qsTranslate("main", "Game")
                : currentMode === 2 ? qsTranslate("main", "Data saver") : qsTranslate("main", "Standard")
            readonly property string modeIcon: currentMode === 1 ? "qrc:/res/game-mode.svg"
                : currentMode === 2 ? "qrc:/res/data-saver.svg" : "qrc:/res/ui/screen.svg"
            readonly property bool modeHighlighted: currentMode !== 0
            Layout.preferredHeight: 32
            implicitWidth: topBar.compact ? 34 : (modeRow.implicitWidth + 18)
            leftPadding: topBar.compact ? 0 : 9; rightPadding: topBar.compact ? 0 : 9
            background: Rectangle {
                radius: 8; implicitWidth: 34; implicitHeight: 30
                color: streamingModeButton.modeHighlighted
                    ? Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, streamingModeButton.hovered ? 0.22 : 0.16)
                    : streamingModeButton.hovered ? Qt.rgba(ui.text.r, ui.text.g, ui.text.b, 0.06) : "transparent"
            }
            contentItem: Item {
                implicitWidth: modeRow.implicitWidth
                implicitHeight: modeRow.implicitHeight
                Row {
                    id: modeRow
                    anchors.centerIn: parent
                    spacing: 6
                    IconImage {
                        source: streamingModeButton.modeIcon
                        color: streamingModeButton.modeHighlighted ? ui.accent : ui.muted
                        sourceSize.width: 18; sourceSize.height: 18
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        visible: !topBar.compact
                        text: streamingModeButton.modeLabel
                        color: streamingModeButton.modeHighlighted ? ui.accent : ui.text
                        font.pixelSize: ui.small
                        font.weight: streamingModeButton.modeHighlighted ? Font.DemiBold : Font.Normal
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
            Accessible.name: qsTranslate("main", "Streaming mode") + " · " + modeLabel
            ToolTip.visible: hovered
            ToolTip.text: qsTranslate("main", "Streaming mode") + ": " + modeLabel
            onClicked: streamingModePanel.open()
            UiOptionPanel {
                id: streamingModePanel
                objectName: "streamingModePanel"
                anchorItem: streamingModeButton
                anchorAlign: "leading"
                title: qsTranslate("main", "Streaming mode")
                currentIndex: streamingModeButton.currentMode
                model: [
                    { label: qsTranslate("main", "Standard"), detail: qsTranslate("main", "Adaptive quality and smooth frame pacing"), icon: "qrc:/res/ui/screen.svg" },
                    { label: qsTranslate("main", "Game"), detail: qsTranslate("main", "Continuous frame rate and lowest input latency"), icon: "qrc:/res/game-mode.svg" },
                    { label: qsTranslate("main", "Data saver"), detail: qsTranslate("main", "Native HiDPI, ≤8 fps, audio on demand"), icon: "qrc:/res/data-saver.svg" }
                ]
                onChosen: function(index) { window.setStreamingMode(index) }
            }
        }
        UiButton {
            id: memorySummary; objectName: "memorySummary"
            Layout.maximumWidth: 170
            visible: !topBar.compact
            flat: true; font.pixelSize: ui.small
            property var usage: ({available: false, complete: false, total: 0, client: -1, host: 0, helpers: 0})
            function amount(bytes) { return bytes < 0 ? qsTranslate("main", "Unavailable") : (bytes / 1048576).toFixed(0) + " MiB" }
            function sample() { usage = SystemProperties.memoryUsage(hostManager.hostProcessId()) }
            text: qsTranslate("main", "Memory %1").arg(usage.available ? (usage.complete ? "" : "≈ ") + amount(usage.total) : "—")
            Accessible.name: qsTranslate("main", "Local memory usage") + " · " + text
            onClicked: { sample(); statusDialogs.openMemory() }
            Timer {
                interval: 3000; repeat: true
                running: window.visible && (memorySummary.visible || statusDialogs.memoryDetailsVisible)
                onRunningChanged: if (running) memorySummary.sample()
                onTriggered: memorySummary.sample()
            }
        }
        Item { Layout.fillWidth: true }
        // Shown while the connected client is in full screen; asks it to leave,
        // never to enter.
        ToolButton {
            objectName: "releaseClientFullscreen"
            visible: typeof peerManager !== "undefined" && peerManager.canReleaseClientFullscreen
            icon.source: "qrc:/res/fullscreen-exit.svg"; icon.color: ui.text
            icon.width: 20; icon.height: 20
            Accessible.name: qsTranslate("main", "Ask client to leave full screen")
            ToolTip.visible: hovered; ToolTip.text: qsTranslate("main", "Ask the connected client to leave full screen")
            onClicked: peerManager.releaseClientFullscreen()
        }
        // The name of the current page sits beside the buttons, so a click on
        // any of them shows its effect right where the pointer is.
        Label {
            objectName: "pageName"
            visible: !topBar.compact && text.length > 0
            text: topBar.devicesPage !== null ? (topBar.devicesPage.arranging ? qsTranslate("main", "Editing") : topBar.devicesPage.objectName)
                : stackView.currentItem ? stackView.currentItem.objectName : ""
            color: ui.muted; elide: Text.ElideRight
            // Shown whole; the traffic chip gives way first when the bar runs out of room.
            Layout.maximumWidth: 220; Layout.rightMargin: 4
        }
        // Devices, manual, edit, refresh, sharing and settings. The selection
        // slides to the section the current page belongs to; nothing moves.
        Item {
            id: sections
            readonly property int buttonWidth: 40
            readonly property int gap: 2
            // Which top-level section the current page belongs to. Pages opened
            // from a device card or from sharing keep their own section selected.
            readonly property string current: {
                var page = stackView.currentItem // re-evaluate on every navigation
                var root = stackView.find(function(item) {
                    return qmltypeof(item, "HostView") || qmltypeof(item, "SettingsHome") || qmltypeof(item, "HelpView")
                })
                if (!root) return "devices"
                return qmltypeof(root, "HostView") ? "sharing" : qmltypeof(root, "HelpView") ? "manual" : "settings"
            }
            readonly property var order: ["manual", "devices", "", "", "sharing", "settings"]
            readonly property int selected: order.indexOf(current)
            Layout.preferredWidth: row.width
            Layout.preferredHeight: row.height
            Rectangle {
                objectName: "sectionSelection"
                visible: sections.selected >= 0
                width: sections.buttonWidth; height: 36
                anchors.verticalCenter: parent.verticalCenter
                radius: 9
                color: Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, 0.16)
                x: Math.max(0, sections.selected) * (sections.buttonWidth + sections.gap)
                Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
            }
            Row {
                id: row
                spacing: sections.gap
                ToolButton {
                    objectName: "manualButton"
                    width: sections.buttonWidth
                    icon.source: "qrc:/res/manual.svg"
                    icon.color: sections.current === "manual" ? ui.accent : ui.text
                    icon.width: 20; icon.height: 20
                    Accessible.name: qsTranslate("main", "Manual")
                    ToolTip.visible: hovered; ToolTip.text: qsTranslate("main", "How to use DeskPort")
                    onClicked: { showDevices(); navigateTo("qrc:/gui/HelpView.qml", "HelpView") }
                }
                ToolButton {
                    objectName: "devicesButton"
                    width: sections.buttonWidth
                    icon.source: "qrc:/res/devices-grid.svg"
                    icon.color: sections.current === "devices" ? ui.accent : ui.text
                    icon.width: 20; icon.height: 20
                    Accessible.name: qsTranslate("main", "Devices")
                    ToolTip.visible: hovered; ToolTip.text: Accessible.name
                    onClicked: showDevices()
                }
                ToolButton {
                    objectName: "arrangeDevices"
                    width: sections.buttonWidth
                    // Square-and-pencil edit icon; a check mark while editing.
                    readonly property bool editing: topBar.devicesPage !== null && topBar.devicesPage.arranging
                    enabled: topBar.devicesPage === null || topBar.devicesPage.canEdit || topBar.devicesPage.arranging
                    icon.source: editing ? "qrc:/res/done.svg" : "qrc:/res/edit-square.svg"
                    icon.color: editing ? ui.accent : ui.text
                    icon.width: 20; icon.height: 20
                    Accessible.name: editing ? qsTranslate("main", "Done") : qsTranslate("main", "Edit")
                    ToolTip.visible: hovered; ToolTip.text: Accessible.name
                    // Editing belongs to the device list; another section returns to it first.
                    onClicked: {
                        if (topBar.devicesPage === null) { showDevices(); Qt.callLater(function() {
                            if (topBar.devicesPage !== null && topBar.devicesPage.canEdit) topBar.devicesPage.arranging = true
                        }); return }
                        topBar.devicesPage.arranging = !topBar.devicesPage.arranging
                    }
                }
                ToolButton {
                    id: refreshDevices
                    objectName: "refreshDevices"
                    width: sections.buttonWidth
                    icon.source: "qrc:/res/refresh.svg"; icon.color: ui.text
                    icon.width: 20; icon.height: 20
                    Accessible.name: qsTranslate("main", "Refresh devices")
                    ToolTip.visible: hovered; ToolTip.text: qsTranslate("main", "Check saved devices and look for new ones")
                    // Restarting polling checks every saved device again and restarts discovery.
                    onClicked: {
                        refreshSpin.restart()
                        ComputerManager.stopPollingAsync()
                        ComputerManager.startPolling()
                    }
                    NumberAnimation {
                        id: refreshSpin
                        target: refreshDevices
                        property: "rotation"
                        from: 0; to: 360; duration: 520
                        easing.type: Easing.OutCubic
                    }
                }
                ToolButton {
                    objectName: "sharingButton"
                    width: sections.buttonWidth
                    icon.source: "qrc:/res/share-screen.svg"
                    icon.color: sections.current === "sharing" ? ui.accent : ui.text
                    icon.width: 20; icon.height: 20
                    Accessible.name: qsTranslate("main", "Sharing")
                    ToolTip.visible: hovered
                    ToolTip.text: !hostManager.running ? qsTranslate("main", "Sharing off") : hostManager.readiness === "attention" ? qsTranslate("main", "Check permissions") : qsTranslate("main", "Sharing service on")
                    onClicked: { showDevices(); navigateTo("qrc:/gui/HostView.qml", "HostView") }
                    // A dot under the icon while this computer is shared.
                    Rectangle {
                        objectName: "sharingIndicator"
                        visible: hostManager.running
                        width: 6; height: 6; radius: 3
                        color: hostManager.readiness === "attention" ? ui.warning : "#34c759"
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                    }
                }
                ToolButton {
                    objectName: "settingsButton"
                    width: sections.buttonWidth
                    icon.source: "qrc:/res/settings.svg"
                    icon.color: sections.current === "settings" ? ui.accent : ui.text
                    icon.width: 20; icon.height: 20
                    Accessible.name: qsTranslate("main", "Settings")
                    ToolTip.visible: hovered; ToolTip.text: qsTranslate("main", "Settings")
                    onClicked: { showDevices(); navigateTo("qrc:/gui/SettingsHome.qml", "SettingsHome") }
                }
            }
        }
    }
}
