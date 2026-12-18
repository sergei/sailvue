import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// Create race tracks: read the AIS from the YDVR files, keep the boats that sailed the course,
// let the user fine tune the selection, group the boats and pick colors, then render the race animation.
Dialog {
    id: raceTracksDialog
    title: "Race tracks"
    modal: true
    anchors.centerIn: Overlay.overlay
    closePolicy: Dialog.NoAutoClose

    required property var raceModel

    // Render in the footer, so it shows however tall the content is
    footer: DialogButtonBox {
        Button {
            text: "Render..."
            enabled: !busy && allBoats.length > 0
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: produceFolderDialog.open()
        }
        Button {
            text: "Close"
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
    }

    // RaceTracksSettings as JSON, saved in the project on every change
    property var settings: ({})
    // Every AIS target found, with "selected" and "group" added
    property var allBoats: []
    property bool busy: false
    property string ownAisName: ""
    // The start line: pinged on the boat and/or placed by the user (RaceTreeModel::startLineInfo)
    property var lineInfo: ({})

    readonly property var groupPalette: ["#4FC3F7", "#F06292", "#AED581", "#BA68C8", "#FFF176", "#4DB6AC", "#E0E0E0"]

    onOpened: {
        let info = raceModel.raceTracksInfo()
        settings = info.settings
        allBoats = []
        boatsModel.clear()
        preview.source = ""
        previewStatus.text = ""
        startBefore.value = Math.round(settings.startBeforeMin)
        startAfter.value = Math.round(settings.startAfterMin)
        duration.value = Math.round(settings.durationSec)
        tail.value = Math.round(settings.tailMin !== undefined ? settings.tailMin : 5)
        ownName.text = settings.ownName
        lineWidth.value = Math.round(settings.startLine.widthPx)
        lineInfo = raceModel.startLineInfo()
        currents.load(settings.currents)
        groupsChanged()
        if ( !info.canCreate ) {
            status.text = info.reason
            return
        }
        find(false)
    }

    // #RRGGBB, or #AARRGGBB when the color is transparent
    function colorString(c) {
        let hex = v => Math.round(v * 255).toString(16).padStart(2, "0").toUpperCase()
        return "#" + (c.a < 1 ? hex(c.a) : "") + hex(c.r) + hex(c.g) + hex(c.b)
    }
    function opacityText(c) {
        return Math.round(Qt.color(c).a * 100) + "%"
    }

    function saveSettings() {
        raceModel.setRaceTracks(settings)
    }

    function find(ignoreCache) {
        busy = true
        status.text = "Reading AIS..."
        settings.startBeforeMin = startBefore.value
        settings.startAfterMin = startAfter.value
        raceModel.findRaceTracks(settings, ignoreCache)
    }

    function requestPreview() {
        if ( busy || allBoats.length === 0 )
            return
        previewStatus.text = "Rendering preview..."
        raceModel.previewRaceAnimation(previewAt.value)
    }

    function groupsChanged() {
        // Reassign to notify the bindings that use settings.groups
        settings = Object.assign({}, settings)
    }

    // Seconds from the gun as -h:mm:ss
    function fmt(sec) {
        if ( sec === undefined || sec === null )
            return "—"
        let s = Math.round(Math.abs(sec))
        let txt = Math.floor(s / 3600) + ":" + String(Math.floor(s / 60) % 60).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0")
        return (sec < 0 ? "−" : "+") + txt
    }

    function boatStatus(b) {
        if ( b.own ) return "our boat"
        if ( b.finished ) return "finished " + fmt(b.finishSec)
        if ( b.started ) return "data ends " + fmt(b.lastSec)
        return ""
    }

    // Selected boats -> settings.boats; the user's selection is kept from now on
    function selectionChanged() {
        let boats = []
        for ( let b of allBoats ) {
            if ( b.selected && !b.own )
                boats.push({"mmsi": b.mmsi, "group": b.group})
        }
        settings.boats = boats
        settings.selectionMade = true
        saveSettings()
        previewTimer.restart()
    }

    function fillModel() {
        boatsModel.clear()
        for ( let i = 0; i < allBoats.length; i++ ) {
            let b = allBoats[i]
            if ( !showAll.checked && !b.started && !b.selected && !b.own )
                continue
            boatsModel.append({"idx": i, "mmsi": b.mmsi, "name": b.name === "" ? "(no name)" : b.name,
                               "own": b.own, "marks": b.marksRounded + "/" + b.marksTotal,
                               "start": b.started ? fmt(b.startSec) : "—", "status": boatStatus(b),
                               "selected": b.selected, "group": b.group})
        }
        countLabel.text = allBoats.filter(b => b.selected && !b.own).length + " boats selected of "
                + allBoats.length + " AIS targets"
    }

    function autoSelect() {
        for ( let b of allBoats ) {
            b.selected = b.autoSelected
            if ( b.group >= settings.groups.length ) b.group = 0
        }
        fillModel()
        selectionChanged()
    }

    Connections {
        target: raceModel
        function onRaceTracksFound(boats, message) {
            busy = false
            status.text = message
            let picked = {}
            for ( let s of settings.boats )
                picked[s.mmsi] = s.group
            let list = []
            ownAisName = ""
            for ( let b of boats ) {
                let e = Object.assign({}, b)
                e.selected = settings.selectionMade ? (picked[b.mmsi] !== undefined) : b.autoSelected
                e.group = picked[b.mmsi] !== undefined ? picked[b.mmsi] : 0
                if ( b.own ) ownAisName = b.name
                list.push(e)
            }
            // Our boat, then the selected ones and those that sailed most of the course
            list.sort((a, b) => (b.own - a.own) || (b.selected - a.selected) || (b.marksRounded - a.marksRounded)
                      || a.name.localeCompare(b.name))
            allBoats = list
            fillModel()
            if ( !settings.selectionMade && list.length > 0 )
                selectionChanged()
            else
                previewTimer.restart()
        }
        function onRaceAnimationPreviewReady(pngUrl, message) {
            if ( pngUrl !== "" )
                preview.source = pngUrl
            previewStatus.text = message
        }
        function onProgressStatus(state, progress) {
            if ( busy )
                status.text = state + " " + progress + "%"
        }
    }

    // Wait until the user stops changing values
    Timer {
        id: previewTimer
        interval: 600
        onTriggered: requestPreview()
    }
    Timer {
        id: findTimer
        interval: 800
        onTriggered: find(false)
    }

    ColorDialog {
        id: colorDialog
        property int groupIndex: -1   // -1: our boat, -2: the start line
        // The alpha makes the boats and their tracks transparent
        options: ColorDialog.ShowAlphaChannel
        onAccepted: {
            let c = colorString(selectedColor)
            if ( groupIndex === -2 )
                settings.startLine.color = c
            else if ( groupIndex < 0 )
                settings.ownColor = c
            else
                settings.groups[groupIndex].color = c
            groupsChanged()
            saveSettings()
            previewTimer.restart()
        }
    }

    SvFolderDialog {
        id: produceFolderDialog
        settingsKey: "raceProduceFolder"
        title: "Select produce folder: the clip goes to 35-RACE/race.mov"
        onAccepted: {
            saveSettings()
            raceModel.makeRaceAnimation(selectedFolder)
            raceTracksDialog.close()
        }
    }

    ListModel { id: boatsModel }

    // Moving the marks changes which boats sailed the course
    MarksDialog {
        id: marksDialog
        raceModel: raceTracksDialog.raceModel
        onClosed: {
            lineInfo = raceModel.startLineInfo()
            find(false)
        }
    }

    // Scrolls when the window is too short for it
    ScrollView {
        id: scroll
        clip: true
        contentWidth: content.implicitWidth
        contentHeight: content.implicitHeight
        implicitWidth: content.implicitWidth + 16   // Room for the scroll bar
        implicitHeight: Math.min(content.implicitHeight, Overlay.overlay ? Overlay.overlay.height - 160 : 800)

    RowLayout {
        id: content
        spacing: 16

        // ---- Boats ----
        ColumnLayout {
            Layout.alignment: Qt.AlignTop

            GridLayout {
                columns: 4
                Label { text: "Start window: from" }
                SpinBox {
                    id: startBefore
                    from: 0; to: 120; editable: true
                    onValueModified: findTimer.restart()
                }
                Label { text: "min before the gun to" }
                RowLayout {
                    SpinBox {
                        id: startAfter
                        from: 0; to: 180; editable: true
                        onValueModified: findTimer.restart()
                    }
                    Label { text: "min after" }
                }
            }

            RowLayout {
                Label { id: status; color: "#F2C356"; Layout.fillWidth: true; elide: Text.ElideRight }
                BusyIndicator { running: busy; visible: busy; implicitHeight: 24; implicitWidth: 24 }
                Button { text: "Read again"; enabled: !busy; onClicked: find(true) }
                Button {
                    text: "Adjust marks..."
                    enabled: !busy && allBoats.length > 0
                    ToolTip.visible: hovered
                    ToolTip.text: "The GPX positions of the marks may be off: move them to where the boats rounded them"
                    onClicked: marksDialog.open()
                }
            }

            RowLayout {
                Label { text: "Boat"; Layout.preferredWidth: 210; font.bold: true }
                Label { text: "Marks"; Layout.preferredWidth: 50; font.bold: true }
                Label { text: "Start"; Layout.preferredWidth: 70; font.bold: true }
                Label { text: "Status"; Layout.preferredWidth: 150; font.bold: true }
                Label { text: "Group"; Layout.preferredWidth: 130; font.bold: true }
            }

            ListView {
                id: boatsView
                Layout.preferredWidth: 640
                Layout.preferredHeight: 420
                clip: true
                model: boatsModel
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: RowLayout {
                    required property int index
                    required property int idx
                    required property string name
                    required property var mmsi
                    required property bool own
                    required property string marks
                    required property string start
                    required property string status
                    required property bool selected
                    required property int group
                    width: boatsView.width
                    CheckBox {
                        Layout.preferredWidth: 210
                        text: name
                        checked: selected || own
                        enabled: !own
                        ToolTip.visible: hovered
                        ToolTip.text: own ? "Our boat is drawn from our GPS track" : "MMSI " + mmsi
                        onToggled: {
                            allBoats[idx].selected = checked
                            boatsModel.setProperty(index, "selected", checked)
                            selectionChanged()
                        }
                    }
                    Label { text: marks; Layout.preferredWidth: 50 }
                    Label { text: start; Layout.preferredWidth: 70 }
                    Label { text: status; Layout.preferredWidth: 150; elide: Text.ElideRight }
                    ComboBox {
                        Layout.preferredWidth: 130
                        // Hidden but keeping its place, so the columns line up
                        opacity: own ? 0 : 1
                        enabled: selected && !own
                        model: settings.groups ? settings.groups.map(g => g.name) : []
                        currentIndex: group
                        onActivated: function (i) {
                            allBoats[idx].group = i
                            boatsModel.setProperty(index, "group", i)
                            selectionChanged()
                        }
                    }
                }
            }

            RowLayout {
                CheckBox {
                    id: showAll
                    text: "Show all AIS targets"
                    onToggled: fillModel()
                }
                Label { id: countLabel; Layout.fillWidth: true }
                Button { text: "Auto-select"; enabled: allBoats.length > 0; onClicked: autoSelect() }
            }
        }

        // ---- Groups, colors and preview ----
        ColumnLayout {
            Layout.alignment: Qt.AlignTop

            Label { text: "Our boat"; font.bold: true }
            RowLayout {
                TextField {
                    id: ownName
                    Layout.preferredWidth: 240
                    placeholderText: ownAisName !== "" ? ownAisName : "Our boat"
                    onEditingFinished: {
                        settings.ownName = text
                        saveSettings()
                        previewTimer.restart()
                    }
                }
                Button {
                    implicitWidth: 40
                    background: Rectangle { color: settings.ownColor || "#FF8C00"; radius: 4; border.color: "#5b5a5a" }
                    ToolTip.visible: hovered
                    ToolTip.text: "Color and transparency"
                    onClicked: {
                        colorDialog.groupIndex = -1
                        colorDialog.selectedColor = settings.ownColor
                        colorDialog.open()
                    }
                }
                Label { text: opacityText(settings.ownColor || "#FF8C00"); Layout.preferredWidth: 40 }
            }

            Label { text: "Groups"; font.bold: true }
            Repeater {
                model: settings.groups ? settings.groups.length : 0
                delegate: RowLayout {
                    required property int index
                    TextField {
                        Layout.preferredWidth: 240
                        text: settings.groups[index].name
                        onEditingFinished: {
                            if ( text === settings.groups[index].name ) return
                            settings.groups[index].name = text
                            groupsChanged()
                            saveSettings()
                            previewTimer.restart()
                        }
                    }
                    Button {
                        implicitWidth: 40
                        background: Rectangle { color: settings.groups[index].color; radius: 4; border.color: "#5b5a5a" }
                        ToolTip.visible: hovered
                        ToolTip.text: "Color and transparency"
                        onClicked: {
                            colorDialog.groupIndex = index
                            colorDialog.selectedColor = settings.groups[index].color
                            colorDialog.open()
                        }
                    }
                    Label { text: opacityText(settings.groups[index].color); Layout.preferredWidth: 40 }
                    CheckBox {
                        text: "Names"
                        checked: settings.groups[index].showNames === true
                        onToggled: {
                            settings.groups[index].showNames = checked
                            groupsChanged()
                            saveSettings()
                            previewTimer.restart()
                        }
                    }
                    Button {
                        text: "Remove"
                        enabled: settings.groups.length > 1
                        onClicked: {
                            // Boats of the removed group go to the first one
                            settings.groups.splice(index, 1)
                            for ( let b of allBoats ) {
                                if ( b.group === index ) b.group = 0
                                else if ( b.group > index ) b.group--
                            }
                            groupsChanged()
                            fillModel()
                            selectionChanged()
                        }
                    }
                }
            }
            Button {
                text: "Add group"
                onClicked: {
                    let n = settings.groups.length
                    settings.groups.push({"name": "Group " + (n + 1), "color": groupPalette[n % groupPalette.length],
                                          "showNames": false})
                    groupsChanged()
                    saveSettings()
                }
            }

            Label { text: "Start line"; font.bold: true }
            RowLayout {
                CheckBox {
                    text: "Show"
                    checked: settings.startLine !== undefined && settings.startLine.show
                    onToggled: {
                        settings.startLine.show = checked
                        groupsChanged()
                        saveSettings()
                        previewTimer.restart()
                    }
                }
                Button {
                    implicitWidth: 40
                    background: Rectangle {
                        color: settings.startLine !== undefined ? settings.startLine.color : "#FFFFFF"
                        radius: 4; border.color: "#5b5a5a"
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: "Color and transparency"
                    onClicked: {
                        colorDialog.groupIndex = -2
                        colorDialog.selectedColor = settings.startLine.color
                        colorDialog.open()
                    }
                }
                Label {
                    text: opacityText(settings.startLine !== undefined ? settings.startLine.color : "#FFFFFF")
                    Layout.preferredWidth: 40
                }
                Label { text: "Width" }
                SpinBox {
                    id: lineWidth
                    from: 1; to: 20; editable: true
                    ToolTip.visible: hovered
                    ToolTip.text: "Line width in pixels at 1080p"
                    onValueModified: {
                        settings.startLine.widthPx = value
                        saveSettings()
                        previewTimer.restart()
                    }
                }
                Label {
                    text: !lineInfo.valid ? (lineInfo.userPlaced ? "one end placed: place the other in Adjust marks"
                                                                  : "not pinged on the boat: place it in Adjust marks")
                          : Math.round(lineInfo.lengthM) + " m, " + (lineInfo.userPlaced ? "adjusted" : "as pinged")
                    color: lineInfo.valid ? "#a0a0a0" : "#F2C356"
                }
            }

            CurrentsSettings {
                id: currents
                raceModel: raceTracksDialog.raceModel
                onEdited: function (style) {
                    settings.currents = style
                    saveSettings()
                    previewTimer.restart()
                }
                onDownloaded: previewTimer.restart()
            }

            Image {
                id: preview
                Layout.topMargin: 8
                Layout.preferredWidth: 640
                Layout.preferredHeight: 360
                fillMode: Image.PreserveAspectFit
                cache: false
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.color: "#5b5a5a"
                }
            }
            RowLayout {
                Label { text: "Preview at" }
                Slider {
                    id: previewAt
                    Layout.fillWidth: true
                    from: 0; to: 1; value: 1
                    onMoved: previewTimer.restart()
                }
            }
            Label { id: previewStatus; color: "#F2C356" }

            RowLayout {
                Label { text: "Duration (s)" }
                SpinBox {
                    id: duration
                    from: 10; to: 1800; editable: true
                    onValueModified: {
                        settings.durationSec = value
                        saveSettings()
                    }
                }
                Label { text: "Tail (min)" }
                SpinBox {
                    id: tail
                    from: 0; to: 120; editable: true
                    ToolTip.visible: hovered
                    ToolTip.text: "Bright tail behind each boat, in minutes of race time; 0 for none"
                    onValueModified: {
                        settings.tailMin = value
                        saveSettings()
                        previewTimer.restart()
                    }
                }
            }
        }
    }
    }
}
