import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Asks the operator before the vehicle starts to follow an object.
QGCPopupDialog {
    id: root

    /// The question is about this object and this vehicle. Neither may change while the dialog is open.
    required property int objectId
    required property string targetName
    required property int vehicleId

    readonly property var _follower: DetectionController.follower
    readonly property var _vehicle: QGroundControl.multiVehicleManager.activeVehicle
    readonly property var _units: QGroundControl.unitsConversion
    readonly property string _problem: {
        if (_follower.vehicleId !== vehicleId) {
            return qsTr("The active vehicle has changed")
        }
        if (DetectionController.selection.objectId !== objectId) {
            return qsTr("%1 is no longer selected").arg(targetName)
        }
        return _follower.startProblem
    }

    title: qsTr("Track %1?").arg(targetName)
    buttons: Dialog.NoButton

    component InfoRow: RowLayout {
        property alias name: nameLabel.text
        property alias value: valueLabel.text
        property alias valueObjectName: valueLabel.objectName

        Layout.fillWidth: true
        spacing: ScreenTools.defaultFontPixelWidth

        QGCLabel {
            id: nameLabel
            Layout.fillWidth: true
            color: qgcPal.colorGrey
        }

        QGCLabel {
            id: valueLabel
            textFormat: Text.PlainText
            font.bold: true
        }
    }

    component Notice: RowLayout {
        id: notice

        property color iconColor: qgcPal.colorOrange
        property alias text: noticeLabel.text
        property alias textObjectName: noticeLabel.objectName

        Layout.fillWidth: true
        spacing: ScreenTools.defaultFontPixelWidth * 0.8

        QGCColoredImage {
            Layout.alignment: Qt.AlignTop
            implicitWidth: ScreenTools.defaultFontPixelHeight
            implicitHeight: implicitWidth
            sourceSize.height: height
            source: "qrc:/InstrumentValueIcons/exclamation-solid.svg"
            color: notice.iconColor
            fillMode: Image.PreserveAspectFit
            mipmap: true
        }

        QGCLabel {
            id: noticeLabel
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    ColumnLayout {
        width: Math.min(ScreenTools.defaultFontPixelWidth * 54, root.maxContentAvailableWidth)
        spacing: ScreenTools.defaultFontPixelHeight * 0.65

        QGCLabel {
            Layout.fillWidth: true
            text: qsTr("The vehicle will fly by itself to keep the object in view and at the same distance.")
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: infoColumn.implicitHeight + ScreenTools.defaultFontPixelHeight
            color: qgcPal.windowShade
            border.color: qgcPal.groupBorder
            border.width: 1
            radius: ScreenTools.defaultFontPixelWidth * 0.4

            ColumnLayout {
                id: infoColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: ScreenTools.defaultFontPixelWidth
                spacing: ScreenTools.defaultFontPixelHeight * 0.3

                InfoRow {
                    name: qsTr("Object")
                    value: root.targetName
                    valueObjectName: "followDialogTarget"
                }

                InfoRow {
                    name: qsTr("Vehicle")
                    value: root.vehicleId
                }

                InfoRow {
                    name: qsTr("Altitude (kept)")
                    value: root._vehicle
                           ? root._units.metersToAppSettingsVerticalDistanceUnitsString(
                                 root._vehicle.altitudeRelative.rawValue)
                           : "-"
                }

                InfoRow {
                    name: qsTr("Limits")
                    value: qsTr("%1 %2, %3 s, %4")
                           .arg(root._units.metersSecondToAppSettingsSpeedUnits(root._follower.maxSpeed).toFixed(1))
                           .arg(root._units.appSettingsSpeedUnitsString)
                           .arg(root._follower.maxDurationSeconds)
                           .arg(root._units.metersToAppSettingsHorizontalDistanceUnitsString(
                                    root._follower.maxDistanceMeters, 0))
                }
            }
        }

        Notice {
            text: qsTr("Obstacles are not detected. Keep the vehicle in sight and be ready to stop it.")
        }

        Notice {
            text: qsTr("If the object comes closer, the vehicle flies backward with up to %1 %2 for up to %3. The camera does not see what is behind the vehicle.")
                  .arg(root._units.metersSecondToAppSettingsSpeedUnits(root._follower.maxBackwardSpeed).toFixed(1))
                  .arg(root._units.appSettingsSpeedUnitsString)
                  .arg(root._units.metersToAppSettingsHorizontalDistanceUnitsString(
                           root._follower.maxBackwardMeters, 0))
            textObjectName: "followDialogBackwardNote"
        }

        Notice {
            visible: root._follower.startWarning !== ""
            text: root._follower.startWarning
            textObjectName: "followDialogWarning"
        }

        // Always takes up room, so that the buttons do not move under the mouse
        QGCLabel {
            objectName: "followDialogProblem"
            Layout.fillWidth: true
            Layout.minimumHeight: ScreenTools.defaultFontPixelHeight * 1.3
            text: root._problem
            wrapMode: Text.WordWrap
            font.bold: true
            color: qgcPal.colorOrange
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: ScreenTools.defaultFontPixelWidth

            QGCButton {
                objectName: "followDialogCancel"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: qsTr("Cancel")
                onClicked: root.close()
            }

            QGCButton {
                objectName: "followDialogStart"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                primary: true
                enabled: root._problem === ""
                text: qsTr("Start tracking")
                onClicked: {
                    if (root._follower.start(root.objectId, root.vehicleId)) {
                        root.close()
                    }
                }
            }
        }
    }
}
