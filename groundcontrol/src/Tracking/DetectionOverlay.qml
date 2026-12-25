import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Draws a labeled box around every detected object on top of the live video, and highlights the selected one.
Item {
    id: root

    /// VideoOutput that shows the analyzed video. It must be loaded by a sibling of the Loader of this overlay, because
    /// that Loader's position is used to find the picture.
    property var videoOutput: null

    /// The whole picture in local coordinates. Larger than this item if the picture is cropped to fill it.
    readonly property rect videoRect: videoOutput && videoOutput.parent
                                      ? Qt.rect(videoOutput.parent.x + videoOutput.x + videoOutput.contentRect.x,
                                                videoOutput.parent.y + videoOutput.y + videoOutput.contentRect.y,
                                                videoOutput.contentRect.width,
                                                videoOutput.contentRect.height)
                                      : Qt.rect(0, 0, 0, 0)

    readonly property real _lineWidth: Math.max(2, ScreenTools.defaultFontPixelWidth * 0.25)

    // Labels would cover most of a small picture-in-picture video.
    readonly property bool _showLabels: Math.min(width, videoRect.width) >= ScreenTools.defaultFontPixelWidth * 40

    clip: true

    Binding {
        target: DetectionController
        property: "videoSink"
        value: root.videoOutput ? root.videoOutput.videoSink : null
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    Repeater {
        model: DetectionController.detections

        delegate: Item {
            id: detectionItem
            objectName: "detectionBox"

            required property int objectId
            required property string label
            required property real confidence
            required property rect boundingBox
            required property bool lost

            readonly property bool selected: DetectionController.selection.objectId === objectId
            readonly property color boxColor: selected ? qgcPal.colorBlue : qgcPal.text

            visible: !lost
            z: selected ? 1 : 0

            x: root.videoRect.x + boundingBox.x * root.videoRect.width
            y: root.videoRect.y + boundingBox.y * root.videoRect.height
            width: boundingBox.width * root.videoRect.width
            height: boundingBox.height * root.videoRect.height

            NumberAnimation on opacity {
                from: 0
                to: 1
                duration: 150
                easing.type: Easing.OutCubic
            }

            // Thin outline that keeps the box visible on a background of similar color
            Rectangle {
                anchors.fill: parent
                anchors.margins: -1
                color: "transparent"
                radius: boxOutline.radius + 1
                border.width: boxOutline.border.width + 2
                border.color: qgcPal.windowTransparent
            }

            Rectangle {
                id: boxOutline
                objectName: "detectionOutline"
                anchors.fill: parent
                color: detectionItem.selected
                       ? Qt.rgba(qgcPal.colorBlue.r, qgcPal.colorBlue.g, qgcPal.colorBlue.b, 0.14)
                       : "transparent"
                radius: ScreenTools.defaultFontPixelWidth * 0.35
                border.width: detectionItem.selected ? root._lineWidth * 2 : root._lineWidth
                border.color: detectionItem.boxColor

                Behavior on color {
                    ColorAnimation { duration: 180 }
                }

                Behavior on border.color {
                    ColorAnimation { duration: 180 }
                }
            }

            // Above the box if there is room, otherwise inside it, and never outside the visible part of the video
            Rectangle {
                objectName: "detectionLabel"
                x: Math.max(-detectionItem.x, Math.min(0, root.width - detectionItem.x - width))
                y: detectionItem.y >= height ? -height : Math.max(0, -detectionItem.y)
                width: labelText.implicitWidth + ScreenTools.defaultFontPixelWidth
                height: labelText.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.2
                radius: boxOutline.radius
                color: qgcPal.windowTransparent
                border.width: detectionItem.selected ? 1.5 : 0
                border.color: qgcPal.colorBlue
                visible: root._showLabels

                QGCLabel {
                    id: labelText
                    objectName: "detectionLabelText"
                    anchors.centerIn: parent
                    text: qsTr("%1 #%2 %3%").arg(detectionItem.label).arg(detectionItem.objectId)
                                            .arg(Math.round(detectionItem.confidence * 100))
                    textFormat: Text.PlainText
                    font.pointSize: ScreenTools.smallFontPointSize
                    font.bold: true
                    color: qgcPal.text
                }
            }
        }
    }
}
