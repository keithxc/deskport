import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

NavigableDialog {
    id: dialog
    objectName: "tailscaleDialog"
    title: qsTr("Built-in Tailscale")
    standardButtons: Dialog.NoButton
    padding: 0
    topPadding: 0
    bottomPadding: 16

    signal addPeerRequested(string address)

    readonly property var manager: typeof tailscaleManager !== "undefined" ? tailscaleManager : null
    readonly property string tsState: manager ? manager.state : "disabled"
    readonly property bool tsRunning: tsState === "running"
    readonly property bool tsSystem: tsState === "system"
    readonly property bool tsError: tsState === "error"
    readonly property color statusToneColor: tsRunning || tsSystem
        ? dialog.panelTheme.accent
        : tsError ? dialog.panelTheme.danger : dialog.panelTheme.muted
    readonly property string statusSubtitle: {
        if (!manager) return ""
        if (tsSystem) return qsTr("System Tailscale VPN is already active; built-in node is automatically paused.")
        if (manager.selfName.length > 0 && manager.tailnet.length > 0)
            return manager.selfName + " · " + manager.tailnet
        return ""
    }

    property string pingNotice: ""
    property bool pingOk: true
    property bool pingBusy: false
    property string copiedTag: ""
    property string formError: ""
    property string savedNotice: ""
    property string authKeyError: ""

    function osKeyFor(system) {
        var os = (system || "").toLowerCase()
        if (/mac|darwin|osx|ios|ipad/.test(os)) return "apple"
        if (/windows/.test(os)) return "windows"
        for (var i = 0, names = ["nixos", "ubuntu", "debian", "fedora", "arch"]; i < names.length; ++i)
            if (os.indexOf(names[i]) >= 0) return names[i]
        return /linux|android/.test(os) ? "linux" : "computer"
    }

    function copyWithFeedback(tag, value) {
        if (!manager || !value || value.length === 0) return
        if (manager.copyText(value)) {
            copiedTag = tag
            copiedReset.restart()
        }
    }

    function validateAndSaveConfig() {
        formError = ""
        savedNotice = ""
        if (!manager) return false
        var trimmedUrl = controlField.text.trim()
        var trimmedHost = hostnameField.text.trim()
        if (trimmedUrl.length > 0 && trimmedUrl.indexOf("https://") !== 0 && trimmedUrl.indexOf("http://") !== 0) {
            formError = qsTr("Enter a valid http:// or https:// URL, or leave empty for official Tailscale.")
            return false
        }
        if (trimmedHost.length === 0) {
            formError = qsTr("Enter a device name.")
            return false
        }
        manager.saveConfig(trimmedUrl, trimmedHost)
        savedNotice = qsTr("Settings saved.")
        savedNoticeReset.restart()
        return true
    }

    Timer { id: copiedReset; interval: 2000; onTriggered: dialog.copiedTag = "" }
    Timer { id: savedNoticeReset; interval: 2500; onTriggered: dialog.savedNotice = "" }

    Connections {
        target: dialog.manager
        function onPingFinished(target, ok, summary) {
            dialog.pingBusy = false
            dialog.pingOk = ok
            dialog.pingNotice = target + " · " + summary
        }
    }

    onAboutToShow: {
        pingNotice = ""
        pingBusy = false
        copiedTag = ""
        formError = ""
        savedNotice = ""
        authKeyError = ""
        if (manager) {
            controlField.text = manager.controlUrl
            hostnameField.text = manager.hostname
            authKeyField.text = ""
            manager.refresh()
        }
    }

    header: Item {
        implicitHeight: 74
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 10
            anchors.topMargin: 6
            spacing: 12
            UiIconTile {
                source: "qrc:/res/ui/link.svg"
                implicitWidth: 40
                implicitHeight: 40
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: dialog.title
                    textFormat: Text.PlainText
                    color: dialog.panelTheme.text
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Label {
                    objectName: "tailscaleHeaderStatus"
                    text: dialog.manager ? dialog.manager.summaryText : qsTr("Off")
                    textFormat: Text.PlainText
                    color: dialog.statusToneColor
                    font.pixelSize: dialog.panelTheme.small
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
            UiIconButton {
                objectName: "panelClose"
                source: "qrc:/res/ui/close.svg"
                Accessible.name: qsTranslate("NavigableDialog", "Close")
                onClicked: dialog.close()
            }
        }
    }

    contentItem: ScrollView {
        id: scroller
        clip: true
        implicitHeight: Math.min(540, contentCol.implicitHeight + 4)
        contentWidth: availableWidth

        ColumnLayout {
            id: contentCol
            x: 16
            width: Math.max(0, scroller.availableWidth - 32)
            spacing: 16

            UiGroup {
                footnote: qsTr("Runs an app-scoped Tailscale node without using the system VPN slot. Automatically pauses when OS-level Tailscale VPN is active.")

                UiRow {
                    objectName: "tailscaleEnableSwitch"
                    visible: dialog.manager !== null && dialog.manager.configured
                    iconSource: "qrc:/res/ui/link.svg"
                    title: qsTr("Enable built-in Tailscale")
                    switchable: true
                    on: dialog.manager !== null && dialog.manager.enabled
                    onSwitched: function(value) {
                        if (dialog.manager) dialog.manager.setEnabled(value)
                    }
                }

                UiRow {
                    objectName: "tailscaleStatusRow"
                    iconSource: "qrc:/res/ui/privacy.svg"
                    readOnly: true
                    title: qsTr("Status")
                    detail: dialog.statusSubtitle
                    value: dialog.manager ? dialog.manager.summaryText : qsTr("Off")
                }

                Item {
                    id: selfIpRow
                    objectName: "tailscaleSelfIpRow"
                    visible: dialog.manager !== null && dialog.manager.selfIp.length > 0
                    width: parent.width
                    implicitHeight: visible ? Math.max(52, selfIpLayout.implicitHeight + 16) : 0
                    RowLayout {
                        id: selfIpLayout
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 14
                        spacing: 12
                        UiIconTile { source: "qrc:/res/ui/clipboard.svg" }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                text: qsTr("Tailscale IP")
                                textFormat: Text.PlainText
                                color: dialog.panelTheme.text
                                font.pixelSize: dialog.panelTheme.body
                                Layout.fillWidth: true
                            }
                            Label {
                                text: dialog.manager ? dialog.manager.selfIp : ""
                                textFormat: Text.PlainText
                                color: dialog.panelTheme.muted
                                font.pixelSize: dialog.panelTheme.small
                                Layout.fillWidth: true
                            }
                        }
                        UiButton {
                            objectName: "tailscaleCopySelfIp"
                            tinted: true
                            implicitHeight: 34
                            text: dialog.copiedTag === "selfIp" ? qsTr("Copied") : qsTr("Copy")
                            Accessible.name: qsTr("Copy IP address")
                            onClicked: dialog.copyWithFeedback("selfIp", dialog.manager ? dialog.manager.selfIp : "")
                        }
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.leftMargin: 64
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        height: 1
                        color: dialog.panelTheme.line
                    }
                }

                UiRow {
                    objectName: "tailscaleSystemRow"
                    iconSource: "qrc:/res/ui/language.svg"
                    readOnly: true
                    title: qsTr("System Tailscale")
                    value: dialog.manager ? dialog.manager.systemStatusText : qsTr("Not detected")
                    divider: false
                }
            }

            Rectangle {
                objectName: "tailscaleErrorBanner"
                visible: dialog.manager !== null && dialog.manager.lastError.length > 0
                Layout.fillWidth: true
                implicitHeight: errorLabel.implicitHeight + 20
                radius: 12
                color: Qt.rgba(dialog.panelTheme.danger.r, dialog.panelTheme.danger.g, dialog.panelTheme.danger.b, dialog.panelTheme.dark ? 0.18 : 0.10)
                border.color: Qt.rgba(dialog.panelTheme.danger.r, dialog.panelTheme.danger.g, dialog.panelTheme.danger.b, 0.35)
                Label {
                    id: errorLabel
                    anchors.fill: parent
                    anchors.margins: 10
                    text: dialog.manager ? dialog.manager.lastError : ""
                    textFormat: Text.PlainText
                    color: dialog.panelTheme.danger
                    font.pixelSize: dialog.panelTheme.small
                    wrapMode: Text.WordWrap
                }
            }

            Rectangle {
                objectName: "tailscaleAuthBanner"
                visible: dialog.manager !== null && dialog.manager.authUrl.length > 0
                Layout.fillWidth: true
                implicitHeight: authBannerCol.implicitHeight + 24
                radius: 16
                color: dialog.panelTheme.tint
                border.color: Qt.rgba(dialog.panelTheme.accent.r, dialog.panelTheme.accent.g, dialog.panelTheme.accent.b, 0.35)
                ColumnLayout {
                    id: authBannerCol
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10
                    Label {
                        text: qsTr("Complete sign-in in your browser or copy the URL for Headscale approval.")
                        textFormat: Text.PlainText
                        color: dialog.panelTheme.text
                        font.pixelSize: dialog.panelTheme.small
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    TextField {
                        objectName: "tailscaleAuthUrlField"
                        Layout.fillWidth: true
                        readOnly: true
                        selectByMouse: true
                        text: dialog.manager ? dialog.manager.authUrl : ""
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        UiButton {
                            objectName: "tailscaleOpenAuthButton"
                            text: qsTr("Open sign-in page")
                            filled: true
                            onClicked: if (dialog.manager) Qt.openUrlExternally(dialog.manager.authUrl)
                        }
                        UiButton {
                            objectName: "tailscaleCopyAuthButton"
                            text: dialog.copiedTag === "authUrl" ? qsTr("Copied") : qsTr("Copy sign-in URL")
                            onClicked: dialog.copyWithFeedback("authUrl", dialog.manager ? dialog.manager.authUrl : "")
                        }
                    }
                }
            }

            UiGroup {
                title: qsTr("Configuration")

                ColumnLayout {
                    width: parent.width
                    spacing: 10
                    Item { height: 2 }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        spacing: 6

                        Label {
                            text: qsTr("Control server")
                            textFormat: Text.PlainText
                            color: dialog.panelTheme.text
                            font.pixelSize: dialog.panelTheme.body
                            font.weight: Font.Medium
                        }
                        TextField {
                            id: controlField
                            objectName: "tailscaleControlField"
                            Layout.fillWidth: true
                            placeholderText: "https://hs.example.com:8443"
                            selectByMouse: true
                            onTextEdited: { dialog.formError = ""; dialog.savedNotice = "" }
                            onAccepted: dialog.validateAndSaveConfig()
                        }
                        Label {
                            text: qsTr("Leave empty for official Tailscale, or enter your Headscale server URL (https://…).")
                            textFormat: Text.PlainText
                            color: dialog.panelTheme.muted
                            font.pixelSize: dialog.panelTheme.small
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        spacing: 6

                        Label {
                            text: qsTr("Device name")
                            textFormat: Text.PlainText
                            color: dialog.panelTheme.text
                            font.pixelSize: dialog.panelTheme.body
                            font.weight: Font.Medium
                        }
                        TextField {
                            id: hostnameField
                            objectName: "tailscaleHostnameField"
                            Layout.fillWidth: true
                            placeholderText: "deskport-desktop"
                            selectByMouse: true
                            onTextEdited: { dialog.formError = ""; dialog.savedNotice = "" }
                            onAccepted: dialog.validateAndSaveConfig()
                        }
                        Label {
                            text: qsTr("Hostname shown to your tailnet.")
                            textFormat: Text.PlainText
                            color: dialog.panelTheme.muted
                            font.pixelSize: dialog.panelTheme.small
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                    }

                    Label {
                        objectName: "tailscaleFormError"
                        visible: dialog.formError.length > 0
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        text: dialog.formError
                        textFormat: Text.PlainText
                        color: dialog.panelTheme.danger
                        font.pixelSize: dialog.panelTheme.small
                        wrapMode: Text.WordWrap
                    }

                    Label {
                        objectName: "tailscaleSavedNotice"
                        visible: dialog.savedNotice.length > 0
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        text: dialog.savedNotice
                        textFormat: Text.PlainText
                        color: dialog.panelTheme.accent
                        font.pixelSize: dialog.panelTheme.small
                        wrapMode: Text.WordWrap
                    }

                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        spacing: 8

                        UiButton {
                            objectName: "tailscaleSignInButton"
                            visible: dialog.manager !== null && !dialog.manager.configured
                            text: qsTr("Sign in")
                            filled: true
                            onClicked: {
                                if (!dialog.validateAndSaveConfig()) return
                                if (dialog.manager) dialog.manager.startInteractiveSignIn()
                            }
                        }
                        UiButton {
                            objectName: "tailscaleSaveButton"
                            text: qsTr("Save")
                            filled: dialog.manager !== null && dialog.manager.configured
                            tinted: dialog.manager !== null && !dialog.manager.configured
                            onClicked: dialog.validateAndSaveConfig()
                        }
                        UiButton {
                            objectName: "tailscaleRefreshButton"
                            text: qsTr("Refresh status")
                            onClicked: if (dialog.manager) dialog.manager.refresh()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        height: 1
                        color: dialog.panelTheme.line
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        spacing: 6

                        Label {
                            text: qsTr("Sign in with pre-auth key")
                            textFormat: Text.PlainText
                            color: dialog.panelTheme.text
                            font.pixelSize: dialog.panelTheme.body
                            font.weight: Font.Medium
                        }
                        Label {
                            text: qsTr("Register immediately using a Tailscale or Headscale auth key.")
                            textFormat: Text.PlainText
                            color: dialog.panelTheme.muted
                            font.pixelSize: dialog.panelTheme.small
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            TextField {
                                id: authKeyField
                                objectName: "tailscaleAuthKeyField"
                                Layout.fillWidth: true
                                echoMode: TextInput.Password
                                placeholderText: qsTr("tskey-auth-… or Headscale key")
                                selectByMouse: true
                                onTextEdited: dialog.authKeyError = ""
                                onAccepted: authKeySubmitButton.clicked()
                            }
                            UiButton {
                                id: authKeySubmitButton
                                objectName: "tailscaleAuthKeyButton"
                                text: qsTr("Sign in")
                                tinted: true
                                onClicked: {
                                    dialog.authKeyError = ""
                                    var key = authKeyField.text.trim()
                                    if (key.length === 0) {
                                        dialog.authKeyError = qsTr("Enter an auth key.")
                                        return
                                    }
                                    if (!dialog.validateAndSaveConfig()) return
                                    if (dialog.manager) {
                                        dialog.manager.signInWithAuthKey(key)
                                        authKeyField.text = ""
                                    }
                                }
                            }
                        }
                        Label {
                            objectName: "tailscaleAuthKeyError"
                            visible: dialog.authKeyError.length > 0
                            text: dialog.authKeyError
                            textFormat: Text.PlainText
                            color: dialog.panelTheme.danger
                            font.pixelSize: dialog.panelTheme.small
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                    }

                    Item { height: 4 }

                    Rectangle {
                        visible: logoutRow.visible
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        height: 1
                        color: dialog.panelTheme.line
                    }
                }

                UiRow {
                    id: logoutRow
                    objectName: "tailscaleLogoutRow"
                    visible: dialog.manager !== null && (dialog.manager.configured || dialog.manager.enabled || dialog.manager.selfIp.length > 0)
                    iconSource: "qrc:/res/ui/disconnect.svg"
                    title: qsTr("Sign out & reset node")
                    destructive: true
                    divider: false
                    onClicked: logoutConfirm.open()
                }
            }

            UiGroup {
                objectName: "tailscalePeersGroup"
                visible: dialog.tsRunning
                title: dialog.manager && dialog.manager.peers.length > 0
                    ? qsTr("Tailnet devices (%1)").arg(dialog.manager.peers.length)
                    : qsTr("Tailnet devices")
                footnote: dialog.manager && dialog.manager.peers.length === 0
                    ? qsTr("No other devices found on your tailnet yet.") : ""

                Item {
                    visible: dialog.pingBusy || dialog.pingNotice.length > 0
                    width: parent.width
                    implicitHeight: visible ? pingRowLayout.implicitHeight + 16 : 0
                    RowLayout {
                        id: pingRowLayout
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 8
                        BusyIndicator {
                            visible: dialog.pingBusy
                            running: dialog.pingBusy
                            implicitWidth: 18
                            implicitHeight: 18
                        }
                        Label {
                            objectName: "tailscalePingNotice"
                            text: dialog.pingBusy ? qsTr("Testing connection…") : dialog.pingNotice
                            textFormat: Text.PlainText
                            color: dialog.pingBusy ? dialog.panelTheme.muted : (dialog.pingOk ? dialog.panelTheme.accent : dialog.panelTheme.danger)
                            font.pixelSize: dialog.panelTheme.small
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                    }
                    Rectangle {
                        visible: dialog.manager !== null && dialog.manager.peers.length > 0
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        height: 1
                        color: dialog.panelTheme.line
                    }
                }

                Repeater {
                    model: dialog.manager ? dialog.manager.peers : []
                    delegate: Item {
                        objectName: "tailscalePeer-" + index
                        width: parent ? parent.width : 0
                        implicitHeight: Math.max(58, peerRow.implicitHeight + 16)
                        RowLayout {
                            id: peerRow
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 12
                            spacing: 10
                            Image {
                                source: "qrc:/res/os/" + dialog.osKeyFor(modelData.os) + ".svg"
                                sourceSize.width: 48
                                sourceSize.height: 48
                                Layout.preferredWidth: 26
                                Layout.preferredHeight: 26
                                fillMode: Image.PreserveAspectFit
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: modelData.name
                                    textFormat: Text.PlainText
                                    color: dialog.panelTheme.text
                                    font.pixelSize: dialog.panelTheme.body
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                                Label {
                                    text: modelData.ip + (modelData.os && modelData.os.length > 0 ? " · " + modelData.os : "")
                                    textFormat: Text.PlainText
                                    color: dialog.panelTheme.muted
                                    font.pixelSize: dialog.panelTheme.small
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                                Label {
                                    text: modelData.routeLabel
                                    textFormat: Text.PlainText
                                    color: modelData.online
                                        ? (modelData.direct ? dialog.panelTheme.online : dialog.panelTheme.warning)
                                        : dialog.panelTheme.muted
                                    font.pixelSize: dialog.panelTheme.small
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }
                            UiButton {
                                objectName: "tailscalePeerAdd-" + index
                                tinted: true
                                implicitHeight: 32
                                implicitWidth: Math.max(56, contentItem.implicitWidth + 18)
                                leftPadding: 9; rightPadding: 9
                                text: qsTr("Add")
                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Add to DeskPort Devices")
                                Accessible.name: qsTr("Add to DeskPort Devices")
                                onClicked: {
                                    var ip = modelData.ip
                                    dialog.close()
                                    Qt.callLater(function() { dialog.addPeerRequested(ip) })
                                }
                            }
                            UiButton {
                                objectName: "tailscalePeerCopy-" + index
                                implicitHeight: 32
                                implicitWidth: Math.max(56, contentItem.implicitWidth + 18)
                                leftPadding: 9; rightPadding: 9
                                text: dialog.copiedTag === ("peer:" + modelData.ip) ? qsTr("Copied") : qsTr("Copy")
                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Copy IP address")
                                Accessible.name: qsTr("Copy IP address")
                                onClicked: dialog.copyWithFeedback("peer:" + modelData.ip, modelData.ip)
                            }
                            UiButton {
                                objectName: "tailscalePeerPing-" + index
                                implicitHeight: 32
                                implicitWidth: Math.max(56, contentItem.implicitWidth + 18)
                                leftPadding: 9; rightPadding: 9
                                text: qsTr("Ping")
                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Test connection (Ping)")
                                Accessible.name: qsTr("Test connection (Ping)")
                                onClicked: {
                                    dialog.pingBusy = true
                                    dialog.pingNotice = ""
                                    if (dialog.manager) dialog.manager.pingPeer(modelData.ip)
                                }
                            }
                        }
                        Rectangle {
                            visible: dialog.manager !== null && index < dialog.manager.peers.length - 1
                            anchors.bottom: parent.bottom
                            anchors.left: parent.left
                            anchors.leftMargin: 50
                            anchors.right: parent.right
                            anchors.rightMargin: 14
                            height: 1
                            color: dialog.panelTheme.line
                        }
                    }
                }
            }
        }
    }

    NavigableMessageDialog {
        id: logoutConfirm
        objectName: "tailscaleLogoutConfirm"
        title: qsTr("Sign out of Tailscale?")
        text: qsTr("Removes this app's saved Tailscale node identity from this device.")
        standardButtons: Dialog.Ok | Dialog.Cancel
        destructive: true
        acceptText: qsTr("Sign out")
        onAccepted: if (dialog.manager) dialog.manager.logout()
    }
}
