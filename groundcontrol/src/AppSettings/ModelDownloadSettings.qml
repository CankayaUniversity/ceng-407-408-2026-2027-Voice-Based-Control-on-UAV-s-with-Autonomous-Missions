import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

SettingsPage {
    id: root
    objectName: "settingsPage_ModelDownload"

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    readonly property var _modelManager: QGroundControl.voiceCommandManager ? QGroundControl.voiceCommandManager.sttModelManager : null
    readonly property var _modelDownloader: _modelManager ? _modelManager.downloader : null

    SettingsGroupLayout {
        heading: qsTr("Speech Recognition Models")
        Layout.fillWidth: true
        visible: root._modelDownloader !== null

        ColumnLayout {
            Layout.fillWidth: true
            spacing: ScreenTools.defaultFontPixelHeight / 2

            RowLayout {
                Layout.fillWidth: true
                spacing: ScreenTools.defaultFontPixelWidth

                QGCButton {
                    text: qsTr("Refresh")
                    enabled: root._modelManager !== null
                    onClicked: {
                        if (root._modelManager) {
                            root._modelManager.refreshModels()
                        }
                    }
                }
            }

            QGCLabel {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                visible: root._modelDownloader && root._modelDownloader.lastError !== ""
                text: root._modelDownloader ? root._modelDownloader.lastError : ""
                font.pointSize: ScreenTools.smallFontPointSize
                color: qgcPal.colorOrange
            }

            Repeater {
                model: root._modelDownloader ? root._modelDownloader.catalog : []

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: cardLayout.implicitHeight + ScreenTools.defaultFontPixelHeight
                    radius: ScreenTools.defaultBorderRadius
                    color: qgcPal.windowShade

                    ColumnLayout {
                        id: cardLayout
                        anchors.fill: parent
                        anchors.margins: ScreenTools.defaultFontPixelHeight / 2
                        spacing: ScreenTools.defaultFontPixelHeight / 2

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: ScreenTools.defaultFontPixelWidth * 1.5

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                QGCLabel {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    font.bold: true
                                    text: modelData.recommended
                                          ? qsTr("%1  [Recommended]").arg(modelData.name)
                                          : modelData.name
                                }

                                QGCLabel {
                                    Layout.fillWidth: true
                                    font.pointSize: ScreenTools.smallFontPointSize
                                    text: {
                                        var sizeText = modelData.sizeMb >= 1024
                                                       ? (modelData.sizeMb / 1024.0).toFixed(2) + " GB"
                                                       : modelData.sizeMb + " MB"
                                        return qsTr("%1  •  %2  •  %3  •  %4")
                                            .arg(sizeText)
                                            .arg(modelData.languages)
                                            .arg(modelData.quantization)
                                            .arg(modelData.filename)
                                    }
                                }
                            }

                            QGCLabel {
                                visible: modelData.installed && !modelData.downloading
                                text: qsTr("Installed")
                                font.bold: true
                                color: qgcPal.colorGreen
                            }

                            QGCLabel {
                                visible: modelData.downloading
                                text: root._modelDownloader ? (root._modelDownloader.downloadPercent + "%") : "0%"
                                font.bold: true
                                color: qgcPal.colorGreen
                            }

                            QGCButton {
                                visible: modelData.downloading
                                text: qsTr("Cancel")
                                onClicked: {
                                    if (root._modelDownloader) {
                                        root._modelDownloader.cancelDownload()
                                    }
                                }
                            }

                            QGCButton {
                                visible: !modelData.installed && !modelData.downloading
                                text: qsTr("Download")
                                primary: modelData.recommended
                                enabled: root._modelDownloader && !root._modelDownloader.isDownloading
                                onClicked: {
                                    if (root._modelDownloader) {
                                        root._modelDownloader.downloadModel(modelData.id)
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            visible: modelData.downloading
                            height: Math.max(6, ScreenTools.defaultFontPixelHeight / 3)
                            radius: height / 2
                            color: qgcPal.windowShadeLight

                            Rectangle {
                                height: parent.height
                                radius: parent.radius
                                width: parent.width * (root._modelDownloader ? root._modelDownloader.downloadProgress : 0.0)
                                color: qgcPal.colorGreen
                                Behavior on width {
                                    NumberAnimation { duration: 100 }
                                }
                            }
                        }
                    }
                }
            }

            QGCLabel {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pointSize: ScreenTools.smallFontPointSize
                text: root._modelDownloader
                      ? qsTr("Models are saved to: %1").arg(root._modelDownloader.installDirectory)
                      : ""
            }
        }
    }
}
