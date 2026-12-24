import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3

import AutoUpdateChecker 1.0

Item {
    id: statusDialogs
    // Dialogs attach to Overlay.overlay; keep this holder zero-sized so it
    // never sits above MainTopBar or SessionCanvas in visual hit-testing.
    width: 0; height: 0
    property var trafficSummary
    property var memorySummary
    readonly property bool memoryDetailsVisible: memoryDetails.visible
    function openUpdate() { updateDialog.open() }
    function openTraffic() { trafficDetails.open() }
    function openMemory() { memoryDetails.open() }

    NavigableDialog {
        id: updateDialog; objectName: "updateDialog"
        title: qsTranslate("main", "DeskPort updates")
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                text: AutoUpdateChecker.status === "checking" ? qsTranslate("main", "Checking for updates…")
                    : AutoUpdateChecker.status === "available" ? qsTranslate("main", "New version: %1").arg(AutoUpdateChecker.latestVersion)
                    : AutoUpdateChecker.status === "current" ? qsTranslate("main", "No newer stable release is available.")
                    : qsTranslate("main", "Could not check for updates. Please try again.")
                color: ui.text; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Label {
                visible: AutoUpdateChecker.publishedAt.length > 0
                text: qsTranslate("main", "Published: %1").arg(AutoUpdateChecker.publishedAt.slice(0, 10))
                color: ui.muted
            }
            ScrollView {
                visible: AutoUpdateChecker.releaseUrl.length > 0
                Layout.fillWidth: true; Layout.preferredHeight: 230
                clip: true
                TextArea {
                    text: AutoUpdateChecker.releaseNotes || qsTranslate("main", "No release notes provided.")
                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    color: ui.text
                    background: Rectangle { radius: 10; color: ui.raised }
                }
            }
            Label {
                text: qsTranslate("main", "Opens the GitHub release page. Install using your usual method; Nix-managed installations should be updated through Nix.")
                color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                UiButton {
                    text: qsTranslate("main", "Check again")
                    enabled: AutoUpdateChecker.status !== "checking"
                    onClicked: AutoUpdateChecker.start()
                }
                Item { Layout.fillWidth: true }
                UiButton {
                    text: qsTranslate("main", "Open download page")
                    highlighted: true
                    enabled: AutoUpdateChecker.releaseUrl.length > 0
                    onClicked: Qt.openUrlExternally(AutoUpdateChecker.releaseUrl)
                }
            }
        }
    }
    NavigableDialog {
        id: trafficDetails; title: qsTranslate("main", "Session data")
        contentItem: ColumnLayout {
            spacing: 12
            Label { visible: trafficSummary.connected; text: qsTranslate("main", "Received: %1").arg(trafficSummary.amount(trafficSummary.received)); color: ui.text }
            Label { visible: trafficSummary.connected; text: qsTranslate("main", "Sent: %1").arg(trafficSummary.amount(trafficSummary.sent)); color: ui.text }
            Label { visible: trafficSummary.connected; text: qsTranslate("main", "Counts media, control and clipboard transfer bytes for this session, including temporary reconnects. Excludes IP/VPN overhead, TLS overhead for clipboard, discovery and host-side sharing traffic. This is not your carrier's bill."); color: ui.muted; font.pixelSize: ui.small; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            // Daily budget across every session on this computer.
            ColumnLayout {
                objectName: "trafficBudgetSection"
                visible: typeof trafficBudget !== "undefined" && Qt.platform.os !== "windows"
                Layout.fillWidth: true; spacing: 10
                Rectangle { Layout.fillWidth: true; height: 1; color: ui.line }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTranslate("main", "Daily data budget"); color: ui.text; Layout.fillWidth: true }
                    Switch {
                        objectName: "trafficBudgetSwitch"
                        checked: typeof trafficBudget !== "undefined" && trafficBudget.enabled
                        onToggled: trafficBudget.enabled = checked
                    }
                }
                RowLayout {
                    visible: typeof trafficBudget !== "undefined" && trafficBudget.enabled
                    Layout.fillWidth: true
                    Label { text: qsTranslate("main", "Limit per day"); color: ui.text; Layout.fillWidth: true }
                    SpinBox {
                        objectName: "trafficBudgetLimit"
                        from: 1; to: 2000; stepSize: 1; editable: true
                        value: typeof trafficBudget !== "undefined" ? Math.round(trafficBudget.limitGb * 2) : 10
                        textFromValue: function(value) { return (value / 2).toFixed(1) + " GB" }
                        valueFromText: function(text) { return Math.round(parseFloat(text) * 2) }
                        onValueModified: trafficBudget.limitGb = value / 2
                    }
                }
                Label {
                    visible: typeof trafficBudget !== "undefined" && trafficBudget.enabled
                    text: typeof trafficBudget === "undefined" ? "" : qsTranslate("main", "Today: %1 of %2 (%3%)")
                        .arg(trafficSummary.amount(trafficBudget.usedBytes)).arg(trafficBudget.limitGb.toFixed(1) + " GB")
                        .arg(Math.floor(trafficBudget.fraction * 100))
                    color: trafficSummary.budgetLevel >= 2 ? ui.danger : trafficSummary.budgetLevel === 1 ? ui.warning : ui.text
                }
                Rectangle {
                    objectName: "trafficBudgetBar"
                    visible: typeof trafficBudget !== "undefined" && trafficBudget.enabled
                    Layout.fillWidth: true; height: 8; radius: 4; color: ui.raised
                    Rectangle {
                        width: parent.width * Math.min(1, typeof trafficBudget !== "undefined" ? trafficBudget.fraction : 0)
                        height: parent.height; radius: 4
                        color: trafficSummary.budgetLevel >= 2 ? ui.danger : trafficSummary.budgetLevel === 1 ? ui.warning : ui.accent
                    }
                }
                RowLayout {
                    visible: typeof trafficBudget !== "undefined" && trafficBudget.enabled
                    Layout.fillWidth: true
                    Label { text: qsTranslate("main", "Counts every session on this computer and starts again at local midnight. At 100% data saver turns on once for the rest of the day."); color: ui.muted; font.pixelSize: ui.small; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    UiButton { objectName: "trafficBudgetReset"; text: qsTranslate("main", "Reset"); onClicked: trafficBudget.reset() }
                }
            }
        }
    }
    NavigableDialog {
        id: memoryDetails; objectName: "memoryDetails"; title: qsTranslate("main", "Local memory usage")
        contentItem: ColumnLayout {
            spacing: 12
            Label { text: qsTranslate("main", "Client: %1").arg(memorySummary.amount(memorySummary.usage.client)); color: ui.text }
            Label { text: qsTranslate("main", "Sharing host: %1").arg(memorySummary.amount(memorySummary.usage.host)); color: ui.text }
            Label { text: qsTranslate("main", "Helpers: %1").arg(memorySummary.amount(memorySummary.usage.helpers)); color: ui.text }
            Label { visible: !memorySummary.usage.complete; text: qsTranslate("main", "Some processes could not be sampled."); color: ui.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: qsTranslate("main", "Resident memory of this client and its immediate child processes, refreshed every 3 seconds while visible. Shared pages may be counted more than once. Excludes remote machines and some GPU memory. An increase alone does not indicate a leak."); color: ui.muted; font.pixelSize: ui.small; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
    }
}
