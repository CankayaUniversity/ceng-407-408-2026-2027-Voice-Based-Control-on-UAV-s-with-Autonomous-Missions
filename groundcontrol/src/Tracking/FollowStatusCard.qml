import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Shows on every page that the vehicle is following an object, and lets the operator stop it.
Item {
    id: root

    readonly property var _follower: DetectionController.follower
    readonly property bool _isWaiting: _follower.state === TargetFollower.TargetLost
    readonly property var _units: QGroundControl.unitsConversion
    readonly property color _accentColor: {
        if (_isWaiting || _follower.endedByProblem || _follower.movingBackward) {
            return qgcPal.colorOrange
        }
        return _follower.active ? qgcPal.colorBlue : qgcPal.colorGrey
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    Connections {
        target: root._follower

        function onStateChanged() {
            if (root._follower.active) {
                endTimer.stop()
            } else {
                endTimer.restart()
            }
        }
    }

    Connections {
        target: root.Window.window

        function onClosing() {
            root._follower.prepareToClose()
        }
    }

    // Shows for some seconds why it has ended
    Timer {
        id: endTimer
        interval: 6000
    }

    Popup {
        id: popup
        parent: Overlay.overlay
        x: Math.round((parent.width - width) / 2)
        // Below the messages of voice commands
        y: ScreenTools.toolbarHeight + ScreenTools.defaultFontPixelHeight * 4.6
        z: QGroundControl.zOrderTopMost + 1  // The stop button must work while a dialog is open
        // Narrow enough to stay beside the panel of detected objects in a small window
        width: ScreenTools.defaultFontPixelWidth * 47
        height: cardRow.implicitHeight + ScreenTools.defaultFontPixelHeight
        padding: 0
        closePolicy: Popup.NoAutoClose
        visible: root._follower.active || endTimer.running
        background: null

        contentItem: DetectionCard {
            objectName: "followStatusCard"
            cardWidth: popup.width
            cardHeight: popup.height
            color: qgcPal.window
            borderColor: root._accentColor

            // Left accent stripe
            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: ScreenTools.defaultFontPixelWidth * 0.5
                color: root._accentColor
            }

            RowLayout {
                id: cardRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 1.6
                anchors.rightMargin: ScreenTools.defaultFontPixelWidth
                spacing: ScreenTools.defaultFontPixelWidth

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: ScreenTools.defaultFontPixelHeight * 0.15

                    QGCLabel {
                        objectName: "followStatusText"
                        Layout.fillWidth: true
                        text: root._follower.statusText
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        font.bold: true
                        color: qgcPal.text
                    }

                    QGCLabel {
                        objectName: "followProgressText"
                        Layout.fillWidth: true
                        // The warning replaces the text, so that the button does not move under the mouse
                        text: root._follower.movingBackward
                              ? qsTr("Moving backward, %1 of %2")
                                .arg(root._units.metersToAppSettingsHorizontalDistanceUnitsString(
                                         root._follower.backwardMeters, 0))
                                .arg(root._units.metersToAppSettingsHorizontalDistanceUnitsString(
                                         root._follower.maxBackwardMeters, 0))
                              : qsTr("%1 of %2 s, %3 from the start")
                                .arg(root._follower.elapsedSeconds).arg(root._follower.maxDurationSeconds)
                                .arg(root._units.metersToAppSettingsHorizontalDistanceUnitsString(
                                         root._follower.distanceMeters, 0))
                        font.pointSize: ScreenTools.smallFontPointSize
                        font.bold: root._follower.movingBackward
                        color: root._follower.movingBackward ? qgcPal.colorOrange : qgcPal.colorGrey
                    }
                }

                QGCButton {
                    objectName: "stopTrackingButton"
                    visible: root._follower.active
                    text: qsTr("Stop tracking")
                    fontWeight: Font.Bold
                    backgroundColor: qgcPal.colorRed
                    textColor: "white"
                    onClicked: root._follower.stop()
                }
            }
        }
    }
}
