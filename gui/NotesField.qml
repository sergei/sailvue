import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// A titled box for a few lines of notes. show() fills it, edited() tells what the user typed.
ColumnLayout {
    id: field
    property string title
    property string placeholder
    property int lines: 3
    readonly property alias text: area.text

    signal edited(string text)

    property bool showing: false

    function show(notes) {
        if ( notes === area.text )   // Also our own edit coming back: the cursor stays
            return
        showing = true
        area.text = notes
        showing = false
    }

    spacing: 2

    Label {
        text: field.title
        Layout.fillWidth: true
        elide: Text.ElideRight
    }
    ScrollView {
        Layout.fillWidth: true
        Layout.preferredHeight: metrics.height * field.lines + 14
        TextArea {
            id: area
            wrapMode: TextArea.Wrap
            placeholderText: field.placeholder
            color: "#e8e8e8"    // The box is dark in a light theme too
            background: Rectangle {
                color: "#262626"
                border.color: area.activeFocus ? "#4F8AD1" : "#6b6b6b"
                radius: 2
            }
            selectByMouse: true
            KeyNavigation.priority: KeyNavigation.BeforeItem
            KeyNavigation.tab: nextItemInFocusChain()
            onTextChanged: if ( !field.showing ) field.edited(text)
        }
    }
    FontMetrics {
        id: metrics
        font: area.font
    }
}
