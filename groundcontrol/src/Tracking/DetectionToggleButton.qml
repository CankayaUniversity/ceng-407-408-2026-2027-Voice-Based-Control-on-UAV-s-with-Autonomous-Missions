import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Switches object detection on and off, and explains why it cannot run.
Item {
    id: root

    readonly property bool _isOn: DetectionController.state === DetectionController.On
    readonly property bool _isLoading: DetectionController.state === DetectionController.Loading
    readonly property bool _hasError: DetectionController.state === DetectionController.Error
    readonly property bool _hasPicture: QGroundControl.videoManager.decoding

    readonly property color _accentColor: _hasError ? qgcPal.colorRed
                                                    : (_isLoading ? qgcPal.colorBlue : qgcPal.buttonHighlight)
    readonly property string _statusText: {
        if (_hasError) {
            return qsTr("Error")
        }
        if (_isLoading) {
            return qsTr("Loading")
        }
        if (_isOn) {
            return _hasPicture ? qsTr("On") : qsTr("No video")
        }
        return qsTr("Off")
    }

    width: card.width
    height: card.height
    // hasVideo does not signal changes of the streamEnabled setting it depends on.
    visible: QGroundControl.settingsManager.videoSettings.streamEnabled.rawValue
             && QGroundControl.videoManager.hasVideo && !QGroundControl.videoManager.isUvc

    function _toggle() {
        if (_isOn || _isLoading) {
            DetectionController.stop()
        } else {
            DetectionController.start()
        }
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    // Soft drop shadow matching the Task List
    Rectangle {
        x: card.x
        y: card.y + 2
        width: card.width
        height: card.height
        radius: card.radius
        color: Qt.rgba(0, 0, 0, 0.24)
    }

    Rectangle {
        id: card

        readonly property real _headerHeight: Math.max(ScreenTools.defaultFontPixelHeight * 2.35,
                                                       ScreenTools.minTouchPixels * 0.8)

        width: root._hasError ? ScreenTools.defaultFontPixelWidth * 40
                              : headerRow.implicitWidth + ScreenTools.defaultFontPixelWidth * 2.6
        height: _headerHeight + (root._hasError ? errorRow.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.75 : 0)
        radius: ScreenTools.defaultFontPixelWidth / 2
        color: headerMouse.containsMouse && !root._hasError ? qgcPal.toolStripHoverColor : qgcPal.windowTransparent
        border.width: 1
        border.color: DetectionController.state === DetectionController.Off
                      ? Qt.rgba(qgcPal.text.r, qgcPal.text.g, qgcPal.text.b, 0.16)
                      : root._accentColor
        clip: true

        Behavior on width {
            NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
        }

        Behavior on height {
            NumberAnimation { duration: 240; easing.type: Easing.OutCubic }
        }

        Behavior on color {
            ColorAnimation { duration: 150 }
        }

        Behavior on border.color {
            ColorAnimation { duration: 180 }
        }

        DeadMouseArea {
            anchors.fill: parent
        }

        Rectangle {
            anchors.fill: headerMouse
            color: qgcPal.toolStripHoverColor
            opacity: root._hasError && headerMouse.containsMouse ? 0.45 : 0.0

            Behavior on opacity {
                NumberAnimation { duration: 130 }
            }
        }

        MouseArea {
            id: headerMouse
            objectName: "detectionToggleButton"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: card._headerHeight
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root._toggle()

            // The attached ToolTip would keep its old text when the state changes while it is about to open.
            ToolTip {
                y: parent.height + ScreenTools.defaultFontPixelHeight * 0.25
                visible: headerMouse.containsMouse && !root._hasError
                delay: 500
                text: root._isOn || root._isLoading ? qsTr("Stop detecting objects")
                                                    : qsTr("Detect objects in the live video")
            }
        }

        RowLayout {
            id: headerRow
            anchors.left: parent.left
            anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 1.3
            anchors.verticalCenter: headerMouse.verticalCenter
            spacing: ScreenTools.defaultFontPixelWidth * 0.8

            QGCColoredImage {
                implicitWidth: ScreenTools.defaultFontPixelHeight * 1.2
                implicitHeight: implicitWidth
                sourceSize.height: height
                source: "qrc:/InstrumentValueIcons/view-show.svg"
                color: root._isOn ? qgcPal.buttonHighlight : qgcPal.text
                fillMode: Image.PreserveAspectFit
                mipmap: true
            }

            QGCLabel {
                text: qsTr("Detect")
                font.bold: true
                color: qgcPal.text
            }

            // Status badge matching the counter of the Task List
            Rectangle {
                readonly property color _baseColor: DetectionController.state === DetectionController.Off
                                                    ? qgcPal.text : root._accentColor

                radius: ScreenTools.defaultFontPixelWidth * 0.35
                color: Qt.rgba(_baseColor.r, _baseColor.g, _baseColor.b, 0.16)
                border.color: Qt.rgba(_baseColor.r, _baseColor.g, _baseColor.b, 0.55)
                border.width: 1
                implicitWidth: statusRow.implicitWidth + ScreenTools.defaultFontPixelWidth * 1.1
                implicitHeight: statusRow.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.25

                RowLayout {
                    id: statusRow
                    anchors.centerIn: parent
                    spacing: ScreenTools.defaultFontPixelWidth * 0.4

                    QGCColoredImage {
                        implicitWidth: ScreenTools.defaultFontPixelHeight * 0.75
                        implicitHeight: implicitWidth
                        sourceSize.height: height
                        source: "qrc:/InstrumentValueIcons/refresh.svg"
                        color: qgcPal.text
                        fillMode: Image.PreserveAspectFit
                        mipmap: true
                        visible: root._isLoading

                        RotationAnimation on rotation {
                            from: 0
                            to: 360
                            duration: 900
                            loops: Animation.Infinite
                            running: root._isLoading && root.visible
                        }
                    }

                    QGCLabel {
                        objectName: "detectionStatus"
                        text: root._statusText
                        font.pointSize: ScreenTools.smallFontPointSize
                        font.bold: true
                        color: qgcPal.text
                    }
                }
            }
        }

        RowLayout {
            id: errorRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: headerMouse.bottom
            anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 1.3
            anchors.rightMargin: ScreenTools.defaultFontPixelWidth * 0.8
            spacing: ScreenTools.defaultFontPixelWidth * 0.8
            visible: root._hasError

            QGCColoredImage {
                Layout.alignment: Qt.AlignTop
                implicitWidth: ScreenTools.defaultFontPixelHeight
                implicitHeight: implicitWidth
                sourceSize.height: height
                source: "qrc:/InstrumentValueIcons/exclamation-solid.svg"
                color: qgcPal.colorRed
                fillMode: Image.PreserveAspectFit
                mipmap: true
            }

            QGCLabel {
                objectName: "detectionError"
                Layout.fillWidth: true
                text: DetectionController.errorText
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: qgcPal.text
            }

            QGCColoredImage {
                Layout.alignment: Qt.AlignTop
                implicitWidth: ScreenTools.defaultFontPixelHeight * 0.9
                implicitHeight: implicitWidth
                sourceSize.height: height
                source: "qrc:/InstrumentValueIcons/close.svg"
                color: closeMouse.containsMouse ? qgcPal.text : qgcPal.colorGrey
                fillMode: Image.PreserveAspectFit
                mipmap: true

                MouseArea {
                    id: closeMouse
                    objectName: "detectionDismissButton"
                    anchors.fill: parent
                    anchors.margins: -ScreenTools.defaultFontPixelWidth * 0.75
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: DetectionController.stop()
                }
            }
        }
    }
}
