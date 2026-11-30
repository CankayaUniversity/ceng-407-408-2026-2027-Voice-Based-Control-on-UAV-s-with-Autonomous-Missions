import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

Item {
    id: root

    readonly property var _voiceManager: QGroundControl.voiceCommandManager

    property string _message: ""
    property bool _isWarning: false
    property bool _shown: false

    anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
    anchors.top: parent ? parent.top : undefined
    anchors.topMargin: ScreenTools.defaultFontPixelHeight * 4
    z: QGroundControl.zOrderTopMost
    width: Math.min(parent ? parent.width - ScreenTools.defaultFontPixelWidth * 4 : ScreenTools.defaultFontPixelWidth * 48,
                    Math.max(ScreenTools.defaultFontPixelWidth * 24,
                             toastLabel.implicitWidth + ScreenTools.defaultFontPixelWidth * 3.5))
    height: toastCard.height
    visible: opacity > 0
    opacity: _shown ? 1.0 : 0.0

    Behavior on opacity {
        NumberAnimation { duration: 180 }
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    function showToast(message, isWarning) {
        if (!message || message.length === 0) {
            return
        }
        _message = message
        _isWarning = isWarning
        _shown = true
        hideTimer.interval = isWarning ? 5000 : 4000
        hideTimer.restart()
    }

    Connections {
        target: root._voiceManager

        function onVoiceCommandWarning(message) {
            root.showToast(message, true)
        }

        function onVoiceCommandNotification(message) {
            root.showToast(message, false)
        }
    }

    Timer {
        id: hideTimer
        repeat: false
        onTriggered: root._shown = false
    }

    Rectangle {
        id: toastCard

        readonly property color accentColor: root._isWarning ? qgcPal.colorRed : qgcPal.colorGreen

        width: parent.width
        height: toastRow.implicitHeight + ScreenTools.defaultFontPixelHeight * 1.1
        radius: ScreenTools.defaultFontPixelWidth * 0.45
        color: qgcPal.windowShade
        border.color: accentColor
        border.width: 1.5
        clip: true

        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: ScreenTools.defaultFontPixelWidth * 0.45
            color: toastCard.accentColor
        }

        RowLayout {
            id: toastRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 1.2
            anchors.rightMargin: ScreenTools.defaultFontPixelWidth * 1.0
            spacing: ScreenTools.defaultFontPixelWidth * 0.75

            QGCLabel {
                id: toastLabel
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root._message
                wrapMode: Text.Wrap
                color: qgcPal.text
                font.bold: true
            }
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                hideTimer.stop()
                root._shown = false
            }
        }
    }
}
