import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// Import route from GPX: pick the file, then the route that was sailed and its start waypoint
Dialog {
    id: routeImportDialog
    title: "Import route from GPX"
    modal: true
    anchors.centerIn: Overlay.overlay
    closePolicy: Dialog.NoAutoClose

    required property var raceModel

    property bool gpxLoaded: false

    standardButtons: Dialog.Cancel

    onOpened: {
        gpxLoaded = false
        gpxPath.text = ""
        errorText.text = ""
        routeCombo.model = []
        startCombo.model = []
        gpxFileDialog.open()
    }

    // Closes only if the import worked, otherwise shows the error
    function importRoute() {
        let error = raceModel.importRoute(routeCombo.currentValue, startCombo.currentText)
        if ( error === "" )
            close()
        else
            errorText.text = error
    }

    SvFileDialog {
        id: gpxFileDialog
        settingsKey: "importGpx"
        title: "Choose a GPX file with routes and waypoints"
        fileMode: FileDialog.OpenFile
        nameFilters: ["GPX files (*.gpx)", "All files (*)"]
        onAccepted: {
            let gpx = raceModel.readGpx(selectedFile)
            gpxPath.text = selectedFile.toString().replace("file://", "")
            errorText.text = gpx.error
            gpxLoaded = gpx.error === ""
            let routes = []
            for (let r of gpx.routes) {
                routes.push({"text": r.name + " (" + r.points + " points)", "value": r.name})
            }
            routeCombo.model = routes
            startCombo.model = gpx.waypoints
            // Preselect the current route and start, if the file has them
            let current = raceModel.route
            if ( current.hasRoute ) {
                let ri = routeCombo.indexOfValue(current.routeName)
                if ( ri >= 0 ) routeCombo.currentIndex = ri
                let si = startCombo.find(current.startName)
                if ( si >= 0 ) startCombo.currentIndex = si
            }
        }
    }

    GridLayout {
        columns: 2

        Label { text: "GPX file" }
        RowLayout {
            Label {
                id: gpxPath
                Layout.preferredWidth: 360
                elide: Text.ElideMiddle
            }
            Button {
                text: "Choose..."
                onClicked: gpxFileDialog.open()
            }
        }

        Label { text: "Route sailed" }
        ComboBox {
            id: routeCombo
            Layout.preferredWidth: 360
            textRole: "text"
            valueRole: "value"
            enabled: gpxLoaded
        }

        Label { text: "Start waypoint" }
        ComboBox {
            id: startCombo
            Layout.preferredWidth: 360
            enabled: gpxLoaded
        }

        Label {
            Layout.columnSpan: 2
            text: "Routes don't include the start: it is added before the route's first point."
            font.italic: true
        }

        Label {
            id: errorText
            Layout.columnSpan: 2
            color: "#F16704"
            visible: text !== ""
        }

        Button {
            Layout.columnSpan: 2
            Layout.alignment: Qt.AlignRight
            text: "Import"
            enabled: gpxLoaded && routeCombo.currentIndex >= 0 && startCombo.currentIndex >= 0
            onClicked: importRoute()
        }
    }
}
