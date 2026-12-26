import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Layouts
import sails
import QtQuick.Controls.Fusion

Dialog {
    id: optionsDialog
    height: 600
    width: 800
    closePolicy : Dialog.NoAutoClose

    title: "Options"
    anchors.centerIn: Overlay.overlay

    standardButtons: Dialog.Ok | Dialog.Cancel

    onAccepted: {
    }

    onRejected: {
    }

    ColumnLayout {
        spacing: 2
        anchors.fill: parent

        TabBar {
            id: bar
            anchors.fill: parent
            TabButton {
                text: qsTr("Polars")
            }
            TabButton {
                text: qsTr("PGN List")
            }
            TabButton {
                text: qsTr("Calibration")
            }
            TabButton {
                text: qsTr("Narration")
            }
            TabButton {
                text: qsTr("Surfing")
            }
        }

        StackLayout {
            currentIndex: bar.currentIndex
            Item {
                id: polarsTab
                RowLayout {
                    spacing: 2
                    Label {
                        id: polarFileLabel
                        text: raceTreeModel.polarPath
                    }
                    Button {
                        text: "Select Polar file"
                        onClicked: polarFileDialog.open()
                    }
                }
            }
            Item {
                id: pgnTab
                PGNSources {
                    id: pgnSources
                }
            }
            Item {
                id: calibrationTab
                GridLayout {
                    columns: 3
                    Label {
                        text: "TWA offset (add this value to TWA)"
                    }
                    TextEdit {
                        id: twa_offset_value
                        text: raceTreeModel.twaOffset
                        color: "white"
                    }
                    Button {
                        text: "Save"
                        onClicked: {
                            raceTreeModel.twaOffset = parseFloat(twa_offset_value.text)
                        }
                    }
                    Label {
                        text: raceTreeModel.gyroSync.on ? "Camera time adjustment on top of the gyro sync (ms)" : "Camera time adjustment (ms)"
                    }
                    TextEdit {
                        id: camera_time_offset_value
                        text: raceTreeModel.cameraUtcOffsetMs
                        color: "white"
                    }
                    Button {
                        text: "Save"
                        onClicked: {
                            raceTreeModel.cameraUtcOffsetMs = parseInt(camera_time_offset_value.text)
                        }
                    }
                }
            }
            Item {
                id: narrationTab
                NarrationSettings {
                    width: parent.width
                }
            }
            Item {
                id: surfingTab
                SurfSettings {
                    raceModel: raceTreeModel
                }
            }
        }
    }

    SvFileDialog {
        id: polarFileDialog
        settingsKey: "polarFile"
        visible: false
        title: "Select polar file"
        onAccepted: {
            raceTreeModel.polarPath = currentFile
        }
    }
}



