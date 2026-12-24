import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// Make video: the steps from the marks to the voices in order, in a window beside the main one. A step whose input
// changed since it was made is suggested again; nothing is made again by itself.
ApplicationWindow {
    id: wizard
    title: "Make video: " + projectLabel
    width: Math.min(1490, Screen.desktopAvailableWidth - 40)
    height: Math.min(840, Screen.desktopAvailableHeight - 60)
    minimumWidth: 800
    minimumHeight: 500

    required property var raceModel
    required property var runAutoChapters
    signal saveProjectWanted()    // As a new file
    signal saveWanted()

    // A long job of the main window is running, as rendering and exporting are
    property bool working: false
    property string workText: ""
    property real workPercent: 0

    readonly property string projectLabel: raceModel.projectName.replace(/^.*\//, "").replace(/\.json$/, "")
    readonly property bool saved: raceModel.projectName !== "Untitled"

    readonly property var info: [
        {"key": "marks", "title": "Marks", "action": ""},
        {"key": "boats", "title": "Boats", "action": ""},
        {"key": "chapters", "title": "Chapters", "action": "Find chapters"},
        {"key": "route", "title": "Route animation", "action": "Render"},
        {"key": "race", "title": "Race animation", "action": "Render"},
        {"key": "narration", "title": "Narration", "action": ""},
        {"key": "voices", "title": "Voices", "action": ""},
        {"key": "export", "title": "Premiere export", "action": "Export"}
    ]
    property var steps: info.map(i => ({"key": i.key, "state": "todo", "reason": ""}))   // RaceTreeModel::workflow
    property int current: -1
    property string message: ""            // What the last job of this step said

    readonly property var step: current >= 0 ? steps[current] : ({"key": "", "state": "", "reason": ""})
    readonly property var pages: [marksPage, tracksPage, chaptersPage, routePage, tracksPage, narrationPage,
                                  narrationPage, exportPage]
    readonly property var page: current >= 0 ? pages[current] : null

    // ---- For the main window

    // Opens at the step, or at the first that needs the user
    function openAt(key) {
        if ( visible && key === "" ) {
            raise()
            requestActivate()
            return
        }
        refresh()
        let i = key !== "" ? indexOf(key) : steps.findIndex(s => s.state === "todo" || s.state === "redo")
        show()
        raise()
        requestActivate()
        go(i >= 0 ? i : steps.length - 1)
    }

    // Before another project is opened. False if something the user wrote could not be saved.
    function finishPage() {
        if ( current >= 0 && !page.leave() )
            return false
        current = -1
        visible = false
        return true
    }

    // Before the project is saved: what was typed on the page and not taken over yet
    function keepEdits() {
        return current < 0 || page.keep === undefined || page.keep()
    }

    Shortcut {
        sequence: "Ctrl+S"   // Cmd-S on a Mac
        enabled: !working
        onActivated: saveWanted()
    }

    // A job ended
    function jobDone(text) {
        refresh()
        if ( step.key === "export" )
            exportPage.activate()    // The next one gets a new name
        message = text
    }

    // ----

    function indexOf(key) { return info.findIndex(i => i.key === key) }

    function go(i, alreadySetUp) {
        if ( i < 0 || i >= steps.length || (i === current && !alreadySetUp) )
            return
        if ( current >= 0 && !alreadySetUp && !page.leave() )
            return
        current = i
        message = ""
        if ( page.part !== undefined )
            page.part = step.key
        if ( !alreadySetUp )
            page.activate()
        refresh()
    }

    function refresh() {
        let now = raceModel.workflow()
        if ( JSON.stringify(now) !== JSON.stringify(steps) )
            steps = now
        if ( step.key === "chapters" )
            chaptersPage.refresh()
    }

    // Quitting asks this window too, also when it is hidden: a refusal then leaves the app running with no window
    onClosing: function (close) {
        close.accepted = !visible || (!working && finishPage())
    }

    // The user goes on working in the main window
    Timer {
        interval: 1000
        repeat: true
        running: wizard.visible && !working
        onTriggered: refresh()
    }

    Dialog {
        anchors.centerIn: Overlay.overlay
        modal: true
        closePolicy: Dialog.NoAutoClose
        visible: wizard.visible && working
        title: info[Math.max(0, current)].title
        width: 420
        contentItem: ColumnLayout {
            Label { text: workText; Layout.fillWidth: true; elide: Text.ElideRight }
            ProgressBar { Layout.fillWidth: true; from: 0; to: 100; value: workPercent }
            Button {
                Layout.alignment: Qt.AlignRight
                text: "Cancel"
                onClicked: raceModel.stopDataProcessing()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 16

        // ---- The steps
        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 230
            Layout.maximumWidth: 230
            spacing: 2
            Repeater {
                model: steps.length
                delegate: ItemDelegate {
                    id: stepItem
                    required property int index
                    readonly property var info: steps[index]
                    Layout.fillWidth: true
                    highlighted: index === current
                    contentItem: ColumnLayout {
                        spacing: 0
                        Label {
                            text: (index + 1) + "  " + wizard.info[index].title
                            font.bold: true
                            color: stepItem.highlighted ? palette.highlightedText : palette.windowText
                        }
                        Label {
                            text: info.state === "done" ? "✓ done" : info.state === "redo" ? "↻ redo suggested"
                                  : info.state === "none" ? "not possible" : "to do"
                            color: stepItem.highlighted ? palette.highlightedText
                                   : info.state === "done" ? "#7FB069" : info.state === "redo" ? "#F2C356" : "#a0a0a0"
                        }
                    }
                    ToolTip.visible: hovered && info.reason !== ""
                    ToolTip.delay: 400
                    ToolTip.text: info.reason
                    onClicked: go(index)
                }
            }
        }

        // ---- The current one
        ColumnLayout {
            spacing: 10

            Label {
                text: current >= 0 ? info[current].title : ""
                font.bold: true
                font.pointSize: 16
            }
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                visible: text !== ""
                wrapMode: Text.Wrap
                color: step.state === "redo" || step.state === "todo" ? "#F2C356" : "#a0a0a0"
                text: step.state === "redo" ? step.reason + ". Do it again, or keep it as it is." : step.reason
            }
            RowLayout {
                visible: !saved
                Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    wrapMode: Text.Wrap
                    color: "#F16704"
                    text: "Save the project first: its clips, export and narration get its name."
                }
                Button { text: "Save project as..."; onClicked: saveProjectWanted() }
            }
            ProduceFolderField {
                visible: step.key === "route" || step.key === "race"
                Layout.fillWidth: true
                raceModel: wizard.raceModel
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: current < 0 ? 0 : [0, 1, 2, 3, 1, 5, 5, 4][current]

                MarksPage { id: marksPage; raceModel: wizard.raceModel }
                RaceTracksPage { id: tracksPage; raceModel: wizard.raceModel }
                ChaptersPage {
                    id: chaptersPage
                    raceModel: wizard.raceModel
                    runAutoChapters: wizard.runAutoChapters
                    onStepWanted: key => go(indexOf(key))
                }
                RouteAnimationPage { id: routePage; raceModel: wizard.raceModel }
                ExportPremierePage { id: exportPage; raceModel: wizard.raceModel }
                NarrationPage {
                    id: narrationPage
                    raceModel: wizard.raceModel
                    onNarrationWanted: go(indexOf("narration"))
                    onStepWanted: key => {
                        // The writing may end while the user is at another step
                        if ( wizard.page === narrationPage )
                            go(indexOf(key), true)
                        else
                            refresh()
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                visible: message !== ""
                wrapMode: Text.Wrap
                text: message
            }

            RowLayout {
                Button { text: "Back"; enabled: current > 0; onClicked: go(current - 1) }
                Item { Layout.fillWidth: true }
                Button {
                    visible: step.state === "redo"
                    text: "Keep as it is"
                    ToolTip.visible: hovered
                    ToolTip.text: "The change doesn't matter for this step"
                    onClicked: { raceModel.keepStep(step.key); refresh() }
                }
                Button {
                    readonly property string verb: current >= 0 ? info[current].action : ""
                    visible: verb !== ""
                    enabled: step.state !== "none" && (step.key === "chapters" || (saved && raceModel.produceFolder !== ""))
                             && (page === null || page.canRun === undefined || page.canRun)
                    highlighted: step.state === "todo" || step.state === "redo"
                    text: step.state === "done" || step.state === "redo" ? verb + " again" : verb
                    onClicked: { message = ""; page.run(); refresh() }
                }
                Button {
                    visible: current < steps.length - 1
                    text: "Next"
                    highlighted: step.state === "done" || step.key === "marks" || step.key === "boats"
                    onClicked: go(current + 1)
                }
                Button {
                    visible: current === steps.length - 1
                    text: "Close"
                    onClicked: finishPage()
                }
            }
        }
    }
}
