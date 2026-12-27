import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Small rounded frame for a status or a number, matching the counter of the Task List.
Rectangle {
    id: root

    default property alias badgeData: content.data
    property color accentColor: qgcPal.text

    radius: ScreenTools.defaultFontPixelWidth * 0.35
    color: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.16)
    border.color: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.55)
    border.width: 1
    implicitWidth: content.implicitWidth + ScreenTools.defaultFontPixelWidth * 1.1
    implicitHeight: content.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.25

    Behavior on color {
        ColorAnimation { duration: 180 }
    }

    Behavior on border.color {
        ColorAnimation { duration: 180 }
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    Row {
        id: content
        anchors.centerIn: parent
        spacing: ScreenTools.defaultFontPixelWidth * 0.4
    }
}
