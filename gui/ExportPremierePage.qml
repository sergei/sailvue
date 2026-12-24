import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// A step of Make video: says what will be exported and where. The folder and the project are filled in from the name of
// the sailvue project, so its files don't mix with those of another.
Item {
    id: exportPage

    required property var raceModel

    property url projectFile
    property var info: ({})

    readonly property bool withNarration: narrationBox.checked && info.narrationLines > 0
    readonly property bool canRun: !!info.raceName && info.templateExists === true
                                   && raceModel.produceFolder !== "" && projectFile.toString() !== ""
                                   && info.projectExists !== true

    function activate() {
        projectFile = ""
        refresh()
        if ( info.suggestedProject ) {
            projectFile = info.suggestedProject
            refresh()
        }
    }

    function leave() { return true }

    function refresh() {
        info = raceModel.premiereExportInfo(projectFile)
    }

    function run() {
        raceModel.exportToPremiere(raceModel.produceFolder, projectFile, withNarration)
    }

    function localPath(u) {
        return decodeURIComponent(u.toString().replace(/^file:\/\//, ""))
    }

    Connections {
        target: raceModel
        function onProduceFolderChanged() { if ( exportPage.visible ) refresh() }
    }

    SvFileDialog {
        id: projectFileDialog
        settingsKey: "premiereProject"
        title: "New Premiere Pro project to create"
        fileMode: FileDialog.SaveFile
        nameFilters: ["Adobe Premiere Pro project (*.prproj)"]
        defaultSuffix: "prproj"
        onAccepted: {
            exportPage.projectFile = selectedFile
            exportPage.refresh()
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
                                : "Select a race in the main window first: only the selected race is exported."
            color: info.raceName ? palette.windowText : "#F16704"
        }
        Label {
            visible: info.hasRoute === true
            text: "The route animation is included (30-ROUTE/route.mov)."
        }

        Label { text: "1. Folder for its clips"; font.bold: true; Layout.topMargin: 6 }
        ProduceFolderField { raceModel: exportPage.raceModel; Layout.preferredWidth: 640 }
        Label {
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            font.italic: true
            text: "Instrument overlays go to 50-INSTR-OVERLAYS and pilot clips to 40-PILOTS in this folder. "
                  + "They are made again if the camera sync was changed since, else reused; delete one to make it again."
        }
        Label {
            visible: !!info.otherOwners && info.otherOwners.length > 0
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            color: "#F16704"
            text: visible ? "This folder also has clips of " + info.otherOwners.join(", ")
                            + ". They may be used in place of this project's: better choose another folder." : ""
        }
        Label {
            visible: !!info.remade && info.remade.length > 0
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            color: "#F2C356"
            text: visible ? "Made again first, also for earlier Premiere projects that use this folder:\n"
                            + info.remade.join("\n") : ""
        }

        // 2. Narration
        Label { text: "2. Narration"; font.bold: true; Layout.topMargin: 6 }
        CheckBox {
            id: narrationBox
            visible: info.narrationLines > 0
            checked: true
            text: "Put its " + info.narrationLines + " lines in the first cut, with captions"
        }
        Label {
            visible: !!info.narrationNote
            Layout.preferredWidth: 620
            wrapMode: Text.WordWrap
            color: "#F2C356"
            text: (info.narrationNote || "") + (info.narrationLines > 0 ? "" : " The first cut is made without one.")
        }

        // 3. Premiere project
        Label { text: "3. Premiere Pro project to create"; font.bold: true; Layout.topMargin: 6 }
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
    }
}
