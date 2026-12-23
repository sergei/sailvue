import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// A step of Make video. The GPX positions of the marks may be off. Each mark is shown close up with the picked boats'
// tracks; the user clicks where the boats rounded it, or fits it to the tracks, or puts it back where the GPX had it.
// The start line is the first entry: its ends were pinged on the boat, if the instruments did, and the user can
// move either end, or place both when there was no ping.
Item {
    id: marksPage

    required property var raceModel

    property bool active: false      // Shown: the model's answers are for this page
    property bool findingBoats: false

    property var marks: []
    property int current: 0
    property var geometry: null   // Of the close-up shown, to turn a click into a position
    property bool waiting: false

    readonly property var currentMark: marks.length > current ? marks[current] : null

    function activate() {
        active = true
        reload()
        current = 0
        // The marks are fitted to the tracks of boats. Until the user picks some, those that sailed the course will do.
        let info = raceModel.raceTracksInfo()
        if ( info.canCreate && !info.settings.selectionMade && info.settings.boats.length === 0 ) {
            findingBoats = true
            waiting = true
            status.text = "Reading AIS..."
            raceModel.findRaceTracks(info.settings, false)
        } else {
            requestPreview()
        }
    }

    // Looking at the marks and leaving them is a choice too
    function leave() {
        active = false
        findingBoats = false
        if ( raceModel.route.hasRoute )
            raceModel.stepDone("marks", raceModel.stepInputs())
        return true
    }

    function reload() {
        let line = raceModel.startLineInfo()
        line.name = raceModel.startLineName()
        line.isLine = true
        marks = [line].concat(raceModel.marks())
    }

    function requestPreview() {
        if ( currentMark === null ) return
        waiting = true
        geometry = null
        status.text = "Loading..."
        raceModel.previewMark(currentMark.name, viewWidth.currentValue)
    }

    function markStatus(m) {
        if ( m.isLine ) {
            if ( !m.valid )
                return m.hasPort || m.hasStbd ? "place the other end" : "not pinged: click to place"
            let moved = Math.max(m.portMovedM, m.stbdMovedM)
            if ( !m.pinged ) return Math.round(m.lengthM) + " m, placed by hand"
            return Math.round(m.lengthM) + " m, " + (moved > 0.5 ? "end moved " + Math.round(moved) + " m" : "as pinged")
        }
        if ( !m.moved ) return "GPX position"
        return "moved " + Math.round(m.movedM) + " m"
    }

    Connections {
        target: raceModel
        enabled: marksPage.active
        function onRaceTracksFound(boats, message) {
            if ( !findingBoats ) return
            findingBoats = false
            let settings = raceModel.raceTracksInfo().settings
            settings.boats = boats.filter(b => b.autoSelected && !b.own).map(b => ({"mmsi": b.mmsi, "group": 0}))
            raceModel.setRaceTracks(settings)   // Not selectionMade: that is the next step
            requestPreview()
        }
        function onProgressStatus(state, progress) {
            if ( findingBoats ) status.text = state + " " + progress + "%"
        }
        function onMarkPreviewReady(pngUrl, markName, geometry, message) {
            if ( currentMark === null || markName !== currentMark.name ) return
            waiting = false
            if ( pngUrl !== "" ) {
                closeUp.source = pngUrl
                marksPage.geometry = geometry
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
                        Label {
                            text: markStatus(modelData)
                            color: (modelData.isLine ? modelData.userPlaced || !modelData.valid : modelData.moved)
                                   ? "#F2C356" : "#a0a0a0"
                        }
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
                visible: currentMark === null || !currentMark.isLine
                text: "Click where the mark is: the boats turn around it. The dots are the AIS reports."
            }
            RowLayout {
                visible: currentMark !== null && currentMark.isLine === true
                Label { text: "Click to place the" }
                RadioButton { id: portEnd; text: "port end (pin)"; checked: true }
                RadioButton { id: stbdEnd; text: "starboard end (committee boat)" }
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
                        if ( currentMark.isLine ) {
                            raceModel.moveStartLineEndToImagePoint(portEnd.checked, geometry, mouse.x / width, mouse.y / height)
                            reload()
                            // Placing a line by hand: the other end next
                            let line = marks[0]
                            if ( portEnd.checked && !line.hasStbd ) stbdEnd.checked = true
                            else if ( stbdEnd.checked && !line.hasPort ) portEnd.checked = true
                        } else {
                            raceModel.moveMarkToImagePoint(currentMark.name, geometry, mouse.x / width, mouse.y / height)
                            reload()
                        }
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
                    enabled: currentMark !== null && !currentMark.isStart && !currentMark.isLine && !waiting
                    ToolTip.visible: hovered
                    ToolTip.text: currentMark !== null && (currentMark.isStart || currentMark.isLine)
                                  ? "The start and finish are lines: place it by hand"
                                  : "Move the mark to where the picked boats rounded it"
                    onClicked: {
                        waiting = true
                        status.text = "Fitting..."
                        raceModel.fitMark(currentMark.name)
                    }
                }
                Button {
                    text: currentMark !== null && currentMark.isLine ? (currentMark.pinged ? "Reset to pinged" : "Clear")
                                                                     : "Reset to GPX"
                    enabled: currentMark !== null && (currentMark.isLine ? currentMark.userPlaced : currentMark.moved) && !waiting
                    onClicked: {
                        if ( currentMark.isLine )
                            raceModel.resetStartLine()
                        else
                            raceModel.resetMark(currentMark.name)
                        reload()
                        requestPreview()
                    }
                }
            }
        }
    }
}
