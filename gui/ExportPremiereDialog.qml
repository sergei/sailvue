import QtCore
import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// Export to Adobe Premiere Pro: one dialog that says what will be exported and where,
// instead of two file pickers in a row with no explanation.
Dialog {
    id: exportDialog
    title: "Export to Adobe Premiere Pro"
    modal: true
    anchors.centerIn: Overlay.overlay
    closePolicy: Dialog.NoAutoClose

    required property var raceModel

    property url produceFolder
    property url projectFile
    property var info: ({})

    readonly property bool canExport: info.raceName !== "" && info.templateExists
                                      && produceFolder.toString() !== "" && projectFile.toString() !== ""
                                      && !info.projectExists

    // The produce folder is usually the same between exports; the project is new each time
    Settings {
        id: settings
        category: "premiereExport"
        property string produceFolder: ""
    }

    function refresh() {
        info = raceModel.premiereExportInfo(projectFile)
    }

    function localPath(u) {
        return decodeURIComponent(u.toString().replace(/^file:\/\//, ""))
    }

    onOpened: {
        produceFolder = settings.produceFolder
        projectFile = ""
        refresh()
    }

    SvFolderDialog {
        id: produceFolderDialog
        settingsKey: "premiereProduceFolder"
        title: "Produce folder: where overlays and pilot clips are made"
        onAccepted: {
            exportDialog.produceFolder = selectedFolder
            settings.produceFolder = selectedFolder.toString()
        }
    }

    SvFileDialog {
        id: projectFileDialog
        settingsKey: "premiereProject"
        title: "New Premiere Pro project to create"
        fileMode: FileDialog.SaveFile
        nameFilters: ["Adobe Premiere Pro project (*.prproj)"]
        defaultSuffix: "prproj"
        onAccepted: {
            exportDialog.projectFile = selectedFile
            exportDialog.refresh()
        }
    }

    ColumnLayout {
        spacing: 10

        Label {
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            text: "Makes the clips for the selected race and a new Premiere Pro project from the SAILVUE-V3 template. "
                  + "Then open the project in Premiere Pro and click 'Build First Cut from sailvue' in SailvuePanel."
        }

        // What gets exported
        Label {
            font.bold: true
            text: info.raceName ? "Race: " + info.raceName + "  (" + info.chapters + " chapters)"
                                : "Select a race in the list first: only the selected race is exported."
            color: info.raceName ? "white" : "#F16704"
        }
        Label {
            visible: info.hasRoute === true
            text: "The route animation is included (30-ROUTE/route.mov)."
        }

        // 1. Produce folder
        Label { text: "1. Produce folder"; font.bold: true; Layout.topMargin: 6 }
        RowLayout {
            TextField {
                Layout.preferredWidth: 520
                readOnly: true
                placeholderText: "Not chosen"
                text: produceFolder.toString() !== "" ? localPath(produceFolder) : ""
            }
            Button { text: "Browse..."; onClicked: produceFolderDialog.open() }
        }
        Label {
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            font.italic: true
            text: "Instrument overlays go to 50-INSTR-OVERLAYS and pilot clips to 40-PILOTS in this folder. "
                  + "Clips that already exist are reused; delete one to make it again."
        }

        // 2. Premiere project
        Label { text: "2. Premiere Pro project to create"; font.bold: true; Layout.topMargin: 6 }
        RowLayout {
            TextField {
                Layout.preferredWidth: 520
                readOnly: true
                placeholderText: "Not chosen, e.g. 00-PROJECTS/RACE2.prproj"
                text: info.projectPath ? info.projectPath : ""
            }
            Button { text: "Browse..."; onClicked: projectFileDialog.open() }
        }
        Label {
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            font.italic: true
            text: "A new file: an existing project is never overwritten. "
                  + "The clip list for SailvuePanel is saved next to it (.sailvue-premiere.json)."
        }

        // Problems that would stop the export
        Label {
            visible: info.projectExists === true
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            color: "#F16704"
            text: "This project already exists. Choose a new name."
        }
        Label {
            visible: info.templateExists === false
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            color: "#F16704"
            text: "Template not found: " + info.templatePath
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: 6
            Button {
                text: "Cancel"
                onClicked: exportDialog.close()
            }
            Button {
                text: "Export"
                enabled: canExport
                highlighted: true
                onClicked: {
                    exportDialog.close()
                    raceModel.exportToPremiere(produceFolder, projectFile)
                }
            }
        }
    }
}
