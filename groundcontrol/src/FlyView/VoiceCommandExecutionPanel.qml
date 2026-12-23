import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

Item {
    id: root

    property real maxPanelHeight: ScreenTools.defaultFontPixelHeight * 20
    property bool expanded: false

    readonly property var _voiceManager: QGroundControl.voiceCommandManager
    readonly property var _steps: _voiceManager ? _voiceManager.executionSteps : []
    readonly property bool _isExecuting: _voiceManager ? _voiceManager.isExecuting : false
    readonly property bool _canClear: _voiceManager ? _voiceManager.canClearExecutionSteps : false

    readonly property int _completedCount: {
        var count = 0
        for (var i = 0; i < _steps.length; ++i) {
            if (_steps[i].status === VoiceCommandManager.StepCompleted) {
                ++count
            }
        }
        return count
    }

    readonly property bool _hasFailed: {
        for (var i = 0; i < _steps.length; ++i) {
            if (_steps[i].status === VoiceCommandManager.StepFailed) {
                return true
            }
        }
        return false
    }

    readonly property color _statusAccent: _isExecuting
                                         ? qgcPal.colorBlue
                                         : (_hasFailed
                                            ? qgcPal.colorRed
                                            : (_steps.length > 0 && _completedCount === _steps.length
                                               ? qgcPal.colorGreen
                                               : qgcPal.buttonHighlight))

    width: panelContainer.width
    height: panelContainer.height

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    Connections {
        target: root._voiceManager

        function onCommandApproved() {
            root.expanded = true
        }
    }

    component DoubleChevron: Canvas {
        id: chevron

        property bool pointUp: true
        property color iconColor: qgcPal.text
        property real strokeWidth: Math.max(1.5, width * 0.13)

        onPointUpChanged: requestPaint()
        onIconColorChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            ctx.strokeStyle = iconColor
            ctx.lineWidth = strokeWidth
            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            var padX = width * 0.18
            var midX = width * 0.5
            var leftX = padX
            var rightX = width - padX
            var offset = height * 0.19

            var y1 = pointUp ? height * 0.42 : height * 0.30
            var y2 = pointUp ? height * 0.70 : height * 0.58

            // Top chevron
            ctx.beginPath()
            if (pointUp) {
                ctx.moveTo(leftX, y1 + offset)
                ctx.lineTo(midX, y1 - offset)
                ctx.lineTo(rightX, y1 + offset)
            } else {
                ctx.moveTo(leftX, y1 - offset)
                ctx.lineTo(midX, y1 + offset)
                ctx.lineTo(rightX, y1 - offset)
            }
            ctx.stroke()

            // Bottom chevron
            ctx.beginPath()
            if (pointUp) {
                ctx.moveTo(leftX, y2 + offset)
                ctx.lineTo(midX, y2 - offset)
                ctx.lineTo(rightX, y2 + offset)
            } else {
                ctx.moveTo(leftX, y2 - offset)
                ctx.lineTo(midX, y2 + offset)
                ctx.lineTo(rightX, y2 - offset)
            }
            ctx.stroke()
        }
    }

    component SpinnerRing: Canvas {
        id: spinner

        property color ringColor: qgcPal.colorBlue
        property bool active: false
        property real strokeWidth: Math.max(1.5, width * 0.14)

        onRingColorChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var cx = width / 2
            var cy = height / 2
            var r = Math.max(1, Math.min(cx, cy) - strokeWidth)
            ctx.lineWidth = strokeWidth
            ctx.lineCap = "round"

            ctx.beginPath()
            ctx.strokeStyle = Qt.rgba(ringColor.r, ringColor.g, ringColor.b, 0.22)
            ctx.arc(cx, cy, r, 0, Math.PI * 2)
            ctx.stroke()

            ctx.beginPath()
            ctx.strokeStyle = ringColor
            ctx.arc(cx, cy, r, -Math.PI * 0.5, Math.PI * 0.85)
            ctx.stroke()
        }

        RotationAnimation on rotation {
            from: 0
            to: 360
            duration: 900
            loops: Animation.Infinite
            running: spinner.active && spinner.visible
        }
    }

    QGCPopupDialogFactory {
        id: guideFactory
        dialogComponent: Component {
            QGCPopupDialog {
                id: guide
                title: qsTr("Voice commands")
                buttons: Dialog.Close

                ColumnLayout {
                    width: Math.min(ScreenTools.defaultFontPixelWidth * 62, guide.maxContentAvailableWidth)
                    spacing: ScreenTools.defaultFontPixelHeight * 0.7

                    QGCLabel {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Hold the microphone button while speaking. Release it, then review the commands before approving.")
                    }

                    // Keep spoken examples in the language accepted by DeterministicMatcher.
                    Repeater {
                        model: [
                            { heading: qsTr("Start a flight"), phrases: ["Arm", "Take off to 10 meters", "Launch"],
                              hint: qsTr("Launch arms the vehicle if needed and takes off.") },
                            { heading: qsTr("Move and turn"), phrases: ["Move forward 5 meters", "Climb to 15 meters", "Turn to 90 degrees"],
                              hint: qsTr("You can also move backward, left, right, north, south, east or west.") },
                            { heading: qsTr("Pause or finish"), phrases: ["Hold position", "Return home", "Land", "Disarm"],
                              hint: qsTr("Disarm only after landing.") },
                            { heading: qsTr("Combine commands"), phrases: ["Take off to 10 meters then hold position"],
                              hint: "" }
                        ]

                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: group.implicitHeight + ScreenTools.panelSpacing * 2
                            color: qgcPal.windowShade
                            radius: ScreenTools.panelRadius

                            ColumnLayout {
                                id: group
                                anchors.fill: parent
                                anchors.margins: ScreenTools.panelSpacing
                                spacing: ScreenTools.defaultFontPixelHeight * 0.3

                                QGCLabel {
                                    text: modelData.heading
                                    font.bold: true
                                    color: ScreenTools.voiceUavTheme ? qgcPal.brandingBlue : qgcPal.text
                                }
                                QGCLabel {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    text: "“" + modelData.phrases.join("”   ·   “") + "”"
                                }
                                QGCLabel {
                                    Layout.fillWidth: true
                                    visible: text.length > 0
                                    wrapMode: Text.WordWrap
                                    text: modelData.hint
                                    color: ScreenTools.voiceUavTheme ? qgcPal.colorGrey : qgcPal.text
                                    font.pointSize: ScreenTools.smallFontPointSize
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Soft drop shadow matching FlyView overlays
    Rectangle {
        x: panelContainer.x
        y: panelContainer.y + 2
        width: panelContainer.width
        height: panelContainer.height
        radius: panelContainer.radius
        color: Qt.rgba(0, 0, 0, 0.24)
    }

    // Unified morphing container matching FlyView button background & radius
    Rectangle {
        id: panelContainer

        readonly property real _headerHeight: Math.max(ScreenTools.defaultFontPixelHeight * 2.35,
                                                       headerRow.implicitHeight + ScreenTools.defaultFontPixelHeight * 1.05)
        readonly property real _emptyHeight: ScreenTools.defaultFontPixelHeight * 4.5
        readonly property real _listContentHeight: stepListView.contentHeight + ScreenTools.defaultFontPixelHeight * 1.0
        readonly property real _desiredExpandedHeight: _headerHeight + 2
                                                       + (root._steps.length === 0 ? _emptyHeight : _listContentHeight)
        readonly property real _collapsedWidth: ScreenTools.defaultFontPixelWidth * 24 + guideButton.implicitWidth + headerRow.spacing
        readonly property real _expandedWidth: Math.min(ScreenTools.defaultFontPixelWidth * 40,
                                                        root.parent ? root.parent.width * 0.42 : ScreenTools.defaultFontPixelWidth * 40)

        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: root.expanded ? _expandedWidth : _collapsedWidth
        height: root.expanded ? Math.min(root.maxPanelHeight, _desiredExpandedHeight) : _headerHeight
        radius: ScreenTools.voiceUavTheme ? ScreenTools.panelRadius : ScreenTools.defaultFontPixelWidth / 2
        color: !root.expanded && headerMouse.containsMouse
               ? qgcPal.toolStripHoverColor
               : qgcPal.windowTransparent
        border.width: 1
        border.color: root._isExecuting
                      ? qgcPal.colorBlue
                      : (root._hasFailed
                         ? qgcPal.colorRed
                         : Qt.rgba(qgcPal.text.r, qgcPal.text.g, qgcPal.text.b, 0.16))
        clip: true

        Behavior on width {
            NumberAnimation {
                duration: 220
                easing.type: Easing.OutCubic
            }
        }

        Behavior on height {
            NumberAnimation {
                duration: 240
                easing.type: Easing.OutCubic
            }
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

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Persistent header bar (acts as collapsed bar when minimized)
            Item {
                id: headerItem
                Layout.fillWidth: true
                implicitHeight: panelContainer._headerHeight

                Rectangle {
                    anchors.fill: parent
                    color: qgcPal.toolStripHoverColor
                    opacity: root.expanded && headerMouse.containsMouse ? 0.45 : 0.0

                    Behavior on opacity {
                        NumberAnimation { duration: 130 }
                    }
                }

                MouseArea {
                    id: headerMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.expanded = !root.expanded
                }

                RowLayout {
                    id: headerRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 1.6
                    anchors.rightMargin: ScreenTools.defaultFontPixelWidth * 1.0
                    spacing: ScreenTools.defaultFontPixelWidth * 0.65

                    QGCLabel {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("Task List")
                        font.bold: true
                        elide: Text.ElideRight
                        color: ScreenTools.voiceUavTheme ? qgcPal.brandingBlue : qgcPal.text
                    }

                    // Status count badge
                    Rectangle {
                        visible: root._steps.length > 0
                        radius: ScreenTools.defaultFontPixelWidth * 0.35
                        color: Qt.rgba(root._statusAccent.r, root._statusAccent.g, root._statusAccent.b, 0.16)
                        border.color: Qt.rgba(root._statusAccent.r, root._statusAccent.g, root._statusAccent.b, 0.55)
                        border.width: 1
                        implicitWidth: countLabel.implicitWidth + ScreenTools.defaultFontPixelWidth * 1.1
                        implicitHeight: countLabel.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.25

                        Behavior on color {
                            ColorAnimation { duration: 180 }
                        }

                        Behavior on border.color {
                            ColorAnimation { duration: 180 }
                        }

                        QGCLabel {
                            id: countLabel
                            anchors.centerIn: parent
                            text: root._completedCount + "/" + root._steps.length
                            font.pointSize: ScreenTools.smallFontPointSize
                            font.bold: true
                            color: qgcPal.text
                        }
                    }

                    // Clear button (only enabled when no active voice command is executing and list is non-empty)
                    Rectangle {
                        id: clearButton
                        visible: opacity > 0.01
                        opacity: root.expanded ? (root._canClear ? 1.0 : 0.38) : 0.0
                        radius: ScreenTools.defaultFontPixelWidth * 0.35
                        color: clearMouse.containsMouse && root._canClear
                               ? Qt.tint(qgcPal.windowShade, Qt.rgba(qgcPal.colorRed.r, qgcPal.colorRed.g, qgcPal.colorRed.b, 0.22))
                               : Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.45)
                        border.color: clearMouse.containsMouse && root._canClear
                                      ? qgcPal.colorRed
                                      : Qt.rgba(qgcPal.text.r, qgcPal.text.g, qgcPal.text.b, 0.22)
                        border.width: 1
                        implicitWidth: clearLabel.implicitWidth + ScreenTools.defaultFontPixelWidth * 1.4
                        implicitHeight: clearLabel.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.35

                        Behavior on opacity {
                            NumberAnimation { duration: 160 }
                        }

                        Behavior on color {
                            ColorAnimation { duration: 130 }
                        }

                        QGCLabel {
                            id: clearLabel
                            anchors.centerIn: parent
                            text: qsTr("Clear")
                            font.pointSize: ScreenTools.smallFontPointSize
                            color: root._canClear ? qgcPal.text : qgcPal.colorGrey
                        }

                        MouseArea {
                            id: clearMouse
                            anchors.fill: parent
                            enabled: root.expanded
                            hoverEnabled: true
                            cursorShape: root._canClear ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                if (root._voiceManager && root._canClear) {
                                    root._voiceManager.clearExecutionSteps()
                                }
                            }
                        }

                        ToolTip.visible: root.expanded && clearMouse.containsMouse
                        ToolTip.delay: 400
                        ToolTip.text: root._isExecuting
                                      ? qsTr("Cannot clear while a voice command is executing")
                                      : (root._steps.length === 0 ? qsTr("Task list is empty") : qsTr("Clear task list"))
                    }

                    AbstractButton {
                        id: guideButton
                        objectName: "voiceCommandGuideButton"
                        implicitWidth: ScreenTools.defaultFontPixelHeight * 1.8
                        implicitHeight: implicitWidth
                        hoverEnabled: true
                        Accessible.name: qsTr("Show available voice commands")
                        ToolTip.text: Accessible.name
                        ToolTip.visible: hovered
                        ToolTip.delay: 400
                        onClicked: guideFactory.open()

                        background: Rectangle {
                            radius: width / 2
                            color: guideButton.hovered || guideButton.visualFocus || guideButton.down
                                   ? qgcPal.toolStripHoverColor : "transparent"
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: ScreenTools.defaultFontPixelHeight * 1.12
                            height: width
                            radius: width / 2
                            color: "transparent"
                            border.color: infoGlyph.color
                            QGCLabel {
                                id: infoGlyph
                                anchors.centerIn: parent
                                text: "i"
                                font.bold: true
                                color: ScreenTools.voiceUavTheme ? qgcPal.brandingBlue : qgcPal.text
                            }
                        }
                    }

                    // Expand / Collapse indicator with smooth 180-deg rotation
                    Rectangle {
                        id: toggleIconContainer
                        radius: ScreenTools.defaultFontPixelWidth * 0.35
                        color: headerMouse.containsMouse
                               ? Qt.rgba(qgcPal.text.r, qgcPal.text.g, qgcPal.text.b, 0.10)
                               : "transparent"
                        implicitWidth: ScreenTools.defaultFontPixelHeight * 1.45
                        implicitHeight: implicitWidth

                        Behavior on color {
                            ColorAnimation { duration: 130 }
                        }

                        DoubleChevron {
                            anchors.centerIn: parent
                            width: ScreenTools.defaultFontPixelHeight * 0.85
                            height: width
                            pointUp: true
                            iconColor: headerMouse.containsMouse ? qgcPal.text : qgcPal.colorGrey
                            rotation: root.expanded ? 180 : 0

                            Behavior on rotation {
                                NumberAnimation {
                                    duration: 220
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }
                    }
                }
            }

            // Divider & animated sequence progress bar
            Item {
                Layout.fillWidth: true
                implicitHeight: 2
                visible: opacity > 0.01
                opacity: root.expanded ? 1.0 : 0.0

                Behavior on opacity {
                    NumberAnimation { duration: 150 }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: qgcPal.groupBorder
                    opacity: 0.45
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    height: 2
                    visible: root._steps.length > 0
                    width: root._steps.length > 0
                           ? parent.width * (root._completedCount / root._steps.length)
                           : 0
                    color: root._hasFailed
                           ? qgcPal.colorRed
                           : (root._isExecuting ? qgcPal.colorBlue : qgcPal.colorGreen)

                    Behavior on width {
                        NumberAnimation {
                            duration: 300
                            easing.type: Easing.OutCubic
                        }
                    }

                    Behavior on color {
                        ColorAnimation { duration: 180 }
                    }
                }
            }

            // Body: Empty state or Task List
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: opacity > 0.01
                opacity: root.expanded ? 1.0 : 0.0

                Behavior on opacity {
                    NumberAnimation {
                        duration: 180
                        easing.type: Easing.OutQuad
                    }
                }

                QGCLabel {
                    anchors.centerIn: parent
                    width: parent.width - ScreenTools.defaultFontPixelWidth * 2
                    visible: root._steps.length === 0
                    text: qsTr("No active voice command tasks")
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: qgcPal.colorGrey
                }

                ListView {
                    id: stepListView
                    anchors.fill: parent
                    anchors.margins: ScreenTools.defaultFontPixelHeight * 0.5
                    visible: root._steps.length > 0
                    clip: true
                    spacing: ScreenTools.defaultFontPixelHeight * 0.45
                    model: root._steps

                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }

                    delegate: Rectangle {
                        id: taskCard

                        required property var modelData
                        required property int index

                        readonly property int status: modelData.status !== undefined
                                                      ? modelData.status
                                                      : VoiceCommandManager.StepPending
                        readonly property string summary: modelData.displaySummary || ""
                        readonly property string failureReason: modelData.failureReason || ""
                        readonly property int vehicleId: modelData.targetVehicleId !== undefined
                                                         ? modelData.targetVehicleId
                                                         : -1

                        readonly property color accentColor: {
                            switch (status) {
                                case VoiceCommandManager.StepExecuting:
                                    return qgcPal.colorBlue
                                case VoiceCommandManager.StepCompleted:
                                    return qgcPal.colorGreen
                                case VoiceCommandManager.StepFailed:
                                    return qgcPal.colorRed
                                default:
                                    return qgcPal.colorGrey
                            }
                        }

                        readonly property real tintAlpha: {
                            switch (status) {
                                case VoiceCommandManager.StepExecuting:
                                    return 0.24
                                case VoiceCommandManager.StepCompleted:
                                    return 0.22
                                case VoiceCommandManager.StepFailed:
                                    return 0.24
                                default:
                                    return 0.18
                            }
                        }

                        width: stepListView.width
                        height: taskColumn.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.75
                        radius: ScreenTools.defaultFontPixelWidth * 0.4
                        color: Qt.tint(qgcPal.window, Qt.rgba(accentColor.r, accentColor.g, accentColor.b, tintAlpha))
                        border.color: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.72)
                        border.width: status === VoiceCommandManager.StepExecuting ? 1.5 : 1
                        clip: true

                        Behavior on color {
                            ColorAnimation { duration: 180 }
                        }

                        Behavior on border.color {
                            ColorAnimation { duration: 180 }
                        }

                        // Left status accent stripe
                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: ScreenTools.defaultFontPixelWidth * 0.38
                            color: taskCard.accentColor

                            Behavior on color {
                                ColorAnimation { duration: 180 }
                            }
                        }

                        ColumnLayout {
                            id: taskColumn
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: ScreenTools.defaultFontPixelWidth * 1.15
                            anchors.rightMargin: ScreenTools.defaultFontPixelWidth * 0.8
                            spacing: ScreenTools.defaultFontPixelHeight * 0.25

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: ScreenTools.defaultFontPixelWidth * 0.6

                                // Status indicator (spinner while executing, checkmark when completed, warning on failure, step number when pending)
                                Item {
                                    implicitWidth: ScreenTools.defaultFontPixelHeight * 1.1
                                    implicitHeight: implicitWidth

                                    SpinnerRing {
                                        anchors.fill: parent
                                        visible: taskCard.status === VoiceCommandManager.StepExecuting
                                        active: taskCard.status === VoiceCommandManager.StepExecuting
                                        ringColor: qgcPal.colorBlue
                                    }

                                    QGCColoredImage {
                                        anchors.fill: parent
                                        visible: taskCard.status === VoiceCommandManager.StepCompleted
                                                 || taskCard.status === VoiceCommandManager.StepFailed
                                        source: taskCard.status === VoiceCommandManager.StepCompleted
                                                ? "qrc:/InstrumentValueIcons/checkmark.svg"
                                                : "qrc:/InstrumentValueIcons/exclamation-solid.svg"
                                        color: taskCard.accentColor
                                        sourceSize.width: width
                                        sourceSize.height: height
                                        fillMode: Image.PreserveAspectFit
                                        mipmap: true
                                        smooth: true
                                    }

                                    QGCLabel {
                                        anchors.centerIn: parent
                                        visible: taskCard.status === VoiceCommandManager.StepPending
                                        text: (taskCard.index + 1) + "."
                                        font.pointSize: ScreenTools.smallFontPointSize
                                        font.bold: true
                                        color: qgcPal.colorGrey
                                    }
                                }

                                QGCLabel {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: taskCard.summary
                                    wrapMode: Text.WordWrap
                                    font.bold: taskCard.status === VoiceCommandManager.StepExecuting
                                    color: taskCard.status === VoiceCommandManager.StepPending ? qgcPal.colorGrey : qgcPal.text
                                }

                                Rectangle {
                                    visible: taskCard.vehicleId >= 0
                                    color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.55)
                                    border.color: qgcPal.groupBorder
                                    border.width: 1
                                    radius: ScreenTools.defaultFontPixelWidth * 0.3
                                    implicitWidth: stepVehicleLabel.implicitWidth + ScreenTools.defaultFontPixelWidth * 0.8
                                    implicitHeight: stepVehicleLabel.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.2

                                    QGCLabel {
                                        id: stepVehicleLabel
                                        anchors.centerIn: parent
                                        text: qsTr("V%1").arg(taskCard.vehicleId)
                                        font.pointSize: ScreenTools.smallFontPointSize
                                        color: qgcPal.text
                                    }
                                }
                            }

                            // Failure reason sub-row
                            QGCLabel {
                                Layout.fillWidth: true
                                Layout.leftMargin: ScreenTools.defaultFontPixelHeight * 1.1 + ScreenTools.defaultFontPixelWidth * 0.6
                                visible: taskCard.status === VoiceCommandManager.StepFailed
                                         && taskCard.failureReason.length > 0
                                text: taskCard.failureReason
                                wrapMode: Text.WordWrap
                                font.pointSize: ScreenTools.smallFontPointSize
                                color: qgcPal.warningText
                            }
                        }
                    }
                }
            }
        }
    }
}
