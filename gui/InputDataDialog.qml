import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Layouts

Dialog {
    property var raceTreeModel: raceTreeModel

    title: "Specify input data location"
    anchors.centerIn: Overlay.overlay

    standardButtons: Dialog.Ok | Dialog.Cancel

    onAccepted: {
        raceTreeModel.read(ignoreCachedData.checked)
        console.log("OK clicked")
    }

    onRejected: {
        console.log("Cancel clicked")
    }

    // Files Selection
    GridLayout {
        id: selectionGrid
        columns: 1
        visible: true

        // Insta 360
        Label {
            text: raceTreeModel.insta360Path
        }
        Button {
            text: "Select Insta360 folder"
            onClicked: insta360FolderDialog.open()
        }

        Label {
            id: nmeaFolderLabel
            text: raceTreeModel.nmeaPath
        }

        Label {
            text: "Instrument logs type"
        }

        ComboBox {
            model: ["YDVR", "Expedition"]
            onActivated: function (idx) {
                if( idx == 0 ) {
                    selectFolder.text = "Select YDVR logs folder"
                    raceTreeModel.logsType = "YDVR"
                } else{
                    selectFolder.text = "Select Expedition Logs folder"
                    raceTreeModel.logsType = "EXPEDITION"
                }
            }
        }

        Button {
            id: selectFolder
            text: "Select YDVR logs folder"
            onClicked: nmeaFolderDialog.open()
        }

        CheckBox {
            id: ignoreCachedData
            checked: false
            text: qsTr("Ignore cached data")
        }
    }

    SvFolderDialog {
        id: insta360FolderDialog
        settingsKey: "insta360Folder"
        visible: false
        title: "Select Insta360 folder"
        onAccepted: {
            raceTreeModel.insta360Path = selectedFolder
        }
    }

    SvFolderDialog {
        id: nmeaFolderDialog
        settingsKey: "nmeaFolder"
        visible: false
        title: "Select nmea folder"
        onAccepted: {
            raceTreeModel.nmeaPath = selectedFolder
        }
    }

}



