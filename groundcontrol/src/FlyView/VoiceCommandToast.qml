import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

Item {
    id: root

    readonly property var _voiceManager: QGroundControl.voiceCommandManager

    property string _message: ""
    property bool _isWarning: false
    property bool _active: false
    property int _displayDurationMs: 3200
    property real _progress: 1.0
    property real _slideOffset: -12

    readonly property color _accentColor: _isWarning ? qgcPal.colorRed : qgcPal.colorGreen

    anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
    anchors.top: parent ? parent.top : undefined
    anchors.topMargin: ScreenTools.defaultFontPixelHeight * 1.25
    z: QGroundControl.zOrderTopMost
    width: Math.min(parent ? parent.width - ScreenTools.defaultFontPixelWidth * 4 : ScreenTools.defaultFontPixelWidth * 44,
                    Math.max(ScreenTools.defaultFontPixelWidth * 20,
                             toastLabel.implicitWidth + ScreenTools.defaultFontPixelWidth * 7.5))
    height: toastCard.height
    visible: _active

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    function showToast(message, isWarning) {
        if (!message || message.length === 0) {
            return
        }
        lifecycleAnim.stop()
        dismissAnim.stop()

        _message = message
        _isWarning = isWarning
        _displayDurationMs = isWarning ? 4500 : 3200
        _progress = 1.0
        opacity = 0.0
        _slideOffset = -12
        _active = true
        lifecycleAnim.restart()
    }

    function dismiss() {
        if (!_active || dismissAnim.running) {
            return
        }
        lifecycleAnim.stop()
        dismissAnim.restart()
    }

    SequentialAnimation {
        id: lifecycleAnim

        ParallelAnimation {
            NumberAnimation {
                target: root
                property: "opacity"
                to: 1.0
                duration: 180
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: root
                property: "_slideOffset"
                to: 0
                duration: 180
                easing.type: Easing.OutCubic
            }
        }

        NumberAnimation {
            target: root
            property: "_progress"
            from: 1.0
            to: 0.0
            duration: root._displayDurationMs
            easing.type: Easing.Linear
        }

        ParallelAnimation {
            NumberAnimation {
                target: root
                property: "opacity"
                to: 0.0
                duration: 200
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                target: root
                property: "_slideOffset"
                to: -10
                duration: 200
                easing.type: Easing.InCubic
            }
        }

        ScriptAction {
            script: root._active = false
        }
    }

    SequentialAnimation {
        id: dismissAnim

        ParallelAnimation {
            NumberAnimation {
                target: root
                property: "opacity"
                to: 0.0
                duration: 140
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                target: root
                property: "_slideOffset"
                to: -10
                duration: 140
                easing.type: Easing.InCubic
            }
        }

        ScriptAction {
            script: root._active = false
        }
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

    // Soft drop shadow
    Rectangle {
        x: toastCard.x
        y: toastCard.y + 2
        width: toastCard.width
        height: toastCard.height
        radius: toastCard.radius
        color: Qt.rgba(0, 0, 0, 0.28)
    }

    Rectangle {
        id: toastCard

        y: root._slideOffset
        width: parent.width
        height: toastRow.implicitHeight + ScreenTools.defaultFontPixelHeight * 1.15
        radius: ScreenTools.voiceUavTheme ? ScreenTools.panelRadius : ScreenTools.defaultFontPixelWidth * 0.7
        color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.94)
        border.color: Qt.rgba(root._accentColor.r, root._accentColor.g, root._accentColor.b, 0.48)
        border.width: 1
        clip: true

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: root.dismiss()
        }

        RowLayout {
            id: toastRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 0.9
            anchors.rightMargin: ScreenTools.defaultFontPixelWidth * 0.75
            spacing: ScreenTools.defaultFontPixelWidth * 0.75

            // Status icon badge
            Rectangle {
                implicitWidth: ScreenTools.defaultFontPixelHeight * 1.65
                implicitHeight: implicitWidth
                radius: implicitWidth / 2
                color: Qt.rgba(root._accentColor.r, root._accentColor.g, root._accentColor.b, 0.18)

                QGCColoredImage {
                    anchors.centerIn: parent
                    width: parent.width * 0.56
                    height: width
                    source: root._isWarning
                            ? "qrc:/InstrumentValueIcons/exclamation-solid.svg"
                            : "qrc:/InstrumentValueIcons/checkmark.svg"
                    color: root._accentColor
                    sourceSize.width: width
                    sourceSize.height: height
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                    smooth: true
                }
            }

            QGCLabel {
                id: toastLabel
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root._message
                wrapMode: Text.Wrap
                color: qgcPal.text
                font.weight: Font.Medium
            }

            // Manual dismiss button
            Rectangle {
                implicitWidth: ScreenTools.defaultFontPixelHeight * 1.45
                implicitHeight: implicitWidth
                radius: implicitWidth / 2
                color: closeMouse.containsMouse
                       ? Qt.rgba(qgcPal.text.r, qgcPal.text.g, qgcPal.text.b, 0.14)
                       : "transparent"

                QGCColoredImage {
                    anchors.centerIn: parent
                    width: parent.width * 0.52
                    height: width
                    source: "qrc:/InstrumentValueIcons/close.svg"
                    color: closeMouse.containsMouse ? qgcPal.text : qgcPal.colorGrey
                    sourceSize.width: width
                    sourceSize.height: height
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                    smooth: true
                }

                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.dismiss()
                }
            }
        }

        // Auto-dismiss countdown progress bar
        Rectangle {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            height: 2.5
            width: parent.width * root._progress
            color: root._accentColor
            opacity: 0.85
        }
    }
}
