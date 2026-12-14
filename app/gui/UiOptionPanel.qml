import QtQuick 2.9
import QtQuick.Controls 2.5
import QtQuick.Controls.impl 2.12
import QtQuick.Layouts 1.3

// Silex-inspired concentric anchored option popover. Each entry in `model` is
// a string or `{label, detail?, short?, icon?, swatch?}`. Anchors beside
// `anchorItem` when provided (flipping above and clamping inside the window),
// and falls back to centring when unanchored.
NavigableDialog {
    id: options
    property var model: []
    property int currentIndex: -1
    // Optional explanation shown above the option list.
    property string note
    // Trigger control to anchor next to; null centres the popover in Overlay.
    property Item anchorItem: null
    // "auto" (leading for narrow buttons, trailing for wide rows), "leading", "trailing".
    property string anchorAlign: "auto"
    // Optional explicit width; 0 picks a compact popover width automatically.
    property real preferredWidth: 0
    signal chosen(int index)

    function choose(index) { close(); chosen(index) }
    function labelAt(index) { var o = model[index]; return o === undefined ? "" : typeof o === "string" ? o : (o.label || "") }
    function detailAt(index) { var o = model[index]; return o === undefined || typeof o === "string" ? "" : (o.detail || "") }
    function iconAt(index) { var o = model[index]; return o === undefined || typeof o === "string" ? "" : (o.icon || "") }
    function swatchAt(index) { var o = model[index]; return o === undefined || typeof o === "string" || o.swatch === undefined || o.swatch === null ? "" : o.swatch }

    readonly property bool hasDetails: {
        if (!model || !model.length) return false
        for (var i = 0; i < model.length; ++i) {
            var o = model[i]
            if (o && typeof o !== "string" && o.detail && o.detail.length > 0) return true
        }
        return false
    }

    // Snapshot of anchorItem geometry in Overlay coordinates while visible.
    property bool hasAnchorRect: false
    property real anchorLeft: 0
    property real anchorTop: 0
    property real anchorWidth: 0
    property real anchorHeight: 0
    function captureAnchor() {
        if (!anchorItem || !parent || !anchorItem.visible || anchorItem.width <= 0 || anchorItem.height <= 0) {
            hasAnchorRect = false
            return
        }
        var tl = anchorItem.mapToItem(parent, 0, 0)
        var br = anchorItem.mapToItem(parent, anchorItem.width, anchorItem.height)
        anchorLeft = Math.min(tl.x, br.x)
        anchorTop = Math.min(tl.y, br.y)
        anchorWidth = Math.abs(br.x - tl.x)
        anchorHeight = Math.abs(br.y - tl.y)
        hasAnchorRect = true
    }

    readonly property real targetWidth: preferredWidth > 0 ? preferredWidth : (hasDetails || note.length > 0 ? 332 : 268)
    readonly property real maxPopoverHeight: Math.min(440, Math.round((parent ? parent.height : 640) * 0.78))
    readonly property color hairlineColor: panelTheme.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0.15, 0.14, 0.13, 0.09)

    width: Math.min(targetWidth, Math.max(200, (parent ? parent.width : 360) - 24))
    height: Math.min(implicitHeight, maxPopoverHeight)
    padding: 0; topPadding: 0; bottomPadding: 0

    x: {
        var W = parent ? parent.width : width
        if (!hasAnchorRect) return Math.round((W - width) / 2)
        var margin = 10
        var minX = margin
        var maxX = Math.max(minX, W - margin - width)
        var rtl = Qt.application.layoutDirection === Qt.RightToLeft
        var rawX
        if (anchorAlign === "leading") {
            rawX = rtl ? (anchorLeft + anchorWidth - width) : anchorLeft
        } else if (anchorAlign === "trailing") {
            rawX = rtl ? anchorLeft : (anchorLeft + anchorWidth - width)
        } else if (anchorWidth > width * 0.75) {
            // Wide row anchor (Settings / DeviceSettings): align to trailing side.
            rawX = rtl ? (anchorLeft + 12) : (anchorLeft + anchorWidth - width - 12)
        } else if (anchorLeft + anchorWidth * 0.5 > W * 0.5) {
            rawX = anchorLeft + anchorWidth - width
        } else {
            rawX = anchorLeft
        }
        return Math.round(Math.max(minX, Math.min(maxX, rawX)))
    }

    y: {
        var H = parent ? parent.height : height
        if (!hasAnchorRect) return Math.round((H - height) / 2)
        var margin = 10
        var gap = 6
        var minY = margin
        var maxY = Math.max(minY, H - margin - height)
        var belowY = anchorTop + anchorHeight + gap
        var aboveY = anchorTop - gap - height
        if (belowY + height <= H - margin) return Math.round(Math.max(minY, belowY))
        if (aboveY >= minY) return Math.round(Math.min(maxY, aboveY))
        var spaceBelow = (H - margin) - belowY
        var spaceAbove = (anchorTop - gap) - minY
        return Math.round(spaceBelow >= spaceAbove
            ? Math.min(maxY, Math.max(minY, belowY))
            : Math.max(minY, Math.min(maxY, aboveY)))
    }

    Connections {
        target: options.parent
        function onWidthChanged() { if (options.visible) options.captureAnchor() }
        function onHeightChanged() { if (options.visible) options.captureAnchor() }
    }

    Overlay.modal: Rectangle {
        color: options.hasAnchorRect
            ? Qt.rgba(0, 0, 0, options.panelTheme.dark ? 0.18 : 0.06)
            : options.panelTheme.scrim
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 110; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 110; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 80; easing.type: Easing.InCubic }
            NumberAnimation { property: "scale"; from: 1.0; to: 0.97; duration: 80; easing.type: Easing.InCubic }
        }
    }

    // Elevated opaque popover card (14px outer radius, crisp 1px rim, 3-layer soft shadow).
    // Keep Rectangle as root so Material Dialog's internal background.radius binding stays valid.
    background: Rectangle {
        radius: 14
        color: options.panelTheme.dark
            ? options.panelTheme.mix(options.panelTheme.surface, options.panelTheme.raised, 0.45)
            : options.panelTheme.surface
        border.width: 1
        border.color: options.panelTheme.dark
            ? Qt.rgba(1, 1, 1, 0.16)
            : Qt.rgba(0.15, 0.14, 0.13, 0.13)
        Repeater {
            model: [3, 2, 1]
            Rectangle {
                z: -1
                readonly property real spread: modelData * 2.6
                x: -spread + 0.5
                y: -spread + modelData * 1.6 + 1
                width: parent.width + spread * 2 - 1
                height: parent.height + spread * 2 - 1
                radius: 14 + spread * 0.45
                color: Qt.rgba(0, 0, 0, (options.panelTheme.dark ? 0.36 : 0.09) / modelData)
            }
        }
    }

    // Compact popover title bar + hairline divider.
    header: Item {
        visible: options.title.length > 0
        implicitHeight: visible ? 38 : 0
        Label {
            anchors.left: parent.left; anchors.leftMargin: 14
            anchors.right: optionCloseButton.visible ? optionCloseButton.left : parent.right; anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            text: options.title; textFormat: Text.PlainText
            color: options.panelTheme.text; font.pixelSize: 13; font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        UiIconButton {
            id: optionCloseButton
            objectName: "panelClose"
            visible: options.showClose
            implicitWidth: 26; implicitHeight: 26; iconSize: 14
            anchors.right: parent.right; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            source: "qrc:/res/ui/close.svg"
            Accessible.name: qsTranslate("NavigableDialog", "Close")
            onClicked: options.reject()
        }
        Rectangle {
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            height: 1; color: options.hairlineColor
        }
    }

    onAboutToShow: {
        captureAnchor()
    }

    onOpened: {
        captureAnchor()
        list.currentIndex = Math.max(0, currentIndex)
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
        list.forceActiveFocus()
    }

    contentItem: ColumnLayout {
        spacing: 0
        ColumnLayout {
            visible: options.note.length > 0
            Layout.fillWidth: true
            spacing: 0
            Label {
                text: options.note; textFormat: Text.PlainText
                color: options.panelTheme.muted; font.pixelSize: options.panelTheme.small; wrapMode: Text.WordWrap
                leftPadding: 14; rightPadding: 14; topPadding: 9; bottomPadding: 9
                Layout.fillWidth: true
            }
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 1
                color: options.hairlineColor
            }
        }
        ListView {
            id: list
            objectName: "optionList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 8
            implicitHeight: contentHeight
            spacing: 4
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: options.model.length
            keyNavigationEnabled: true
            activeFocusOnTab: true
            Keys.onReturnPressed: if (currentIndex >= 0) options.choose(currentIndex)
            Keys.onEnterPressed: if (currentIndex >= 0) options.choose(currentIndex)
            ScrollIndicator.vertical: ScrollIndicator {}
            delegate: ItemDelegate {
                id: option
                objectName: "option" + index
                width: list.width
                readonly property bool current: index === options.currentIndex
                readonly property bool focused: list.activeFocus && index === list.currentIndex
                readonly property string detailText: options.detailAt(index)
                readonly property string iconUrl: options.iconAt(index)
                readonly property var swatchValue: options.swatchAt(index)
                readonly property bool hasSwatch: swatchValue !== "" && swatchValue !== undefined && swatchValue !== null
                leftPadding: 10; rightPadding: 10
                topPadding: detailText.length > 0 ? 8 : 7
                bottomPadding: detailText.length > 0 ? 8 : 7
                hoverEnabled: true
                Accessible.name: options.labelAt(index)
                Accessible.role: Accessible.RadioButton
                Accessible.checked: current
                onClicked: options.choose(index)
                background: Rectangle {
                    // Concentric 8px pill inside 14px card + 8px body padding.
                    radius: 8
                    color: option.current
                        ? Qt.rgba(options.panelTheme.accent.r, options.panelTheme.accent.g, options.panelTheme.accent.b,
                                  options.panelTheme.dark ? (option.down || option.hovered ? 0.26 : 0.20)
                                                          : (option.down || option.hovered ? 0.18 : 0.13))
                        : (option.down || option.hovered)
                            ? Qt.rgba(options.panelTheme.text.r, options.panelTheme.text.g, options.panelTheme.text.b,
                                      options.panelTheme.dark ? 0.09 : 0.06)
                            : option.focused
                                ? Qt.rgba(options.panelTheme.text.r, options.panelTheme.text.g, options.panelTheme.text.b,
                                          options.panelTheme.dark ? 0.06 : 0.04)
                                : "transparent"
                    border.width: option.current ? 1 : (option.focused ? 1 : 0)
                    border.color: option.current
                        ? Qt.rgba(options.panelTheme.accent.r, options.panelTheme.accent.g, options.panelTheme.accent.b,
                                  options.panelTheme.dark ? 0.85 : 0.80)
                        : Qt.rgba(options.panelTheme.accent.r, options.panelTheme.accent.g, options.panelTheme.accent.b, 0.55)
                }
                contentItem: RowLayout {
                    spacing: 9
                    Rectangle {
                        visible: option.hasSwatch
                        Layout.preferredWidth: 12; Layout.preferredHeight: 12
                        Layout.alignment: Qt.AlignVCenter
                        radius: 6
                        color: option.hasSwatch ? option.swatchValue : "transparent"
                        border.width: 1
                        border.color: options.panelTheme.dark ? Qt.rgba(1, 1, 1, 0.26) : Qt.rgba(0, 0, 0, 0.22)
                    }
                    IconImage {
                        visible: !option.hasSwatch && option.iconUrl.length > 0
                        source: visible ? option.iconUrl : ""
                        color: option.current ? options.panelTheme.accent : options.panelTheme.muted
                        sourceSize.width: 16; sourceSize.height: 16
                        Layout.preferredWidth: 16; Layout.preferredHeight: 16
                        Layout.alignment: option.detailText.length > 0 ? Qt.AlignTop : Qt.AlignVCenter
                        Layout.topMargin: option.detailText.length > 0 ? 2 : 0
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 2
                        Label {
                            text: options.labelAt(index); textFormat: Text.PlainText
                            color: options.panelTheme.text
                            font.pixelSize: 13
                            font.weight: option.current ? Font.DemiBold : Font.Medium
                            wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                        Label {
                            visible: text.length > 0
                            text: option.detailText; textFormat: Text.PlainText
                            color: options.panelTheme.muted; font.pixelSize: options.panelTheme.small
                            wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                    }
                    IconImage {
                        source: "qrc:/res/ui/check.svg"; color: options.panelTheme.accent
                        opacity: option.current ? 1 : 0
                        sourceSize.width: 14; sourceSize.height: 14
                        Layout.preferredWidth: 14; Layout.preferredHeight: 14
                        Layout.alignment: Qt.AlignVCenter
                    }
                }
            }
        }
    }
}
