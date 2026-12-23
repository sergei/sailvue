import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Controls.Fusion
import sails

// The narration of an export to Premiere: write it with Claude, correct the lines, make their voices with ElevenLabs.
// The writing and the voices are apart, as every new line of voice is paid for.
Dialog {
    id: narrationDialog
    title: take.name ? "Narration of " + take.name : "Narration"
    modal: true
    anchors.centerIn: Overlay.overlay
    closePolicy: Dialog.NoAutoClose
    width: 820
    height: Math.min(680, parent ? parent.height - 40 : 680)

    required property var raceModel

    property string page: "setup"     // "setup", "working", "review" or "done"
    property var take: ({"error": "", "name": "", "srtExists": false})
    property string outputFolder: ""  // Empty: the usual one
    property string error: ""
    property var writeWarnings: []    // Of the narration under review, if it was just written

    // manifest: the export just made, or empty for the project's last one
    function openFor(manifest) {
        outputFolder = ""
        error = ""
        writeWarnings = []
        page = "setup"
        useTake(manifest !== "" ? manifest : runner.findManifest(raceModel.premiereManifest(), raceModel.projectName))
        let notes = raceModel.raceNotes()
        beforeStart.show(notes.beforeStart)
        afterFinish.show(notes.afterFinish)
        chapterNotesText.count = notes.chapterNotes
        open()
    }

    function useTake(manifest) {
        take = runner.take(manifest, outputFolder)
        wholeRace.show(take.notesFile !== "" ? runner.readNotes(take.notesFile) : "")
    }

    function refreshTake() {
        take = runner.take(take.manifest, outputFolder)
    }

    function localPath(url) {
        return decodeURIComponent(url.toString().replace("file://", ""))
    }

    // Everything the user wrote goes to its files. Returns false, showing the error, if it doesn't.
    function saveNotes() {
        raceModel.setRaceNotes(beforeStart.text, afterFinish.text)
        error = take.notesFile !== "" ? runner.saveNotes(take.notesFile, wholeRace.text) : ""
        return error === ""
    }

    function write() {
        if ( !saveNotes() )
            return
        error = raceModel.updateExportNotes(take.factsFile)
        if ( error !== "" )
            return
        page = "working"
        runner.writeNarration(take.manifest, take.srt, introSec.value / 10)
    }

    function review(warnings) {
        error = lines.load(take.srt)
        writeWarnings = warnings
        page = error === "" ? "review" : "setup"
    }

    function saveLines() {
        error = lines.dirty ? lines.save() : ""
        return error === ""
    }

    Settings {
        category: "narration"
        property alias introTenths: introSec.value
    }

    SrtModel { id: lines }

    NarrationRunner {
        id: runner
        onFinished: function (job, ok, message, result) {
            refreshTake()
            if ( job === "write" ) {
                if ( ok )
                    review(warnings)
                else
                    page = "setup"
            } else {
                page = ok ? "done" : "review"
            }
            if ( !ok )
                error = message
            if ( ok && job === "voices" )
                doneText.text = result.lines + " lines, " + result.newLines + " of them new.\n\n"
                    + "In Premiere Pro, select the 60-VOICEOVER bin, or one inside it, click Insert Voiceover in "
                    + "SailvuePanel and choose this file. The panel imports the MP3s beside it.\n\n" + result.adjustedSrt
        }
    }

    SvFileDialog {
        id: manifestDialog
        settingsKey: "narrationManifest"
        title: "Choose an export: the .sailvue-premiere.json beside the Premiere project"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Exports of sailvue (*.sailvue-premiere.json)"]
        onAccepted: { outputFolder = ""; error = ""; useTake(localPath(selectedFile)) }
    }
    SvFolderDialog {
        id: outputDialog
        settingsKey: "narrationOutput"
        title: "Folder for the narration and its MP3s"
        onAccepted: { outputFolder = localPath(selectedFolder); refreshTake() }
    }

    Dialog {
        id: overwriteDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        width: 460
        title: "Write it again?"
        contentItem: Label {
            wrapMode: Text.Wrap
            text: "This take already has a narration, perhaps with your corrections. A new one takes its place; "
                  + "the old one is kept in the folder previous beside it."
        }
        footer: DialogButtonBox {
            Button { text: "Write again"; DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
            Button { text: "Cancel"; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
        }
        onAccepted: write()
    }

    component Warnings: ColumnLayout {
        property var texts: []
        visible: texts.length > 0
        Repeater {
            model: texts
            Label {
                required property string modelData
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                wrapMode: Text.Wrap
                color: "#F2C356"
                text: modelData
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 8

        // ---- What to make it from
        ColumnLayout {
            visible: page === "setup"
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredWidth: 1

            GridLayout {
                columns: 3
                Label { text: "Export" }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: take.manifest || "None"
                }
                Button { text: "Choose..."; onClicked: manifestDialog.open() }

                Label { text: "Output folder" }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: take.outputFolder || ""
                }
                Button { text: "Choose..."; enabled: take.error === ""; onClicked: outputDialog.open() }

                Label { text: "Intro length (sec)" }
                SpinBox {
                    id: introSec
                    from: 0; to: 1200; stepSize: 5; value: 80
                    editable: true
                    validator: DoubleValidator { bottom: 0; top: 120; decimals: 1 }
                    textFromValue: (value, locale) => Number(value / 10).toLocaleString(locale, 'f', 1)
                    valueFromText: (text, locale) => Math.round(Number.fromLocaleString(locale, text) * 10)
                    ToolTip.visible: hovered
                    ToolTip.text: "What the Premiere template holds before the route animation"
                }
                Item {}
            }

            NotesField {
                id: wholeRace
                Layout.fillWidth: true
                title: "Notes on the whole race: what happened, what to say or leave out"
                lines: 5
            }
            NotesField {
                id: beforeStart
                Layout.fillWidth: true
                title: "Before the start"
            }
            NotesField {
                id: afterFinish
                Layout.fillWidth: true
                title: "After the finish"
            }
            Label {
                id: chapterNotesText
                property int count: 0
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                font.italic: true
                text: (count === 0 ? "No chapter has notes" : count === 1 ? "1 chapter has notes"
                                                                          : count + " chapters have notes")
                      + ": select a chapter in the list to write them. All notes are taken as fact."
                wrapMode: Text.Wrap
            }
            Item { Layout.fillHeight: true }
        }

        // ---- A script is running
        ColumnLayout {
            visible: page === "working"
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Item { Layout.fillHeight: true }
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                text: runner.status
            }
            ProgressBar {
                Layout.fillWidth: true
                from: 0; to: 100
                value: Math.max(0, runner.percent)
                indeterminate: runner.percent < 0
            }
            Warnings { Layout.fillWidth: true; texts: runner.warnings }
            Item { Layout.fillHeight: true }
        }

        // ---- Correct the lines
        ColumnLayout {
            visible: page === "review"
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            ScrollView {
                visible: writeWarnings.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(reviewWarnings.implicitHeight, 110)
                contentWidth: availableWidth
                Warnings {
                    id: reviewWarnings
                    width: parent.width
                    texts: writeWarnings
                }
            }
            ListView {
                id: lineList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: lines
                spacing: 4
                reuseItems: false
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AlwaysOn }
                delegate: RowLayout {
                    id: lineRow
                    required property int index
                    required property int number
                    required property string time
                    required property string speaker
                    required property string line
                    required property bool joined
                    required property bool tooLong
                    width: ListView.view.width - 20

                    Label { text: time; Layout.alignment: Qt.AlignTop; topPadding: 6; Layout.preferredWidth: 64 }
                    Label { text: speaker; Layout.alignment: Qt.AlignTop; topPadding: 6; Layout.preferredWidth: 56 }
                    CheckBox {
                        text: "Join"
                        Layout.alignment: Qt.AlignTop
                        opacity: lineRow.index > 0 && speaker !== "" ? 1 : 0
                        enabled: opacity > 0
                        checked: joined
                        onToggled: lines.setJoined(lineRow.index, checked)
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: "Starts right as the line before ends, with no pause: for a reply"
                    }
                    TextArea {
                        id: lineText
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        background: Rectangle {
                            color: "#262626"
                            border.color: lineText.activeFocus ? "#4F8AD1" : "#6b6b6b"
                            radius: 2
                        }
                        wrapMode: TextArea.Wrap
                        selectByMouse: true
                        Component.onCompleted: {
                            text = lineRow.line
                            textChanged.connect(() => lines.setLine(lineRow.index, text))
                        }
                    }
                    Label {
                        text: "too long"
                        color: "#F2C356"
                        opacity: tooLong ? 1 : 0
                        ToolTip.visible: tooLong && longHover.hovered
                        ToolTip.text: "With the lines joined to it, takes longer to say than there is until the next one, which would start later"
                        HoverHandler { id: longHover }
                    }
                    Button {
                        text: "Delete"
                        onClicked: lines.removeLine(lineRow.index)
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                font.italic: true
                wrapMode: Text.Wrap
                text: lines.count + " lines. ElevenLabs charges only for the ones that are new or edited since their "
                      + "voices were made. Your corrections are saved when you leave this list."
            }
        }

        // ---- Voices made
        ColumnLayout {
            visible: page === "done"
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Label { text: "The voices are ready"; font.bold: true }
            TextEdit {
                id: doneText
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                wrapMode: TextEdit.Wrap
                readOnly: true
                selectByMouse: true
                color: "white"
            }
            Item { Layout.fillHeight: true }
        }

        Label {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            visible: text !== ""
            wrapMode: Text.Wrap
            color: "#F16704"
            text: error !== "" ? error : page === "setup" ? take.error : ""
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            Button {
                visible: page === "working"
                text: "Cancel"
                onClicked: runner.cancel()
            }
            Button {
                visible: page === "review" || page === "done"
                text: "Back"
                onClicked: {
                    if ( page === "done" )
                        review([])
                    else if ( saveLines() )
                        page = "setup"
                }
            }
            Button {
                visible: page !== "working"
                text: "Close"
                onClicked: if ( page === "setup" ? saveNotes() : saveLines() ) narrationDialog.close()
            }
            Button {
                visible: page === "setup" && take.srtExists
                enabled: take.error === ""
                text: "Review the narration"
                onClicked: if ( saveNotes() ) review([])
            }
            Button {
                visible: page === "setup"
                enabled: take.error === ""
                highlighted: !take.srtExists
                text: take.srtExists ? "Write it again..." : "Write narration"
                onClicked: take.srtExists ? overwriteDialog.open() : write()
            }
            Button {
                visible: page === "review"
                enabled: lines.count > 0
                highlighted: true
                text: "Make voices"
                onClicked: if ( saveLines() ) { page = "working"; runner.makeVoices(take.srt) }
            }
        }
    }
}
