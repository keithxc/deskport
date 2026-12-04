import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3
import QtQuick.Window 2.2
import QtQuick.Controls.Material 2.2

import ComputerManager 1.0
import AutoUpdateChecker 1.0
import StreamingPreferences 1.0
import SystemProperties 1.0
import SdlGamepadKeyNavigation 1.0

ApplicationWindow {
    property bool pollingActive: false
    readonly property bool canvasVisible: typeof sessionManager !== "undefined" && sessionManager.canvasVisible
    readonly property bool navigationVisible: !canvasVisible && (!stackView.currentItem || stackView.currentItem.hidesNavigation !== true)

    // Set by SettingsView to force the back operation to pop all
    // pages except the initial view. This is required when doing
    // a retranslate() because AppView breaks for some reason.
    property bool clearOnBack: false

    id: window
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    title: "DeskPort"
    // macOS: one top bar. The content extends under the title bar and the window
    // buttons sit at the left of DeskPort's own top bar (see mactitlebar.mm).
    readonly property bool unifiedTitleBar: Qt.platform.os === "osx"
    // Right edge of the zoom button in points; MacTitleBar sets the real value.
    property real windowButtonsEnd: 79
    // Keep Wayland decorations stable across Devices/canvas transitions: some
    // compositors retain a restored decoration when Qt removes it again.
    readonly property bool keepWaylandFrameless: Qt.platform.os === "linux" &&
        SystemProperties.isRunningWayland && !SystemProperties.isRunningXWayland
    readonly property bool streamTitleBarHidden: StreamingPreferences.hideStreamTitleBar &&
        (canvasVisible || keepWaylandFrameless)
    // Native Wayland has a single imperative owner after initial creation.
    // Binding flags to the preference would change decorations before the
    // controlled refresh can save geometry and suspend local input.
    flags: Qt.Window
    Binding {
        target: window; property: "flags"
        when: !window.keepWaylandFrameless
        value: window.unifiedTitleBar ? (Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint)
                                     : (window.streamTitleBarHidden ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window)
    }
    Connections {
        target: StreamingPreferences
        function onHideStreamTitleBarChanged() {
            if (!window.keepWaylandFrameless) return
            if (typeof sessionManager !== "undefined" && sessionManager.canvasEnabled)
                sessionManager.setCanvasWindowFrameless(StreamingPreferences.hideStreamTitleBar)
        }
    }
    // The content, top bar included, starts at the very top instead of below the
    // title-bar safe area; the bar leaves room for the window buttons itself.
    onClosing: function(event) {
        event.accepted = false; window.hide();
    }
    width: 1120
    height: 760
    minimumWidth: 640
    minimumHeight: 560
    font.pixelSize: 14
    UiTheme { id: ui; mode: StreamingPreferences.uiTheme; accentMode: StreamingPreferences.uiAccent; systemDark: SystemProperties.systemDark; systemAccent: SystemProperties.systemAccent }
    Material.theme: ui.dark ? Material.Dark : Material.Light
    Material.accent: ui.accent
    Material.primary: ui.surface
    Material.background: ui.canvas
    Material.foreground: ui.text
    color: ui.canvas

    Component.onCompleted: {
        if (keepWaylandFrameless) {
            sessionManager.trackCanvasWindowFrame(window)
            flags = StreamingPreferences.hideStreamTitleBar ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window
        }
        // Safe-area padding was added after Qt 6.4, used by the Linux package.
        // Set it dynamically so older Qt versions can still load this window.
        if ("topPadding" in window) {
            window.topPadding = 0
            window.leftPadding = 0
            window.rightPadding = 0
            window.bottomPadding = 0
        }
        AutoUpdateChecker.start()
        peerManager.restoreHosts()
        if (initialView === "qrc:/gui/PcView.qml") Qt.callLater(function() {
            if (!hostManager.setupComplete && peerManager.peers.length === 0)
                navigateTo("qrc:/gui/SetupView.qml", "SetupView")
            else if (startSharingPage) navigateTo("qrc:/gui/HostView.qml", "HostView")
        })
        if (startInBackground) return
        // Show the window according to the user's preferences
        if (SystemProperties.hasDesktopEnvironment) {
            if (StreamingPreferences.uiDisplayMode == StreamingPreferences.UI_MAXIMIZED) {
                window.showMaximized()
            }
            else if (StreamingPreferences.uiDisplayMode == StreamingPreferences.UI_FULLSCREEN) {
                window.showFullScreen()
            }
            else {
                window.show()
            }
        } else {
            window.showFullScreen()
        }

        // Display any modal dialogs for configuration warnings
        if (SystemProperties.isWow64) {
            wow64Dialog.open()
        }
        else if (!SystemProperties.hasHardwareAcceleration) {
            if (SystemProperties.isRunningXWayland) {
                xWaylandDialog.open()
            }
            else {
                noHwDecoderDialog.open()
            }
        }

        if (SystemProperties.unmappedGamepads) {
            unmappedGamepadDialog.unmappedGamepads = SystemProperties.unmappedGamepads
            unmappedGamepadDialog.open()
        }
    }
  
    readonly property var activeStreamPage: {
        var count = stackView.depth
        var top = stackView.currentItem // Replacements can preserve depth.
        return stackView.find(function(item) { return item.connectionPending === true || (item.session !== undefined && item.session !== null) })
    }
    readonly property string activeHostId: {
        if (typeof sessionManager !== "undefined")
            return sessionManager.states[sessionManager.selectedId] === "connected" ? sessionManager.selectedId : ""
        return activeStreamPage && activeStreamPage.session ? activeStreamPage.session.hostId : ""
    }
    readonly property string activeHostName: {
        if (typeof sessionManager !== "undefined" && sessionManager.busy) {
            var rows=sessionManager.sessions
            for (var i=0;i<rows.length;++i) if(rows[i].id === activeHostId) return rows[i].name
        }
        return activeStreamPage && activeStreamPage.session ? activeStreamPage.session.hostName : ""
    }
    // Data saver applies to every device. Live sessions change their bitrate
    // ceiling in place where the host supports it, otherwise reconnect once.
    function setDataSaver(on) {
        if (StreamingPreferences.dataSaver === on) return
        StreamingPreferences.dataSaver = on
        StreamingPreferences.save()
        if (typeof sessionManager !== "undefined" && sessionManager.busy) sessionManager.setDataSaverAll(on)
        else if (activeStreamPage && activeStreamPage.session) activeStreamPage.session.setDataSaver(on)
    }
    Connections {
        target: typeof trafficBudget !== "undefined" ? trafficBudget : null
        function onExceeded() { window.setDataSaver(true) }
    }
    function showDevices() {
        if (typeof sessionManager !== "undefined") sessionManager.showDevices()
        if (activeStreamPage) {
            if (activeStreamPage.session !== undefined && activeStreamPage.session) activeStreamPage.session.setViewerRequested(false)
            if (stackView.currentItem.controlCenterForActiveSession === true) return
            if (stackView.currentItem !== activeStreamPage) stackView.pop(activeStreamPage, StackView.Immediate)
            sessionDeviceList.active = true
            stackView.push(sessionDeviceList.item, StackView.Immediate)
        } else stackView.pop(null)
    }
    function showOperation(text) {
        operationDialog.text = text
        operationDialog.open()
    }
    function finishOperation() { operationDialog.close() }
    NavigableMessageDialog {
        id: operationDialog
        objectName: "operationProgress"
        showSpinner: true
        standardButtons: Dialog.NoButton
        closePolicy: Popup.NoAutoClose
    }
    // The manager already owns hide/show intent when a worker reports an event.
    function presentDevices() {
        if (!activeStreamPage) stackView.pop(null, StackView.Immediate)
        if (window.windowState === Qt.WindowMinimized) window.showNormal()
        else window.visible = true
        window.raise()
        window.requestActivate()
    }
    function showDevicesDuringSession() {
        showDevices()
        if (window.windowState === Qt.WindowMinimized) window.showNormal()
        else window.visible = true
        window.raise()
        window.requestActivate()
    }
    function requestShortcutToggle() {
        if (typeof globalShortcut !== "undefined") globalShortcut.fallbackActivated()
    }
    function prepareViewerRecall() {
        if (!activeStreamPage) return false
        if (activeStreamPage && stackView.currentItem !== activeStreamPage) stackView.pop(activeStreamPage, StackView.Immediate)
        if (activeStreamPage.session !== undefined && activeStreamPage.session) {
            activeStreamPage.session.setViewerRequested(true)
            if (activeStreamPage.session.viewerReady) { window.hide(); return true }
        }
        // Session ownership precedes native-window readiness. Keep the progress
        // page visible until its owner confirms a usable loading/video window.
        if (window.windowState === Qt.WindowMinimized) window.showNormal()
        else window.visible = true
        window.raise()
        window.requestActivate()
        return true
    }
    function recallRemoteSession() {
        if (typeof sessionManager !== "undefined" && sessionManager.busy && sessionManager.recall()) return
        hostManager.recallViewer()
    }
    function goBack() {
        if (activeStreamPage && stackView.currentItem.controlCenterForActiveSession === true) {
            recallRemoteSession()
            return
        }
        if (clearOnBack) {
            // Pop all items except the first one
            showDevices()
            clearOnBack = false
        }
        else {
            stackView.pop()
        }
    }

    // StackView does not own externally supplied items. Keep the control center
    // and its models alive so a tray switch only changes presentation. Only the
    // in-process command-line stream uses it; create it on first use so the
    // device shell does not maintain a second hidden grid and its models.
    Loader {
        id: sessionDeviceList
        active: false
        sourceComponent: PcView {
            controlCenterForActiveSession: true
            visible: StackView.status === StackView.Active
        }
    }

    StackView {
        id: stackView
        visible: !window.canvasVisible
        initialItem: initialView
        anchors.fill: parent
        anchors.leftMargin: navigationVisible ? 16 : 0
        anchors.rightMargin: navigationVisible ? 16 : 0
        anchors.topMargin: navigationVisible ? topBar.height : 0
        focus: true

        onCurrentItemChanged: {
            // Ensure focus travels to the next view when going back
            if (currentItem) {
                currentItem.forceActiveFocus()
            }
        }

        Keys.onEscapePressed: {
            if (depth > 1) {
                goBack()
            }
            else {
                window.hide()
            }
        }

        Keys.onBackPressed: {
            if (depth > 1) {
                goBack()
            }
            else {
                window.hide()
            }
        }

        Keys.onMenuPressed: {
            navigateTo("qrc:/gui/SettingsHome.qml", "SettingsHome")
        }

        // This is a keypress we've reserved for letting the
        // SdlGamepadKeyNavigation object tell us to show settings
        // when Menu is consumed by a focused control.
        Keys.onHangupPressed: {
            navigateTo("qrc:/gui/SettingsHome.qml", "SettingsHome")
        }
    }

    // This timer keeps us polling for 5 minutes of inactivity
    // to allow the user to work with Moonlight on a second display
    // while dealing with configuration issues. This will ensure
    // machines come online even if the input focus isn't on Moonlight.
    Timer {
        id: inactivityTimer
        interval: 5 * 60000
        onTriggered: {
            if (!active && pollingActive) {
                ComputerManager.stopPollingAsync()
                pollingActive = false
            }
        }
    }

    onVisibleChanged: {
        // When we become invisible while streaming is going on,
        // stop polling immediately.
        if (!visible) {
            inactivityTimer.stop()

            if (pollingActive) {
                ComputerManager.stopPollingAsync()
                pollingActive = false
            }
        }
        else if (active) {
            // When we become visible and active again, start polling
            inactivityTimer.stop()

            // Restart polling if it was stopped
            if (!pollingActive) {
                ComputerManager.startPolling()
                pollingActive = true
            }
        }
    }

    onActiveChanged: {
        if (active) {
            // Stop the inactivity timer
            inactivityTimer.stop()

            // Restart polling if it was stopped
            if (!pollingActive) {
                ComputerManager.startPolling()
                pollingActive = true
            }
        }
        else {
            // Start the inactivity timer to stop polling
            // if focus does not return within a few minutes.
            inactivityTimer.restart()
        }
    }

    // Workaround for lack of instanceof in Qt 5.9.
    //
    // Based on https://stackoverflow.com/questions/13923794/how-to-do-a-is-a-typeof-or-instanceof-in-qml
    function qmltypeof(obj, className) { // QtObject, string -> bool
        // className plus "(" is the class instance without modification
        // className plus "_QML" is the class instance with user-defined properties
        if (!obj) return false
        var str = obj.toString();
        return str.startsWith(className + "(") || str.startsWith(className + "_QML");
    }

    function showAddDevice(address) {
        bindingPage.setAddress(address || "")
        addDeviceDialog.open()
    }

    NavigableDialog {
        id: addDeviceDialog
        objectName: "addDeviceDialog"
        title: qsTranslate("BindView", "Add a device")
        height: Math.min(maximumHeight, 600)
        padding: 0
        topPadding: 0
        bottomPadding: 12
        contentItem: BindView { id: bindingPage }
        onOpened: bindingPage.focusAddress()
    }

    function navigateTo(url, objectType)
    {
        if (objectType === "PcView") { showDevices(); return }
        if (objectType === "BindView") { showAddDevice(); return }
        var existingItem = stackView.find(function(item, index) {
            return qmltypeof(item, objectType) && (!activeStreamPage || index > activeStreamPage.StackView.index)
        })

        if (existingItem !== null) {
            // Pop to the existing item
            if (stackView.currentItem !== existingItem) stackView.pop(existingItem, StackView.Immediate)
        }
        else {
            // Create a new item
            stackView.push(url, StackView.Immediate)
        }
    }

    Connections {
        target: peerManager
        function onDeviceRemovalFinished(hostId, success) {
            if (success && ComputerManager.deleteHostById(hostId)) return
            errorDialog.text = success ? qsTr("Could not save device removal. Please retry.") : peerManager.status
            errorDialog.helpText = ""
            errorDialog.open()
        }
        function onPeerBound(peer, explicitAdd) {
            ComputerManager.addBoundHost(peer, explicitAdd)
            // Automatic saved-peer refresh must not dismiss a form being edited.
            if (explicitAdd && addDeviceDialog.visible) addDeviceDialog.close()
        }
    }
    Loader {
        objectName: "sessionCanvasPage"
        anchors.fill: parent
        // Retain the selected presentation while Devices is visible. Destroying
        // it would restart decoding and show connection progress on every recall.
        active: window.canvasVisible || (typeof sessionManager !== "undefined" && !!sessionManager.presentation)
        visible: window.canvasVisible
        source: "SessionCanvasView.qml"
    }

    BindingApproval {
        manager: peerManager
        appWindow: window
    }

    // One top bar replaces the sidebar: brand, version and session traffic on
    // the left; sharing, edit, refresh and settings on the right.
    MainTopBar {
        id: topBar
    }
    Timer { interval: 21600000; repeat: true; running: true; onTriggered: AutoUpdateChecker.start() }
    MainStatusDialogs {
        id: statusDialogs
        trafficSummary: topBar.trafficSummary
        memorySummary: topBar.memorySummary
    }
    Shortcut { enabled: navigationVisible; sequences: [StandardKey.New]; onActivated: navigateTo("qrc:/gui/BindView.qml", "BindView") }
    Shortcut { enabled: navigationVisible; sequences: [StandardKey.Preferences]; onActivated: navigateTo("qrc:/gui/SettingsHome.qml", "SettingsHome") }
    Shortcut { enabled: navigationVisible; sequences: [StandardKey.HelpContents]; onActivated: navigateTo("qrc:/gui/SetupView.qml", "SetupView") }

    ErrorMessageDialog {
        id: noHwDecoderDialog
        text: qsTr("No functioning hardware accelerated video decoder was detected by Moonlight. " +
                   "Your streaming performance may be severely degraded in this configuration.")
        helpText: qsTr("Click the Help button for more information on solving this problem.")
        helpUrl: "https://github.com/moonlight-stream/moonlight-docs/wiki/Fixing-Hardware-Decoding-Problems"
    }

    ErrorMessageDialog {
        id: xWaylandDialog
        text: qsTr("Hardware acceleration doesn't work on XWayland. Continuing on XWayland may result in poor streaming performance. " +
                   "Try running with QT_QPA_PLATFORM=wayland or switch to X11.")
        helpText: qsTr("Click the Help button for more information.")
        helpUrl: "https://github.com/moonlight-stream/moonlight-docs/wiki/Fixing-Hardware-Decoding-Problems"
    }

    NavigableMessageDialog {
        id: wow64Dialog
        standardButtons: Dialog.Ok | Dialog.Cancel
        text: qsTr("This version of Moonlight isn't optimized for your PC. Please download the '%1' version of Moonlight for the best streaming performance.").arg(SystemProperties.friendlyNativeArchName)
        onAccepted: {
            Qt.openUrlExternally("https://github.com/keithxc/deskport/releases");
        }
    }

    ErrorMessageDialog {
        id: unmappedGamepadDialog
        property string unmappedGamepads : ""
        text: qsTr("Moonlight detected gamepads without a mapping:") + "\n" + unmappedGamepads
        helpTextSeparator: "\n\n"
        helpText: qsTr("Click the Help button for information on how to map your gamepads.")
        helpUrl: "https://github.com/moonlight-stream/moonlight-docs/wiki/Gamepad-Mapping"
    }

    // This dialog appears when quitting via keyboard or gamepad button
    NavigableMessageDialog {
        id: quitConfirmationDialog
        standardButtons: Dialog.Yes | Dialog.No
        text: qsTr("Are you sure you want to quit?")
        // For keyboard/gamepad navigation
        onAccepted: window.hide()
    }

    // HACK: This belongs in StreamSegue but keeping a dialog around after the parent
    // dies can trigger bugs in Qt 5.12 that cause the app to crash. For now, we will
    // host this dialog in a QML component that is never destroyed.
    //
    // To repro: Start a stream, cut the network connection to trigger the "Connection
    // terminated" dialog, wait until the app grid times out back to the PC grid, then
    // try to dismiss the dialog.
    ErrorMessageDialog {
        id: streamSegueErrorDialog

        property bool quitAfter: false

        onClosed: {
            if (quitAfter) {
                Qt.quit()
            }

            // StreamSegue assumes its dialog will be re-created each time we
            // start streaming, so fake it by wiping out the text each time.
            text = ""
        }
    }

    NavigableDialog {
        id: addPcDialog
        objectName: "addLegacyHost"
        title: qsTr("Add a legacy host")
        property string label: qsTr("Enter the host IP address or hostname:")

        standardButtons: Dialog.Ok | Dialog.Cancel

        onOpened: {
            // Force keyboard focus on the textbox so keyboard navigation works
            editText.forceActiveFocus()
        }

        onClosed: {
            editText.clear()
        }

        onAccepted: {
            if (editText.text) {
                ComputerManager.addNewHostManually(editText.text.trim())
            }
        }

        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: addPcDialog.label
                color: ui.text
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }

            Label {
                text: qsTr("DeskPort defaults to :48989. If the sharing page shows another port, enter address:port. For a default Sunshine host, use :47989.")
                color: ui.muted
                font.pixelSize: ui.small
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }

            TextField {
                id: editText
                Layout.fillWidth: true
                focus: true

                Keys.onReturnPressed: {
                    addPcDialog.accept()
                }

                Keys.onEnterPressed: {
                    addPcDialog.accept()
                }
            }
        }
    }
}
