import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Lists the detected objects, and lets the user select one of them and track it. Looks like the Task List.
Item {
    id: root

    property real maxPanelHeight: ScreenTools.defaultFontPixelHeight * 20
    property bool expanded: false

    readonly property var _selection: DetectionController.selection
    readonly property var _objects: DetectionController.detections
    readonly property var _follower: DetectionController.follower

    // There is no room for a list if not even one object fits below the header.
    readonly property bool _showList: expanded && maxPanelHeight >= _headerHeight + _minimumListHeight
    readonly property real _headerHeight: Math.max(ScreenTools.defaultFontPixelHeight * 2.35,
                                                   headerRow.implicitHeight + ScreenTools.defaultFontPixelHeight * 1.05)
    readonly property real _minimumListHeight: ScreenTools.defaultFontPixelHeight * 3.5
    readonly property real _emptyHeight: ScreenTools.defaultFontPixelHeight * 4.5
    readonly property real _listHeight: objectListView.contentHeight + ScreenTools.defaultFontPixelHeight

    width: panel.width
    height: panel.height
    visible: DetectionController.state === DetectionController.On

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    QGCPopupDialogFactory {
        id: followDialogFactory
        dialogComponent: followDialogComponent
    }

    Component {
        id: followDialogComponent

        FollowConfirmDialog {}
    }

    DetectionCard {
        id: panel
        objectName: "detectedPanel"
        cardWidth: ScreenTools.defaultFontPixelWidth * (root._showList ? 34 : 24)
        cardHeight: root._headerHeight
                    + (root._showList ? 1 + (root._objects.count === 0 ? root._emptyHeight : root._listHeight) : 0)
        maximumHeight: Math.max(root._headerHeight, root.maxPanelHeight)
        color: !root._showList && headerMouse.containsMouse ? qgcPal.toolStripHoverColor : qgcPal.windowTransparent
        borderColor: root._selection.objectId > 0
                     ? qgcPal.colorBlue
                     : Qt.rgba(qgcPal.text.r, qgcPal.text.g, qgcPal.text.b, 0.16)

        Rectangle {
            anchors.fill: headerMouse
            color: qgcPal.toolStripHoverColor
            opacity: root._showList && headerMouse.containsMouse ? 0.45 : 0.0

            Behavior on opacity {
                NumberAnimation { duration: 130 }
            }
        }

        MouseArea {
            id: headerMouse
            objectName: "detectedPanelHeader"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: root._headerHeight
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.expanded = !root.expanded
        }

        RowLayout {
            id: headerRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: headerMouse.verticalCenter
            anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 1.6
            anchors.rightMargin: ScreenTools.defaultFontPixelWidth
            spacing: ScreenTools.defaultFontPixelWidth * 0.65

            QGCLabel {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Detected")
                font.bold: true
                elide: Text.ElideRight
                color: qgcPal.text
            }

            DetectionBadge {
                accentColor: root._selection.objectId > 0 ? qgcPal.colorBlue : qgcPal.buttonHighlight

                QGCLabel {
                    objectName: "detectedCount"
                    text: root._objects.visibleCount
                    font.pointSize: ScreenTools.smallFontPointSize
                    font.bold: true
                    color: qgcPal.text
                }
            }

            Rectangle {
                radius: ScreenTools.defaultFontPixelWidth * 0.35
                color: headerMouse.containsMouse
                       ? Qt.rgba(qgcPal.text.r, qgcPal.text.g, qgcPal.text.b, 0.10)
                       : "transparent"
                implicitWidth: ScreenTools.defaultFontPixelHeight * 1.45
                implicitHeight: implicitWidth

                Behavior on color {
                    ColorAnimation { duration: 130 }
                }

                QGCColoredImage {
                    anchors.centerIn: parent
                    width: ScreenTools.defaultFontPixelHeight * 1.1
                    height: width
                    sourceSize.height: height
                    source: "qrc:/InstrumentValueIcons/cheveron-down.svg"
                    color: headerMouse.containsMouse ? qgcPal.text : qgcPal.colorGrey
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                    rotation: root._showList ? 180 : 0

                    Behavior on rotation {
                        NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
                    }
                }
            }
        }

        Item {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: headerMouse.bottom
            anchors.bottom: parent.bottom
            visible: opacity > 0.01
            opacity: root._showList ? 1.0 : 0.0

            Behavior on opacity {
                NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: qgcPal.groupBorder
                opacity: 0.45
            }

            QGCLabel {
                objectName: "detectedEmptyText"
                anchors.centerIn: parent
                width: parent.width - ScreenTools.defaultFontPixelWidth * 2
                visible: root._objects.count === 0
                text: qsTr("No objects detected")
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: qgcPal.colorGrey
            }

            ListView {
                id: objectListView
                objectName: "detectedList"
                anchors.fill: parent
                anchors.margins: ScreenTools.defaultFontPixelHeight * 0.5
                clip: true
                spacing: ScreenTools.defaultFontPixelHeight * 0.45
                model: root._objects

                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                }

                add: Transition {
                    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 180 }
                }

                // Opacity is included because a new card may be moved before it has faded in.
                displaced: Transition {
                    NumberAnimation { property: "y"; duration: 220; easing.type: Easing.OutCubic }
                    NumberAnimation { property: "opacity"; to: 1; duration: 180 }
                }

                delegate: Rectangle {
                    id: objectCard
                    objectName: "detectedCard" + objectId

                    required property int objectId
                    required property string label
                    required property real confidence
                    required property bool lost

                    readonly property bool selected: root._selection.objectId === objectId
                    readonly property color accentColor: selected ? qgcPal.colorBlue : qgcPal.colorGrey

                    width: objectListView.width
                    height: cardColumn.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.75
                    radius: ScreenTools.defaultFontPixelWidth * 0.4
                    color: Qt.tint(qgcPal.window, Qt.rgba(accentColor.r, accentColor.g, accentColor.b,
                                                          cardMouse.containsMouse ? 0.34 : (selected ? 0.24 : 0.18)))
                    border.color: Qt.rgba(accentColor.r, accentColor.g, accentColor.b,
                                          cardMouse.containsMouse ? 1.0 : 0.72)
                    border.width: selected ? 1.5 : 1
                    clip: true

                    Behavior on color {
                        ColorAnimation { duration: 180 }
                    }

                    Behavior on border.color {
                        ColorAnimation { duration: 180 }
                    }

                    // Left accent stripe
                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: ScreenTools.defaultFontPixelWidth * 0.38
                        color: objectCard.accentColor

                        Behavior on color {
                            ColorAnimation { duration: 180 }
                        }
                    }

                    // Below the button for tracking
                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root._selection.toggle(objectCard.objectId)
                    }

                    ColumnLayout {
                        id: cardColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 1.15
                        anchors.rightMargin: ScreenTools.defaultFontPixelWidth * 0.8
                        spacing: ScreenTools.defaultFontPixelHeight * 0.4

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: ScreenTools.defaultFontPixelWidth * 0.6
                            opacity: objectCard.lost ? 0.6 : 1.0

                            Behavior on opacity {
                                NumberAnimation { duration: 180 }
                            }

                            QGCLabel {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: qsTr("%1 #%2").arg(objectCard.label).arg(objectCard.objectId)
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.bold: objectCard.selected
                                color: qgcPal.text
                            }

                            DetectionBadge {
                                // Always as wide as the longest text, so that nothing moves when the value changes
                                Layout.preferredWidth: Math.max(percentMetrics.width, lostMetrics.width)
                                                       + ScreenTools.defaultFontPixelWidth * 1.4
                                accentColor: objectCard.lost ? qgcPal.colorOrange : objectCard.accentColor

                                QGCLabel {
                                    objectName: "detectedCardStatus" + objectCard.objectId
                                    text: objectCard.lost ? lostMetrics.text
                                                          : qsTr("%1%").arg(Math.round(objectCard.confidence * 100))
                                    font: percentMetrics.font
                                    color: qgcPal.text
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            // Room for two lines, so that the card keeps its size when the reason changes
                            Layout.minimumHeight: ScreenTools.defaultFontPixelHeight * 1.9
                            spacing: ScreenTools.defaultFontPixelWidth * 0.6
                            visible: objectCard.selected

                            QGCLabel {
                                objectName: "trackProblem"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: root._follower.startProblem
                                textFormat: Text.PlainText
                                wrapMode: Text.WordWrap
                                font.pointSize: ScreenTools.smallFontPointSize
                                color: qgcPal.text
                            }

                            QGCButton {
                                objectName: "trackButton"
                                heightFactor: 0.25
                                primary: true
                                enabled: root._follower.canStart
                                text: qsTr("Track")
                                onClicked: followDialogFactory.open({
                                    objectId: objectCard.objectId,
                                    targetName: qsTr("%1 #%2").arg(objectCard.label).arg(objectCard.objectId),
                                    vehicleId: root._follower.vehicleId
                                })
                            }
                        }
                    }
                }
            }
        }
    }

    TextMetrics {
        id: percentMetrics
        font.family: ScreenTools.normalFontFamily
        font.pointSize: ScreenTools.smallFontPointSize
        font.bold: true
        text: "100%"
    }

    TextMetrics {
        id: lostMetrics
        font: percentMetrics.font
        text: qsTr("Lost")
    }
}
