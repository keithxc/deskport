import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

NavigableDialog {
    id: dialog
    objectName: "tailscaleDialog"
    title: "Built-in Tailscale"
    standardButtons: Dialog.Close

    property string pingNotice: ""

    Connections {
        target: typeof tailscaleManager !== "undefined" ? tailscaleManager : null
        function onPingFinished(target, ok, summary) {
            dialog.pingNotice = target + ": " + summary
        }
    }

    onAboutToShow: {
        pingNotice = ""
        if (typeof tailscaleManager !== "undefined") {
            controlField.text = tailscaleManager.controlUrl
            hostnameField.text = tailscaleManager.hostname
            authKeyField.text = ""
            tailscaleManager.refresh()
        }
    }

    contentItem: Flickable {
        implicitWidth: 460
        implicitHeight: Math.min(540, contentCol.implicitHeight)
        contentHeight: contentCol.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        ColumnLayout {
            id: contentCol
            width: parent.width
            spacing: 12

            UiRow {
                Layout.fillWidth: true
                iconSource: "qrc:/res/ui/link.svg"
                title: "Enable built-in Tailscale"
                detail: "Runs an app-scoped node without system VPN; automatically pauses when OS Tailscale is active."
                switchable: true
                on: typeof tailscaleManager !== "undefined" && tailscaleManager.enabled
                onSwitched: function(value) {
                    if (typeof tailscaleManager !== "undefined") tailscaleManager.setEnabled(value)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Label { text: "Status"; color: dialog.panelTheme.muted; Layout.fillWidth: true }
                Label {
                    text: typeof tailscaleManager !== "undefined" ? tailscaleManager.summaryText : "Off"
                    color: (typeof tailscaleManager !== "undefined" && (tailscaleManager.state === "running" || tailscaleManager.state === "system"))
                        ? dialog.panelTheme.accent : dialog.panelTheme.text
                    font.bold: true
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Label { text: "System Tailscale"; color: dialog.panelTheme.muted; Layout.fillWidth: true }
                Label {
                    text: typeof tailscaleManager !== "undefined" ? tailscaleManager.systemStatusText : "Not detected"
                    color: dialog.panelTheme.text
                }
            }

            Label {
                visible: typeof tailscaleManager !== "undefined" && tailscaleManager.lastError.length > 0
                text: typeof tailscaleManager !== "undefined" ? tailscaleManager.lastError : ""
                color: dialog.panelTheme.danger
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            RowLayout {
                visible: typeof tailscaleManager !== "undefined" && tailscaleManager.authUrl.length > 0
                Layout.fillWidth: true
                spacing: 8
                UiButton {
                    text: "Open sign-in page"
                    primary: true
                    onClicked: Qt.openUrlExternally(tailscaleManager.authUrl)
                }
                TextField {
                    Layout.fillWidth: true
                    readOnly: true
                    selectByMouse: true
                    text: typeof tailscaleManager !== "undefined" ? tailscaleManager.authUrl : ""
                }
            }

            Label { text: "Control server (leave empty for official Tailscale)"; color: dialog.panelTheme.muted; font.pixelSize: 12 }
            TextField {
                id: controlField
                Layout.fillWidth: true
                placeholderText: "https://hs.example.com:8443"
            }

            Label { text: "Device name"; color: dialog.panelTheme.muted; font.pixelSize: 12 }
            TextField {
                id: hostnameField
                Layout.fillWidth: true
                placeholderText: "deskport-desktop"
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                UiButton {
                    text: "Save settings"
                    onClicked: {
                        if (typeof tailscaleManager !== "undefined")
                            tailscaleManager.saveConfig(controlField.text, hostnameField.text)
                    }
                }
                UiButton {
                    text: "Refresh"
                    onClicked: {
                        if (typeof tailscaleManager !== "undefined") tailscaleManager.refresh()
                    }
                }
                UiButton {
                    visible: typeof tailscaleManager !== "undefined" && (tailscaleManager.enabled || tailscaleManager.selfIp.length > 0)
                    text: "Sign out"
                    danger: true
                    onClicked: {
                        if (typeof tailscaleManager !== "undefined") tailscaleManager.logout()
                    }
                }
            }

            Label { text: "Pre-auth key (Headscale / Tailscale one-time sign-in)"; color: dialog.panelTheme.muted; font.pixelSize: 12 }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                TextField {
                    id: authKeyField
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    placeholderText: "tskey-auth-… or Headscale key"
                }
                UiButton {
                    text: "Sign in"
                    onClicked: {
                        if (typeof tailscaleManager !== "undefined" && authKeyField.text.trim().length > 0) {
                            tailscaleManager.saveConfig(controlField.text, hostnameField.text)
                            tailscaleManager.signInWithAuthKey(authKeyField.text)
                            authKeyField.text = ""
                        }
                    }
                }
            }

            Label {
                visible: dialog.pingNotice.length > 0
                text: dialog.pingNotice
                color: dialog.panelTheme.accent
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            Label {
                visible: typeof tailscaleManager !== "undefined" && tailscaleManager.peers.length > 0
                text: "Tailnet devices (" + (typeof tailscaleManager !== "undefined" ? tailscaleManager.peers.length : 0) + ")"
                color: dialog.panelTheme.muted
                font.bold: true
            }

            Repeater {
                model: typeof tailscaleManager !== "undefined" ? tailscaleManager.peers : []
                delegate: RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: modelData.name; color: dialog.panelTheme.text; font.bold: true }
                        Label { text: modelData.ip + " · " + modelData.routeLabel; color: dialog.panelTheme.muted; font.pixelSize: 12 }
                    }
                    UiButton {
                        text: "Ping"
                        onClicked: tailscaleManager.pingPeer(modelData.ip)
                    }
                }
            }
        }
    }
}
