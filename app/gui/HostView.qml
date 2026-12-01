import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3

UiPage {
    id: page
    readonly property var webHost: typeof browserHost === "undefined" ? null : browserHost
    property string browserPairingError: ""
    property real clockNow: Date.now()
    property string authenticatorQr: ""
    property string selectedBrowserUrl: ""
    property string copiedBrowserUrl: ""
    readonly property string activeBrowserUrl: page.webHost && page.webHost.urls.length > 0
        ? (page.webHost.urls.indexOf(page.selectedBrowserUrl) >= 0 ? page.selectedBrowserUrl : page.webHost.urls[0]) : ""
    Timer { id: copiedReset; interval: 2000; onTriggered: page.copiedBrowserUrl = "" }
    Timer { interval: 1000; repeat: true; running: page.visible && page.webHost !== null; onTriggered: page.clockNow = Date.now() }
    Component.onCompleted: hostManager.refreshPermissions()
    Timer { interval: 3000; repeat: true; running: page.visible; onTriggered: hostManager.refreshPermissions() }
    objectName: qsTr("Sharing")
    heading: qsTr("Share this computer.")
    description: Qt.platform.os === "osx" ? qsTr("Share a dedicated virtual display. DeskPort stays available when its window is hidden.") : qsTr("Share your current desktop. DeskPort stays available when its window is hidden.")
    UiCard {
        ColumnLayout {
            anchors.fill: parent; spacing: 14
            RowLayout {
                Layout.fillWidth: true
                ColumnLayout {
                    Layout.fillWidth: true
                    Label { text: hostManager.deviceName; textFormat: Text.PlainText; font.pixelSize: 23; color: ui.text; font.weight: Font.DemiBold }
                    Label { id: sharingState; text: hostManager.changing ? qsTr("Updating sharing…") : hostManager.running ? qsTr("Sharing service is running") : qsTr("Sharing is off"); color: hostManager.running ? ui.accent : ui.muted }
                }
                UiButton {
                    text: hostManager.running ? qsTr("Stop sharing") : qsTr("Start sharing")
                    highlighted: !hostManager.running
                    enabled: hostManager.available && !hostManager.changing
                    onClicked: hostManager.running ? hostManager.stop() : hostManager.start([2560,2880,3840][size.currentIndex], [1440,1800,2160][size.currentIndex])
                }
            }
            Label { visible: text.length > 0 && text !== sharingState.text; text: hostManager.status; color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            UiButton {
                id: browserDetails
                objectName: "browserAccessDetails"
                text: qsTr("Browser access")
                checkable: true
                visible: page.webHost !== null && hostManager.available
            }
            ColumnLayout {
                visible: browserDetails.checked && page.webHost !== null
                Layout.fillWidth: true; spacing: 10
                Label {
                    objectName: "browserAccessState"
                    text: !page.webHost || page.webHost.listening !== true ? qsTr("Browser access is not running.")
                        : page.webHost.tailnetListening === true ? qsTr("Browser access is on for this network and your Tailscale network.")
                        : qsTr("Browser access is on for this network.")
                    color: page.webHost && page.webHost.listening === true ? ui.accent : ui.warning
                    wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
                Label {
                    visible: page.webHost !== null && page.webHost.tailnetListening === true && page.webHost.tailnetIdentity === true
                    text: qsTr("Devices signed in to the same Tailscale account connect without the code.")
                    color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
                Label {
                    text: qsTr("Scan or open the URL on your other device, then enter the 6-digit code shown here or in your authenticator app. It changes every 30 seconds.")
                    color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
                Image {
                    objectName: "browserAccessQr"
                    source: page.webHost && page.activeBrowserUrl.length > 0 && typeof page.webHost.qrForUrl === "function"
                        ? page.webHost.qrForUrl(page.activeBrowserUrl)
                        : (page.webHost ? page.webHost.qrSource : "")
                    visible: source.toString().length > 0
                    sourceSize: Qt.size(192, 192)
                    Layout.preferredWidth: 192; Layout.preferredHeight: 192
                    smooth: false
                }
                RowLayout {
                    spacing: 10
                    TextField {
                        objectName: "browserAccessCode"
                        // Hidden until requested so the code is not exposed to onlookers.
                        text: page.webHost ? (showCode.checked ? page.webHost.accessCode : "••••••") : ""
                        readOnly: true; selectByMouse: showCode.checked
                        font.pixelSize: 28; font.letterSpacing: 5
                        Layout.preferredWidth: 240
                        Accessible.name: qsTr("Browser access code")
                    }
                    UiButton {
                        id: showCode
                        objectName: "browserAccessShowCode"
                        checkable: true
                        text: checked ? qsTr("Hide code") : qsTr("Show code")
                    }
                    Label {
                        objectName: "browserAccessCodeCountdown"
                        visible: page.webHost !== null && page.webHost.listening === true
                        text: qsTr("Changes in %1 s").arg(page.webHost ? Math.max(0, Math.ceil((page.webHost.accessCodeExpiresAt - page.clockNow) / 1000)) : 0)
                        color: ui.muted
                    }
                }
                Label {
                    objectName: "browserAccessCodeLocked"
                    visible: page.webHost !== null && page.webHost.codeLockedUntil > page.clockNow
                    text: qsTr("Too many wrong codes. Code sign-in is paused until %1.").arg(page.webHost ? new Date(page.webHost.codeLockedUntil).toLocaleTimeString(Qt.locale(), Locale.ShortFormat) : "")
                    color: ui.warning; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
                RowLayout {
                    spacing: 10
                    UiButton {
                        id: authenticatorToggle
                        objectName: "browserAuthenticatorToggle"
                        checkable: true
                        enabled: page.webHost !== null && page.webHost.listening === true
                        text: checked ? qsTr("Hide authenticator QR") : qsTr("Add to authenticator app")
                        // Generated on request only; the QR holds the code secret.
                        onCheckedChanged: page.authenticatorQr = checked && page.webHost ? page.webHost.authenticatorQr() : ""
                    }
                    UiButton {
                        objectName: "browserAuthenticatorReset"
                        visible: authenticatorToggle.checked
                        text: qsTr("Reset code secret")
                        onClicked: {
                            page.browserPairingError = page.webHost.resetAuthenticator() ? "" : qsTr("Could not save a new code secret. Please try again.")
                            page.authenticatorQr = page.webHost.authenticatorQr()
                        }
                    }
                }
                Label {
                    visible: authenticatorToggle.checked
                    text: qsTr("Scan with Ente Auth or another authenticator app to get the same code on your phone. Anyone with this QR code can sign in from a browser. Reset code secret disconnects every authenticator.")
                    color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
                Image {
                    objectName: "browserAuthenticatorQr"
                    source: page.authenticatorQr
                    visible: authenticatorToggle.checked && page.authenticatorQr.length > 0
                    sourceSize: Qt.size(192, 192)
                    Layout.preferredWidth: 192; Layout.preferredHeight: 192
                    smooth: false
                }
                Repeater {
                    model: page.webHost ? page.webHost.urls : []
                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        TextField {
                            text: modelData; readOnly: true; selectByMouse: true
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Browser URL")
                        }
                        UiButton {
                            objectName: "copyBrowserUrl-" + index
                            visible: page.webHost !== null && typeof page.webHost.copyText === "function"
                            text: page.copiedBrowserUrl === modelData ? qsTr("Copied") : qsTr("Copy URL")
                            onClicked: if (page.webHost && typeof page.webHost.copyText === "function" && page.webHost.copyText(modelData)) {
                                page.copiedBrowserUrl = modelData
                                copiedReset.restart()
                            }
                        }
                        UiButton {
                            objectName: "qrBrowserUrl-" + index
                            visible: page.webHost !== null && page.webHost.urls.length > 1 && typeof page.webHost.qrForUrl === "function"
                            highlighted: page.activeBrowserUrl === modelData
                            text: qsTr("Show QR")
                            onClicked: page.selectedBrowserUrl = modelData
                        }
                    }
                }
                Label {
                    text: page.webHost ? page.webHost.errorString : ""
                    visible: text.length > 0
                    color: ui.warning; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
                Label {
                    text: qsTr("A browser that is not remembered needs a new code after it is closed. Start sharing before connecting. A local HTTPS certificate needs to be trusted on the connecting device.")
                    color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
                Label {
                    text: qsTr("Paired browsers")
                    color: ui.text; font.bold: true; Layout.fillWidth: true
                }
                Label {
                    visible: page.webHost !== null && page.webHost.pairedBrowsers.length === 0
                    text: qsTr("Choose Remember this browser for 7 days when connecting to skip the code on that browser.")
                    color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
                Repeater {
                    model: page.webHost ? page.webHost.pairedBrowsers : []
                    RowLayout {
                        Layout.fillWidth: true; spacing: 10
                        Label {
                            text: modelData.name; textFormat: Text.PlainText
                            color: ui.text; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                        UiButton {
                            objectName: "revokeBrowserPairing-" + modelData.id
                            text: qsTr("Remove pairing")
                            onClicked: page.browserPairingError = page.webHost.revokeBrowser(modelData.id) ? "" : qsTr("Could not save the pairing removal. Please try again.")
                        }
                    }
                }
                Label {
                    visible: page.browserPairingError.length > 0
                    text: page.browserPairingError; color: ui.warning
                    wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
            }
        }
    }
    UiCard {
        ColumnLayout {
            anchors.fill: parent; spacing: ui.gap
            Label { text: qsTr("Connection readiness"); color: ui.text; font.pixelSize: ui.title; font.bold: true }
            Label {
                text: !hostManager.running ? qsTr("Start sharing to accept connections.") : hostManager.readiness === "attention" ? qsTr("Sharing needs permission. Review the items below.") : qsTr("Service available. Verify picture and control from an approved device.")
                color: hostManager.readiness === "attention" ? ui.warning : ui.muted
                wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Repeater {
                model: hostManager.permissions
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: modelData.title; color: ui.text; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                        Label { text: modelData.state === "allowed" ? qsTr("Allowed") : modelData.state === "onShare" ? qsTr("Verify when sharing") : modelData.key === "microphone" ? qsTr("Verify when sharing") : qsTr("Needs attention"); color: modelData.state === "allowed" ? ui.accent : ui.warning; font.pixelSize: ui.small }
                    }
                    UiButton {
                        visible: modelData.state !== "allowed" && modelData.state !== "onShare"
                        text: Qt.platform.os === "osx" ? qsTr("Open system settings") : qsTr("Permission guide")
                        onClicked: Qt.platform.os === "osx" ? hostManager.permission(modelData.key) : navigateTo("qrc:/gui/SetupView.qml", "SetupView")
                    }
                }
            }
            Label { text: qsTr("Approved DeskPort devices: %1").arg(peerManager.peers.length); color: ui.text; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: qsTr("Saved approval and network reachability are separate. Legacy PIN clients are managed separately."); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            UiButton { text: qsTr("Manage devices"); onClicked: navigateTo("qrc:/gui/BindView.qml", "BindView") }
        }
    }
    UiCard {
        visible: Qt.platform.os === "osx" || Qt.platform.os === "windows"
        ColumnLayout {
            anchors.fill: parent; spacing: 12
            Label { visible: hostManager.displayWarning.length > 0; text: hostManager.displayWarning; color: ui.warning; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: hostManager.physicalDisplaySharing ? qsTr("Shared Windows display") : qsTr("Built-in virtual display"); color: ui.text; font.pixelSize: 18; font.weight: Font.DemiBold }
            Label { text: hostManager.virtualDisplayActive ? qsTr("Active · %1 × %2 pixels").arg(hostManager.displayWidth).arg(hostManager.displayHeight) : (hostManager.physicalDisplaySharing ? qsTr("Shares this Windows desktop; supported resolutions are restored after disconnect") : (Qt.platform.os === "windows" ? qsTr("Created automatically when sharing starts") : qsTr("Created when an approved client connects"))); color: ui.accent; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { visible: hostManager.virtualDisplayActive; text: qsTr("Workspace · %1 × %2 · %3× scaling").arg(Math.round(hostManager.displayWidth / hostManager.displayScale)).arg(Math.round(hostManager.displayHeight / hostManager.displayScale)).arg(hostManager.displayScale); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: hostManager.physicalDisplaySharing ? qsTr("Uses this Windows desktop. Disconnecting restores the original resolution. Unsupported sizes are reported without changing the display.") : Qt.platform.os === "windows" ? qsTr("Creates a virtual desktop that follows the client window. Choose mirror, exclusive, or extend on the client. Disconnecting restores the previous display layout.") : qsTr("Disconnecting restores your physical screens and removes the virtual display. A brief network interruption keeps the workspace available for recovery."); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
    }
    UiCard {
        ColumnLayout {
            anchors.fill: parent; spacing: 12
            Label { text: qsTr("Sharing preferences"); color: ui.text; font.pixelSize: 18; font.weight: Font.DemiBold }
            UiChoiceRow {
                id: size; objectName: "virtualDisplaySize"
                visible: Qt.platform.os === "osx"
                Layout.fillWidth: true; leftPadding: 0; rightPadding: 0; divider: false
                iconSource: "qrc:/res/ui/screen.svg"
                title: qsTr("Virtual display size")
                options: ["2560 × 1440", "2880 × 1800", "3840 × 2160"]
                currentIndex: Math.max(0, [2560,2880,3840].indexOf(hostManager.sharingWidth))
                enabled: !hostManager.running && !hostManager.changing
                onActivated: function(index) { currentIndex = index }
            }
            Label { visible: Qt.platform.os === "osx"; text: qsTr("Built into DeskPort; BetterDisplay is not required. This is the idle size. An approved client can adjust it automatically while connected."); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: qsTr("Picture, audio and input are chosen on the connecting device. Changes apply after reconnecting."); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Switch { text: qsTr("Start sharing when I log in"); enabled: hostManager.available && !hostManager.loginStartManaged && !hostManager.unattendedEnabled; checked: hostManager.loginStart; onClicked: hostManager.setLoginStart(checked) }
            Switch { visible: Qt.platform.os === "osx"; text: qsTr("Unattended operation"); checked: hostManager.unattendedEnabled; onClicked: hostManager.setUnattended(checked) }
            Label { visible: Qt.platform.os === "osx"; text: qsTr("Start automatically and recover if DeskPort stops. Requires one-time approval in System Settings and a logged-in desktop. Does not unlock FileVault or enable automatic login."); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { visible: Qt.platform.os === "osx"; text: hostManager.unattendedStatus; color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            UiButton { visible: Qt.platform.os === "osx" && hostManager.unattendedEnabled; text: qsTr("Open background permissions"); onClicked: hostManager.openUnattendedSettings() }
            Label { visible: hostManager.loginStartManaged; text: qsTr("Login startup is installed by this computer's system configuration. Change it there, not here."); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
    }
    UiCard {
        ColumnLayout {
            anchors.fill: parent; spacing: 12
            UiButton { id: advanced; text: checked ? qsTr("Hide compatibility & diagnostics") : qsTr("Compatibility & diagnostics"); checkable: true }
            ColumnLayout {
                visible: advanced.checked && !peerManager.clientOnly; Layout.fillWidth: true; spacing: 12
                Label { text: qsTr("Legacy PIN pairing"); color: ui.text; font.pixelSize: 17 }
                Label { text: qsTr("For Moonlight or other clients without mutual binding. Enter the PIN shown on that client. This grants access in one direction."); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                RowLayout {
                    TextField { id: peer; placeholderText: qsTr("Device name"); maximumLength: 64; Layout.fillWidth: true }
                    TextField { id: pin; placeholderText: qsTr("PIN"); maximumLength: 4; inputMethodHints: Qt.ImhDigitsOnly; Layout.preferredWidth: 100 }
                    UiButton { text: qsTr("Allow"); enabled: hostManager.canPair && /^\d{4}$/.test(pin.text) && peer.text.trim().length > 0; onClicked: { hostManager.pair(pin.text, peer.text); pin.clear() } }
                }
                Label { text: qsTr("Host port: %1  ·  Binding port: %2").arg(hostManager.basePort).arg(peerManager.port); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Label { text: qsTr("Device connection port"); color: ui.text }
                RowLayout {
                    Layout.fillWidth: true
                    SpinBox { id: connectionPort; from: 1024; to: 65535; value: peerManager.port; editable: true; Layout.fillWidth: true }
                    UiButton { text: qsTr("Apply"); onClicked: peerManager.setConnectionPort(connectionPort.value) }
                }
                UiButton { text: qsTr("Report a problem…"); onClicked: navigateTo("qrc:/gui/SettingsHome.qml", "SettingsHome") }
            }
        }
    }
}
