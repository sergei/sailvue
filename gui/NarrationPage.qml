import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Controls.Fusion
import sails

// Two steps of Make video on the project's narration. "narration": write it with Claude for the first cut as it would be
// exported now. "voices": correct the lines and make their voices with ElevenLabs. They are apart, as every new line of
// voice is paid for.
Item {
    id: narrationPage

    required property var raceModel

    property string part: "narration"
    signal narrationWanted()
    signal stepWanted(string step)    // Go to the other part, which is already set up

    // Of the job under way: the project, and what it had when the job started
    property string jobProject: ""
    property var jobInputs: ({})
    property bool planning: false

    property string page: "setup"     // "setup", "working", "review" or "done"
    property var own: ({"error": "", "srt": "", "srtExists": false})    // RaceTreeModel::narration
    property string otherSrt: ""      // Another narration, opened by hand. It can only be corrected and voiced.
    readonly property string srt: otherSrt !== "" ? otherSrt : own.srt
    property string error: ""
    property real templateIntro: -1   // Of the Premiere template, sec; -1: not known, the user says
    readonly property real introLength: templateIntro >= 0 ? templateIntro : introSec.value / 10
    property var writeWarnings: []    // Of the narration under review, if it was just written

    function activate() {
        if ( runner.running || planning )   // It goes on while the user is elsewhere
            return
        error = ""
        writeWarnings = []
        otherSrt = ""
        own = raceModel.narration()
        templateIntro = raceModel.templateIntroSec()
        wholeRace.show(runner.readNotes(own.notesFile))
        let notes = raceModel.raceNotes()
        beforeStart.show(notes.beforeStart)
        afterFinish.show(notes.afterFinish)
        chapterNotesText.count = notes.chapterNotes
        page = "setup"
        if ( part === "voices" && own.srtExists )
            review([])
    }

    // Saves what the user wrote. Returns false, showing the error, if that fails.
    function leave() {
        if ( page === "setup" && part === "narration" )
            return saveNotes()
        return page === "review" ? saveLines() : true
    }

    function keep() { return leave() }

    function localPath(url) {
        return decodeURIComponent(url.toString().replace("file://", ""))
    }

    // Everything the user wrote goes to its files. Returns false, showing the error, if it doesn't.
    function saveNotes() {
        raceModel.setRaceNotes(beforeStart.text, afterFinish.text)
        error = own.notesFile !== "" ? runner.saveNotes(own.notesFile, wholeRace.text) : ""
        return error === ""
    }

    function write() {
        if ( !saveNotes() )
            return
        startJob()
        planning = true
        raceModel.planNarration()
    }

    Connections {
        target: raceModel
        function onNarrationPlanned(planError, warnings) {
            if ( !planning ) return
            planning = false
            if ( planError === "" && jobProject !== raceModel.projectName )
                planError = "Another project was opened"
            if ( planError !== "" ) {
                error = planError
                page = "setup"
                return
            }
            planWarnings = warnings
            runner.writeNarration(own.planFile, own.newSrt, introLength)
        }
    }
    property var planWarnings: []     // What the export would warn about too

    function startJob() {
        page = "working"
        jobProject = raceModel.projectName
        jobInputs = raceModel.stepInputs()
    }

    function jobDone(step) {
        // Another project may have been opened in the meantime
        if ( jobProject === raceModel.projectName && otherSrt === "" )
            raceModel.stepDone(step, jobInputs, step === "narration" ? own.newSrt : own.srt,
                               step === "narration" ? introLength : -1)
    }

    function review(warnings) {
        error = lines.load(srt)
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
            if ( jobProject !== raceModel.projectName ) {   // Its files are made; this page is of another project now
                activate()
                return
            }
            if ( job === "write" ) {
                if ( ok ) {
                    jobDone("narration")
                    own = raceModel.narration()
                    review(planWarnings.concat(warnings))
                    stepWanted("voices")
                } else {
                    page = "setup"
                }
            } else {
                if ( ok )
                    jobDone("voices")
                page = ok ? "done" : "review"
            }
            if ( !ok )
                error = message
            if ( ok && job === "voices" )
                doneText.text = result.lines + " lines, " + result.newLines + " of them new.\n\n"
                    + (otherSrt === "" ? "The next step, Premiere export, puts them in the first cut.\n\n" : "")
                    + "For a Premiere project you already have: select the 60-VOICEOVER bin, or one inside it, click "
                    + "Insert Voiceover in SailvuePanel and choose this file.\n\n" + result.adjustedSrt
        }
    }

    SvFileDialog {
        id: otherDialog
        settingsKey: "narrationSrt"
        title: "Open another narration, to correct its lines and make its voices"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Narrations (*.srt)"]
        onAccepted: {
            otherSrt = localPath(selectedFile)
            if ( otherSrt === own.srt ) otherSrt = ""
            review([])
            if ( page === "review" ) stepWanted("voices")
            else otherSrt = ""
        }
    }

    Dialog {
        id: overwriteDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        width: 460
        title: "Write it again?"
        contentItem: Label {
            wrapMode: Text.Wrap
            text: "This project already has a narration, perhaps with your corrections. A new one takes its place; "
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

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Label {
            visible: otherSrt !== ""
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            wrapMode: Text.Wrap
            color: "#F16704"
            text: otherSrt.replace(/^.*\//, "") + " is not the narration of the open project "
                  + raceModel.projectName.replace(/^.*\//, "") + ". You can correct its lines and make its voices, but "
                  + "the Premiere export doesn't use it."
        }

        // ---- What to make it from
        ColumnLayout {
            visible: page === "setup" && part === "voices"
            Layout.fillHeight: true
            Button { text: "Go to Narration"; onClicked: narrationWanted() }
            Item { Layout.fillHeight: true }
        }
        ColumnLayout {
            visible: page === "setup" && part === "narration"
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredWidth: 1

            GridLayout {
                columns: 3
                Label { text: "Narration" }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: own.srtExists ? own.srt : own.newSrt || ""
                }
                Button {
                    text: "Open another..."
                    onClicked: if ( saveNotes() ) otherDialog.open()
                }

                Label { text: "Intro length (sec)" }
                Label {
                    visible: templateIntro >= 0
                    text: templateIntro.toFixed(1) + ", from the Premiere template"
                }
                SpinBox {
                    id: introSec
                    visible: templateIntro < 0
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
                text: planning ? "Planning the cut..." : runner.status
            }
            ProgressBar {
                Layout.fillWidth: true
                from: 0; to: 100
                value: Math.max(0, runner.percent)
                indeterminate: planning || runner.percent < 0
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
                        color: "#e8e8e8"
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
                color: palette.windowText
            }
            Item { Layout.fillHeight: true }
        }

        Label {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            visible: text !== ""
            wrapMode: Text.Wrap
            color: "#F16704"
            text: error !== "" ? error : page === "setup" ? own.error : ""
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            Button {
                visible: page === "working"
                text: "Cancel"
                onClicked: planning ? raceModel.stopDataProcessing() : runner.cancel()
            }
            Button {
                visible: page === "done"
                text: "Back to the lines"
                onClicked: review([])
            }
            Button {
                visible: page === "setup" && part === "narration" && own.srtExists
                text: "Correct the lines"
                onClicked: if ( saveNotes() ) { review([]); stepWanted("voices") }
            }
            Button {
                visible: page === "setup" && part === "narration"
                enabled: own.error === ""
                highlighted: !own.srtExists
                text: own.srtExists ? "Write it again..." : "Write narration"
                onClicked: own.srtExists ? overwriteDialog.open() : write()
            }
            Button {
                visible: page === "review"
                enabled: lines.count > 0
                highlighted: true
                text: "Make voices"
                onClicked: if ( saveLines() ) { startJob(); runner.makeVoices(srt) }
            }
        }
    }
}
