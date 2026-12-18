import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// Adjust marks: the GPX positions of the marks may be off. Each mark is shown close up with the picked boats'
// tracks; the user clicks where the boats rounded it, or fits it to the tracks, or puts it back where the GPX had it.
Dialog {
    id: marksDialog
    title: "Adjust marks"
    modal: true
    anchors.centerIn: Overlay.overlay
    closePolicy: Dialog.NoAutoClose

    required property var raceModel

    standardButtons: Dialog.Close

    property var marks: []
    property int current: 0
    property var geometry: null   // Of the close-up shown, to turn a click into a position
    property bool waiting: false

    readonly property var currentMark: marks.length > current ? marks[current] : null

    onOpened: {
        reload()
        current = 0
        requestPreview()
    }

    function reload() {
        marks = raceModel.marks()
    }

    function requestPreview() {
        if ( currentMark === null ) return
        waiting = true
        geometry = null
        status.text = "Loading..."
        raceModel.previewMark(currentMark.name, viewWidth.currentValue)
    }

    function markStatus(m) {
        if ( !m.moved ) return "GPX position"
        return "moved " + Math.round(m.movedM) + " m"
    }

    Connections {
        target: raceModel
        function onMarkPreviewReady(pngUrl, markName, geometry, message) {
            if ( currentMark === null || markName !== currentMark.name ) return
            waiting = false
            if ( pngUrl !== "" ) {
                closeUp.source = pngUrl
                marksDialog.geometry = geometry
            }
            status.text = message
        }
        function onMarkFitted(markName, ok, lat, lon, message) {
            if ( ok ) {
                raceModel.moveMark(markName, lat, lon)
                reload()
                requestPreview()
            } else {
                waiting = false
            }
            status.text = message
        }
    }

    RowLayout {
        spacing: 16

        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            Label { text: "Marks"; font.bold: true }
            ListView {
                id: marksView
                Layout.preferredWidth: 220
                Layout.preferredHeight: 500
                model: marks
                clip: true
                delegate: ItemDelegate {
                    required property int index
                    required property var modelData
                    width: marksView.width
                    highlighted: index === current
                    contentItem: ColumnLayout {
                        Label { text: modelData.name + (modelData.isStart ? "  (start / finish)" : ""); font.bold: true }
                        Label { text: markStatus(modelData); color: modelData.moved ? "#F2C356" : "#a0a0a0" }
                    }
                    onClicked: {
                        current = index
                        requestPreview()
                    }
                }
            }
        }

        ColumnLayout {
            Layout.alignment: Qt.AlignTop

            Label {
                text: "Click where the mark is: the boats turn around it. The dots are the AIS reports."
            }
            Image {
                id: closeUp
                Layout.preferredWidth: 800
                Layout.preferredHeight: 500
                fillMode: Image.PreserveAspectFit
                cache: false
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.color: "#5b5a5a"
                }
                MouseArea {
                    // Only over the picture itself
                    x: (parent.width - parent.paintedWidth) / 2
                    y: (parent.height - parent.paintedHeight) / 2
                    width: parent.paintedWidth
                    height: parent.paintedHeight
                    enabled: geometry !== null && !waiting
                    cursorShape: Qt.CrossCursor
                    onClicked: function (mouse) {
                        raceModel.moveMarkToImagePoint(currentMark.name, geometry, mouse.x / width, mouse.y / height)
                        reload()
                        requestPreview()
                    }
                }
            }
            Label { id: status; color: "#F2C356" }

            RowLayout {
                Label { text: "View" }
                ComboBox {
                    id: viewWidth
                    textRole: "text"
                    valueRole: "value"
                    model: [{"text": "250 m", "value": 250}, {"text": "500 m", "value": 500},
                            {"text": "1000 m", "value": 1000}, {"text": "2000 m", "value": 2000}]
                    currentIndex: 1
                    onActivated: requestPreview()
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: "Fit to tracks"
                    enabled: currentMark !== null && !currentMark.isStart && !waiting
                    ToolTip.visible: hovered
                    ToolTip.text: currentMark !== null && currentMark.isStart
                                  ? "The start and finish are lines: place it by hand"
                                  : "Move the mark to where the picked boats rounded it"
                    onClicked: {
                        waiting = true
                        status.text = "Fitting..."
                        raceModel.fitMark(currentMark.name)
                    }
                }
                Button {
                    text: "Reset to GPX"
                    enabled: currentMark !== null && currentMark.moved && !waiting
                    onClicked: {
                        raceModel.resetMark(currentMark.name)
                        reload()
                        requestPreview()
                    }
                }
            }
        }
    }
}
