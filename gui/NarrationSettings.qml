import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Controls.Fusion
import sails

// Tools > Options > Narration: where the scripts are, the ElevenLabs key, and what is still missing
ColumnLayout {
    id: narrationSettings

    function load() {
        scripts.text = runner.scriptsFolder()
        python.text = runner.python()
        key.text = runner.elevenLabsKey()
    }

    function localPath(url) {
        return decodeURIComponent(url.toString().replace("file://", ""))
    }

    Component.onCompleted: load()

    NarrationRunner {
        id: runner
        onFinished: function (job, ok, message) { checkStatus.text = message }
    }

    SvFolderDialog {
        id: scriptsDialog
        settingsKey: "narrationScripts"
        title: "The voiceover folder of the sailvue repository"
        onAccepted: { runner.setScriptsFolder(localPath(selectedFolder)); load() }
    }
    SvFileDialog {
        id: pythonDialog
        settingsKey: "narrationPython"
        title: "Python with the packages of voiceover/requirements.txt"
        onAccepted: { runner.setPython(localPath(selectedFile)); load() }
    }

    GridLayout {
        columns: 4
        Label { text: "Scripts folder" }
        Label { id: scripts; Layout.preferredWidth: 420; elide: Text.ElideMiddle }
        Button { text: "Choose..."; onClicked: scriptsDialog.open() }
        Button { text: "Default"; onClicked: { runner.setScriptsFolder(""); load() } }

        Label { text: "Python" }
        Label { id: python; Layout.preferredWidth: 420; elide: Text.ElideMiddle }
        Button { text: "Choose..."; onClicked: pythonDialog.open() }
        Button { text: "Default"; onClicked: { runner.setPython(""); load() } }

        Label { text: "ElevenLabs API key" }
        TextField {
            id: key
            Layout.preferredWidth: 420
            echoMode: TextInput.PasswordEchoOnEdit
            placeholderText: "Empty: from elevenlabs/elevenlabs-key.txt"
            onEditingFinished: runner.setElevenLabsKey(text)
        }
    }
    RowLayout {
        Button {
            text: "Check"
            enabled: !runner.running
            ToolTip.visible: hovered
            ToolTip.text: "Looks for everything the narration needs. It costs nothing."
            onClicked: {
                runner.setElevenLabsKey(key.text)
                checkStatus.text = "Checking..."
                runner.checkSetup()
            }
        }
        Label { id: checkStatus; Layout.fillWidth: true; wrapMode: Text.Wrap }
    }
    Repeater {
        model: runner.warnings
        Label {
            required property string modelData
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: "#F16704"
            text: modelData
        }
    }
}
