import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3

import ComputerModel 1.0

NavigableDialog {
    id: folderDialog
    objectName: "groupFolderDialog"
    title: (pcGrid.layoutRevision, computerModel.groupName(groupId))
    height: Math.min(maximumHeight, 440)
    padding: 0; topPadding: 0; bottomPadding: 0
    property bool editing: false
    property string groupId: ""
    function openGroup(id) {
        groupId = id
        folderModel.currentGroup = id
        editing = pcGrid.arranging
        open()
    }
    onClosed: {
        editing = false
        folderModel.currentGroup = ""
        computerModel.refreshFavorites()
        pcGrid.refreshLayout()
    }
    header: Item {
        implicitHeight: 58
        Label {
            anchors.left: parent.left; anchors.leftMargin: 20
            anchors.right: folderEdit.left; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: folderDialog.title; textFormat: Text.PlainText
            color: ui.text; font.pixelSize: 18; font.weight: Font.DemiBold; elide: Text.ElideRight
        }
        UiIconButton {
            id: folderEdit
            objectName: "editGroupFolder"
            anchors.right: folderClose.left; anchors.verticalCenter: parent.verticalCenter
            source: folderDialog.editing ? "qrc:/res/done.svg" : "qrc:/res/edit-square.svg"
            iconColor: folderDialog.editing ? ui.accent : ui.text
            Accessible.name: folderDialog.editing ? qsTranslate("PcView", "Finish editing") : qsTranslate("PcView", "Edit")
            ToolTip.visible: hovered; ToolTip.text: Accessible.name
            onClicked: folderDialog.editing = !folderDialog.editing
        }
        UiIconButton {
            id: folderClose
            objectName: "panelClose"
            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
            source: "qrc:/res/ui/close.svg"
            Accessible.name: qsTranslate("NavigableDialog", "Close")
            onClicked: folderDialog.close()
        }
    }
    contentItem: Item {
        id: folderPanel
        implicitHeight: 360
        Label {
            visible: folderDialog.editing
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            leftPadding: 20; rightPadding: 20
            text: qsTranslate("PcView", "Drag devices to change their order, or out of this panel to leave the group.")
            color: ui.muted; font.pixelSize: ui.small; wrapMode: Text.WordWrap
        }
        GridView {
            id: folderGrid
            objectName: "groupFolderGrid"
            anchors.fill: parent; anchors.margins: 16; anchors.topMargin: folderDialog.editing ? 40 : 4
            clip: true
            model: folderModel
            cellWidth: width / Math.max(1, Math.floor(width / 130)); cellHeight: cellWidth
            move: Transition { NumberAnimation { properties: "x,y"; duration: 150; easing.type: Easing.OutQuad } }
            displaced: Transition { NumberAnimation { properties: "x,y"; duration: 150; easing.type: Easing.OutQuad } }
            delegate: ItemDelegate {
                id: folderItem
                objectName: "folderDevice-" + model.hostId
                width: folderGrid.cellWidth - 10; height: folderGrid.cellHeight - 10
                padding: 8
                readonly property color statusColor: model.online ? ui.online : model.statusUnknown ? ui.checking : ui.offline
                readonly property bool washed: model.online || model.statusUnknown
                background: Rectangle {
                    radius: 16
                    color: folderItem.washed ? ui.mix(ui.surface, folderItem.statusColor, folderItem.hovered || folderDrag.pressed ? 0.16 : 0.09) : folderItem.hovered || folderDrag.pressed ? ui.raised : ui.surface
                    border.color: folderDrag.pressed ? ui.accent : folderItem.washed ? ui.mix(ui.surface, folderItem.statusColor, 0.26) : ui.line
                    border.width: folderDrag.pressed ? 2 : 1
                    Rectangle { x: 10; y: 10; width: 8; height: 8; radius: 4; color: folderItem.statusColor }
                }
                Accessible.name: model.name + " · " + (model.online ? qsTranslate("PcView", "Online") : model.statusUnknown ? qsTranslate("PcView", "Checking…") : qsTranslate("PcView", "Offline"))
                contentItem: Column {
                    spacing: 7
                    Item { width: 1; height: 4 }
                    Image { anchors.horizontalCenter: parent.horizontalCenter; width: 52; height: 52; sourceSize.width: 144; sourceSize.height: 144; source: "qrc:/res/os/" + folderDevicePanel.osKeyFor(model.operatingSystem) + ".svg"; fillMode: Image.PreserveAspectFit }
                    Label { width: parent.width; text: model.name; textFormat: Text.PlainText; color: ui.text; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; font.pixelSize: 13; font.weight: Font.DemiBold }
                    Label { width: parent.width; text: model.operatingSystem || qsTranslate("PcView", "Computer"); textFormat: Text.PlainText; color: ui.muted; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; font.pixelSize: 11 }
                }
                SequentialAnimation on rotation {
                    running: folderDialog.editing && !folderDrag.pressed
                    loops: Animation.Infinite
                    NumberAnimation { to: -0.7; duration: 130 }
                    NumberAnimation { to: 0.7; duration: 130 }
                }
                DevicePanel {
                    id: folderDevicePanel
                    objectName: "folderDevicePanel-" + model.hostId
                    hostId: model.hostId; deviceName: model.name
                    alias: model.alias || ""; reportedName: model.reportedName || ""
                    operatingSystem: model.operatingSystem; address: model.address; details: model.details
                    online: model.online; paired: model.paired; unknown: model.statusUnknown
                    activeSession: pcGrid.connected(model.hostId)
                    sessionState: pcGrid.stateFor(model.hostId)
                    sessionError: pcGrid.errorFor(model.hostId)
                    bound: pcGrid.savedPeer(model.hostId) !== null
                    canChangeAddress: typeof peerManager !== "undefined" && !peerManager.busy
                    inGroup: true
                    onSettingsRequested: deviceSettingsDialog.openFor(model.hostId, model.name)
                    onChangeAddressRequested: peerEditor.edit(pcGrid.savedPeer(model.hostId))
                    onAliasRequested: pcGrid.openAlias(folderModel, index, model.reportedName || model.name, model.alias)
                    onPairRequested: pcGrid.pairWithPin(folderModel, index)
                    onRemoveRequested: pcGrid.confirmRemove(folderModel, index, model.name)
                    onMoveOutRequested: { folderModel.moveOutOfGroup(index); computerModel.refreshFavorites(); pcGrid.refreshLayout() }
                    onReconnectRequested: pcGrid.reconnectDevice(model.hostId)
                    onFullscreenRequested: pcGrid.fullscreenDevice(model.hostId)
                    onDisconnectRequested: pcGrid.disconnectDevice(model.hostId)
                }
                MouseArea {
                    id: folderDrag
                    anchors.fill: parent
                    preventStealing: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: folderDialog.editing ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.PointingHandCursor
                    onPositionChanged: function(mouse) {
                        if (!pressed || !folderDialog.editing) return
                        var point = mapToItem(folderGrid.contentItem, mouse.x, mouse.y)
                        var target = folderGrid.indexAt(point.x, point.y)
                        if (target >= 0 && target !== index) folderModel.moveComputer(index, target)
                    }
                    onReleased: function(mouse) {
                        if (mouse.button === Qt.RightButton) {
                            if (!folderDialog.editing) folderDevicePanel.open()
                            return
                        }
                        if (!folderDialog.editing) {
                            if (model.isGroup || model.isAdd) return
                            var row = {hostId: model.hostId, name: model.name, online: model.online, paired: model.paired,
                                       serverSupported: model.serverSupported, sourceIndex: model.sourceIndex, hostAddress: model.hostAddress}
                            if (!model.online && !pcGrid.connected(model.hostId) && pcGrid.stateFor(model.hostId) !== "starting") { folderDevicePanel.open(); return }
                            folderDialog.close()
                            pcGrid.activate(row)
                            return
                        }
                        var point = mapToItem(folderPanel, mouse.x, mouse.y)
                        if (point.x < 0 || point.y < 0 || point.x > folderPanel.width || point.y > folderPanel.height) {
                            folderModel.moveOutOfGroup(index)
                            computerModel.refreshFavorites()
                            pcGrid.refreshLayout()
                        }
                    }
                }
            }
            Label { anchors.centerIn: parent; visible: folderGrid.count === 0; text: qsTranslate("PcView", "This group is empty."); color: ui.muted }
        }
    }
}
