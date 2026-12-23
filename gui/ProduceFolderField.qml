import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// The folder of this project's clips, one for the route animation, the race animation and the Premiere export
RowLayout {
    id: field
    required property var raceModel

    SvFolderDialog {
        id: folderDialog
        settingsKey: "premiereProduceFolder"
        title: "Folder for the clips of this project"
        onAccepted: raceModel.produceFolder = selectedFolder.toString()
    }

    Label { text: "Clips go to" }
    TextField {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        readOnly: true
        placeholderText: "Not chosen"
        text: decodeURIComponent(raceModel.produceFolder.replace(/^file:\/\//, ""))
    }
    Button { text: "Change..."; onClicked: folderDialog.open() }
}
