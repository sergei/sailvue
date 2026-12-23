import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// Notes for the narration on what is selected in the list: a chapter, or a race before the start and after the
// finish. Kept as they are typed.
ColumnLayout {
    id: notesEditor

    required property var raceModel
    property string kind: ""
    property string chapterUuid: ""

    function refresh() {
        let selected = raceModel.selectedNotes()
        // First where edits go, then the texts
        kind = selected.kind
        chapterUuid = kind === "chapter" ? selected.uuid : ""
        if ( kind === "chapter" ) {
            chapterNotes.title = "Notes on " + selected.name
            chapterNotes.show(selected.notes)
        } else if ( kind === "race" ) {
            beforeStart.show(selected.beforeStart)
            afterFinish.show(selected.afterFinish)
        }
    }

    Connections {
        target: raceModel
        function onRaceSelected() { refresh() }
        function onRaceUnSelected() { refresh() }
        function onChapterSelected() { refresh() }
        function onChapterUpdated() { refresh() }
        function onNotesChanged() { refresh() }
    }

    NotesField {
        id: chapterNotes
        visible: kind === "chapter"
        Layout.fillWidth: true
        placeholder: "What happened here, for the narration"
        onEdited: text => raceModel.setChapterNotes(chapterUuid, text)
    }
    NotesField {
        id: beforeStart
        visible: kind === "race"
        Layout.fillWidth: true
        title: "Notes: before the start"
        placeholder: "For the narration"
        onEdited: text => raceModel.setRaceNotes(text, afterFinish.text)
    }
    NotesField {
        id: afterFinish
        visible: kind === "race"
        Layout.fillWidth: true
        title: "Notes: after the finish"
        placeholder: "For the narration"
        onEdited: text => raceModel.setRaceNotes(beforeStart.text, text)
    }
}
