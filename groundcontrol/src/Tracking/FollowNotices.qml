import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// What the operator must know before the vehicle starts to follow an object. Used by every dialog that can start it.
ColumnLayout {
    id: root

    readonly property var _follower: DetectionController.follower
    readonly property var _units: QGroundControl.unitsConversion

    spacing: ScreenTools.defaultFontPixelHeight * 0.65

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

    Notice {
        text: qsTr("Obstacles are not detected. Keep the vehicle in sight and be ready to stop it.")
    }

    Notice {
        text: qsTr("If the object comes closer, the vehicle flies backward with up to %1 %2 for up to %3. The camera does not see what is behind the vehicle, so make sure that the area is clear.")
              .arg(root._units.metersSecondToAppSettingsSpeedUnits(root._follower.maxBackwardSpeed).toFixed(1))
              .arg(root._units.appSettingsSpeedUnitsString)
              .arg(root._units.metersToAppSettingsHorizontalDistanceUnitsString(root._follower.maxBackwardMeters, 0))
        textObjectName: "followDialogBackwardNote"
    }

    Notice {
        visible: root._follower.startWarning !== ""
        text: root._follower.startWarning
        textObjectName: "followDialogWarning"
    }
}
