import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// The inputs of a project: footage, instrument logs, course and race info. Asked for when a new project is made,
// and changed later with File > Project settings. Nothing is applied until OK.
Dialog {
    id: settingsDialog
    title: newProject ? "New project" : "Project settings"
    modal: true
    anchors.centerIn: Overlay.overlay
    closePolicy: Dialog.NoAutoClose

    required property var raceModel

    property bool newProject: true
    property bool wizardNext: false    // A new project is being read: Make video comes next

    // What is chosen so far, the paths as URLs
    property string insta360Path
    property string nmeaPath
    property string gpxPath
    property string raceInfoPath

    property bool gpxLoaded: false     // The GPX file could be read: a route can be picked from it
    property bool gpxChosen: false     // The user chose or cleared the GPX file in this dialog

    readonly property var currentRoute: raceModel.route
    readonly property bool hasOldRoute: !newProject && currentRoute.hasRoute
    // The course is imported only when it changed: importing puts moved marks back
    readonly property bool importRoute: gpxChosen
        || (gpxLoaded && !(hasOldRoute && routeCombo.currentValue === currentRoute.routeName
                           && startCombo.currentText === currentRoute.startName))
    readonly property bool courseComplete: gpxPath === "" || !importRoute
        || (gpxLoaded && routeCombo.currentIndex >= 0 && startCombo.currentIndex >= 0)

    readonly property int fieldWidth: 420

    function openNew() {
        newProject = true
        show({"insta360Path": "", "nmeaPath": "", "logsType": "YDVR", "gpxPath": "", "raceInfoPath": ""})
    }

    function openEdit() {
        newProject = false
        show(raceModel.projectSettings())
    }

    function show(settings) {
        insta360Path = settings.insta360Path
        nmeaPath = settings.nmeaPath
        logsTypeCombo.currentIndex = settings.logsType === "EXPEDITION" ? 1 : 0
        gpxPath = settings.gpxPath
        raceInfoPath = settings.raceInfoPath
        ignoreCachedData.checked = false
        errorText.text = ""
        gpxChosen = false
        readGpx()
        open()
    }

    // Fills the route and start lists from the GPX file, preselecting the current ones if the file has them
    function readGpx() {
        gpxLoaded = false
        gpxError.text = ""
        routeCombo.model = []
        startCombo.model = []
        if ( gpxPath === "" )
            return
        let gpx = raceModel.readGpx(gpxPath)
        gpxError.text = gpx.error
        if ( gpx.error !== "" )
            return
        let routes = []
        for (let r of gpx.routes) {
            routes.push({"text": r.name + " (" + r.points + " points)", "value": r.name})
        }
        routeCombo.model = routes
        startCombo.model = gpx.waypoints
        if ( hasOldRoute ) {
            routeCombo.currentIndex = routeCombo.indexOfValue(currentRoute.routeName)
            startCombo.currentIndex = startCombo.find(currentRoute.startName)
            // A file changed since then may not have them: the course stays until another is picked
        }
        gpxLoaded = true
    }

    function localPath(url) {
        return decodeURIComponent(url.replace("file://", ""))
    }

    // Closes only if the settings were applied, otherwise shows the error
    function apply() {
        wizardNext = newProject      // Before the reading starts
        let error = raceModel.applyProjectSettings({
            "insta360Path": insta360Path,
            "nmeaPath": nmeaPath,
            "logsType": logsTypeCombo.currentValue,
            "gpxPath": gpxPath,
            "routeName": routeCombo.currentIndex >= 0 ? routeCombo.currentValue : "",
            "startName": startCombo.currentText,
            "importRoute": importRoute,
            "raceInfoPath": raceInfoPath,
            "ignoreCache": ignoreCachedData.checked
        }, newProject)
        if ( error === "" )
            close()
        else {
            wizardNext = false
            errorText.text = error
        }
    }

    footer: DialogButtonBox {
        Button {
            text: newProject ? "Create" : "OK"
            enabled: insta360Path !== "" && nmeaPath !== "" && courseComplete
            DialogButtonBox.buttonRole: DialogButtonBox.ApplyRole
            onClicked: apply()
        }
        Button {
            text: "Cancel"
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
    }

    SvFolderDialog {
        id: insta360FolderDialog
        settingsKey: "insta360Folder"
        title: "Select Insta360 folder"
        onAccepted: insta360Path = selectedFolder.toString()
    }

    SvFolderDialog {
        id: nmeaFolderDialog
        settingsKey: "nmeaFolder"
        title: "Select instrument logs folder"
        onAccepted: nmeaPath = selectedFolder.toString()
    }

    SvFileDialog {
        id: gpxFileDialog
        settingsKey: "importGpx"
        title: "Choose a GPX file with routes and waypoints"
        fileMode: FileDialog.OpenFile
        nameFilters: ["GPX files (*.gpx)", "All files (*)"]
        onAccepted: {
            gpxPath = selectedFile.toString()
            gpxChosen = true
            readGpx()
        }
    }

    SvFolderDialog {
        id: raceInfoFolderDialog
        settingsKey: "raceInfoFolder"
        title: "Select the folder with the NOR, SI and results"
        onAccepted: raceInfoPath = selectedFolder.toString()
    }

    // A chosen file or folder, with buttons to choose another and, if it is optional, to clear it
    component PathField: RowLayout {
        id: field
        property string path
        property bool optional: false
        signal choose()
        signal clear()

        Label {
            Layout.preferredWidth: fieldWidth
            text: field.path === "" ? (field.optional ? "None (optional)" : "Not chosen") : localPath(field.path)
            font.italic: field.path === ""
            elide: Text.ElideMiddle
        }
        Button {
            text: "Choose..."
            onClicked: field.choose()
        }
        Button {
            text: "Clear"
            visible: field.optional
            enabled: field.path !== ""
            onClicked: field.clear()
        }
    }

    GridLayout {
        columns: 2

        Label { text: "Insta360 folder" }
        PathField {
            path: insta360Path
            onChoose: insta360FolderDialog.open()
        }

        Label { text: "Instrument logs type" }
        ComboBox {
            id: logsTypeCombo
            textRole: "text"
            valueRole: "value"
            model: [{"text": "YDVR", "value": "YDVR"}, {"text": "Expedition", "value": "EXPEDITION"}]
        }

        Label { text: "Instrument logs folder" }
        PathField {
            path: nmeaPath
            onChoose: nmeaFolderDialog.open()
        }

        Label { text: "Course GPX" }
        PathField {
            path: gpxPath
            optional: true
            onChoose: gpxFileDialog.open()
            onClear: {
                gpxPath = ""
                gpxChosen = true
                readGpx()
            }
        }

        Label { text: "Route sailed" }
        ComboBox {
            id: routeCombo
            Layout.preferredWidth: fieldWidth
            textRole: "text"
            valueRole: "value"
            enabled: gpxLoaded
            // Without the file the project still has its course
            displayText: currentIndex >= 0 ? currentText : hasOldRoute && !gpxChosen ? currentRoute.routeName : ""
        }

        Label { text: "Start waypoint" }
        ComboBox {
            id: startCombo
            Layout.preferredWidth: fieldWidth
            enabled: gpxLoaded
            displayText: currentIndex >= 0 ? currentText : hasOldRoute && !gpxChosen ? currentRoute.startName : ""
        }

        Label {
            id: gpxError
            Layout.columnSpan: 2
            color: "#F16704"
            visible: text !== ""
        }

        Label {
            Layout.columnSpan: 2
            text: gpxPath === "" ? "The course is removed from the project."
                                 : "The course is imported again: marks you moved go back to their GPX positions."
            font.italic: true
            visible: hasOldRoute && importRoute
        }

        Label { text: "Race info folder" }
        PathField {
            path: raceInfoPath
            optional: true
            onChoose: raceInfoFolderDialog.open()
            onClear: raceInfoPath = ""
        }
        Item {}
        Label {
            text: "NOR, SI and results, for the narration"
            font.italic: true
        }

        CheckBox {
            id: ignoreCachedData
            Layout.columnSpan: 2
            text: newProject ? "Ignore cached data" : "Read the footage and logs again, ignoring cached data"
        }

        Label {
            Layout.columnSpan: 2
            text: "The footage and logs are read again. If the data differs, the races and chapters are "
                  + "made anew,\nand their notes for the narration are lost."
            font.italic: true
            visible: {
                if ( newProject || !settingsDialog.opened )
                    return false
                let s = raceModel.projectSettings()
                return insta360Path !== s.insta360Path || nmeaPath !== s.nmeaPath
                    || logsTypeCombo.currentValue !== s.logsType || ignoreCachedData.checked
            }
        }

        Label {
            id: errorText
            Layout.columnSpan: 2
            color: "#F16704"
            visible: text !== ""
        }
    }
}
