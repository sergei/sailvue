import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// A step of Make video: finds the chapters. They are edited in the main window, which stays usable beside this one.
Item {
    id: chaptersPage

    required property var raceModel
    required property var runAutoChapters    // Returns what was added, for the user

    property var before: []       // What is better done first: [{"step", "text"}]
    property var chapters: []
    property string notes: ""
    signal stepWanted(string step)

    function activate() {
        notes = ""
        refresh()
    }
    function leave() { return true }

    // Also called as the user edits them in the main window
    function refresh() {
        let now = raceModel.chapterList()
        if ( JSON.stringify(now) !== JSON.stringify(chapters) )
            chapters = now
        let first = raceModel.beforeAutoChapters()
        if ( JSON.stringify(first) !== JSON.stringify(before) )
            before = first
    }

    function run() {
        notes = runAutoChapters()
        refresh()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Label {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            wrapMode: Text.Wrap
            text: "Finds the start, the marks, the finish, the tacks and gybes, and the surfs. It replaces only the auto "
                  + "chapters: those you edited or made stay. Correct them in the main window, where the video is."
        }
        Repeater {
            model: before
            delegate: RowLayout {
                required property var modelData
                Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    wrapMode: Text.Wrap
                    color: "#F2C356"
                    text: modelData.text
                }
                Button {
                    text: modelData.step === "marks" ? "Go to Marks" : "Go to Boats"
                    onClicked: chaptersPage.stepWanted(modelData.step)
                }
            }
        }
        Label {
            visible: notes !== ""
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            wrapMode: Text.Wrap
            text: notes
        }
        ListView {
            id: chaptersView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: chapters
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                width: chaptersView.width
                Label { text: modelData.time; Layout.preferredWidth: 110 }
                Label { text: modelData.name; Layout.fillWidth: true; elide: Text.ElideRight }
                Label { text: modelData.auto ? "auto" : "yours"; color: "#a0a0a0"; Layout.preferredWidth: 60 }
            }
        }
    }
}
