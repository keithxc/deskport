import QtQuick 2.9
import QtQuick.Controls 2.5

import SdlGamepadKeyNavigation 1.0
import SystemProperties 1.0

// https://stackoverflow.com/questions/45029968/how-do-i-set-the-combobox-width-to-fit-the-largest-item
ComboBox {
    id: comboBox
    property int textWidth
    property int desiredWidth : leftPadding + textWidth + indicator.width + rightPadding
    property int maximumWidth : parent.width

    implicitWidth: desiredWidth < maximumWidth ? desiredWidth : maximumWidth

    TextMetrics {
        id: popupMetrics
    }

    TextMetrics {
        id: textMetrics
    }

    function recalculateWidth() {
        textMetrics.font = font
        popupMetrics.font = popup.font
        textWidth = 0
        for (var i = 0; i < count; i++){
            textMetrics.text = textAt(i)
            popupMetrics.text = textAt(i)
            textWidth = Math.max(textMetrics.width, textWidth)
            textWidth = Math.max(popupMetrics.width, textWidth)
        }
    }

    // We call this every time the options change (and init)
    // so we can adjust the combo box width here too
    onActivated: recalculateWidth()

    // Silex-inspired concentric anchored popover for legacy combo boxes.
    popup: Popup {
        id: comboPopup
        parent: Overlay.overlay
        modal: true
        property bool hasAnchorRect: false
        property real anchorLeft: 0
        property real anchorTop: 0
        property real anchorWidth: 0
        property real anchorHeight: 0
        function captureAnchor() {
            if (!parent || !comboBox.visible || comboBox.width <= 0 || comboBox.height <= 0) {
                hasAnchorRect = false
                return
            }
            var tl = comboBox.mapToItem(parent, 0, 0)
            var br = comboBox.mapToItem(parent, comboBox.width, comboBox.height)
            anchorLeft = Math.min(tl.x, br.x)
            anchorTop = Math.min(tl.y, br.y)
            anchorWidth = Math.abs(br.x - tl.x)
            anchorHeight = Math.abs(br.y - tl.y)
            hasAnchorRect = true
        }
        width: Math.min(Math.max(240, comboBox.width), Math.max(200, (parent ? parent.width : 360) - 24))
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, Math.min(380, Math.round((parent ? parent.height : 640) * 0.72)))
        x: {
            var W = parent ? parent.width : width
            if (!hasAnchorRect) return Math.round((W - width) / 2)
            var rtl = Qt.application.layoutDirection === Qt.RightToLeft
            var rawX = rtl ? (anchorLeft + anchorWidth - width) : anchorLeft
            return Math.round(Math.max(10, Math.min(Math.max(10, W - 10 - width), rawX)))
        }
        y: {
            var H = parent ? parent.height : height
            if (!hasAnchorRect) return Math.round((H - height) / 2)
            var belowY = anchorTop + anchorHeight + 6
            var aboveY = anchorTop - 6 - height
            if (belowY + height <= H - 10) return Math.round(Math.max(10, belowY))
            if (aboveY >= 10) return Math.round(Math.min(Math.max(10, H - 10 - height), aboveY))
            return Math.round(Math.max(10, Math.min(Math.max(10, H - 10 - height), belowY)))
        }
        padding: 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        Overlay.modal: Rectangle {
            color: typeof ui !== "undefined"
                ? Qt.rgba(0, 0, 0, ui.dark ? 0.18 : 0.06)
                : Qt.rgba(0, 0, 0, 0.12)
        }
        background: Rectangle {
            radius: 14
            color: typeof ui !== "undefined"
                ? (ui.dark ? ui.mix(ui.surface, ui.raised, 0.45) : ui.surface)
                : "white"
            border.width: 1
            border.color: typeof ui !== "undefined" && ui.dark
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
                    color: Qt.rgba(0, 0, 0, (typeof ui !== "undefined" && ui.dark ? 0.36 : 0.09) / modelData)
                }
            }
        }
        contentItem: ListView {
            clip: true
            spacing: 2
            implicitHeight: contentHeight
            boundsBehavior: Flickable.StopAtBounds
            model: comboBox.popup.visible ? comboBox.delegateModel : null
            currentIndex: comboBox.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        // Switch to normal navigation for combo boxes
        onAboutToShow: {
            captureAnchor()
            SdlGamepadKeyNavigation.setUiNavMode(false)
        }
        onAboutToHide: SdlGamepadKeyNavigation.setUiNavMode(true)
    }
}
