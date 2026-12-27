import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import QGroundControl
import QGroundControl.FactControls
import QGroundControl.Controls

Item {
    id: root

    default property alias contentItem: mainLayout.data
    property bool fitPageWidth: false
    property int sectionFilter: -1

    QGCFlickable {
        objectName:     "settingsPageFlickable"
        anchors.fill:   parent
        contentWidth:   mainLayout.width
        contentHeight:  mainLayout.height

        ColumnLayout {
            id:         mainLayout
            x:          Math.max(0, root.width / 2 - width / 2)
            readonly property real preferredWidth: Math.max(implicitWidth, ScreenTools.defaultFontPixelWidth * 50)
            width:      root.fitPageWidth ? Math.max(Layout.minimumWidth, Math.min(root.width, preferredWidth)) : preferredWidth
            spacing:    ScreenTools.defaultFontPixelHeight
        }
    }
}
