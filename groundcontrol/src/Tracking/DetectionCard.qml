import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Animated background of the detection controls, matching the Task List.
Item {
    id: root

    default property alias cardData: card.data
    property alias color: card.color
    property alias borderColor: card.border.color
    property real cardWidth: 0
    property real cardHeight: 0

    /// Limits the height at once, without animation, so the card never covers what is below it.
    property real maximumHeight: Number.POSITIVE_INFINITY

    width: card.width
    height: card.height

    // Soft drop shadow
    Rectangle {
        y: 2
        width: card.width
        height: card.height
        radius: card.radius
        color: Qt.rgba(0, 0, 0, 0.24)
    }

    Rectangle {
        id: card

        property real _animatedHeight: root.cardHeight

        width: root.cardWidth
        height: Math.min(_animatedHeight, root.maximumHeight)
        radius: ScreenTools.defaultFontPixelWidth / 2
        border.width: 1
        clip: true

        Behavior on width {
            NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
        }

        Behavior on _animatedHeight {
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
    }
}
