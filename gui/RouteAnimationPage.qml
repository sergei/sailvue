import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// A step of Make video: duration and map rotation of the route animation with a preview of the first frame, then render
Item {
    id: routeAnimationPage

    required property var raceModel

    function leave() {
        previewTimer.stop()
        return true
    }

    // The clip goes to 30-ROUTE/route.mov in the project's produce folder
    function run() {
        previewTimer.stop()
        raceModel.setRouteAnimation(duration.value, rotation.value)
        raceModel.makeRouteAnimation(raceModel.produceFolder)
    }

    function activate() {
        if ( !raceModel.route.hasRoute )
            return
        let route = raceModel.route
        duration.value = Math.round(route.durationSec)
        rotation.value = Math.round(route.rotationDeg)
        routeName.text = route.routeName + "  (start: " + route.startName + ", " + (route.points.length - 1) + " legs)"
        currents.load(route.currents)
        currents.note = route.hasGun ? "" : "No currents without the gun time: add a start chapter to the race"
        requestPreview()
    }

    function requestPreview() {
        previewStatus.text = "Loading imagery..."
        raceModel.setRouteAnimation(duration.value, rotation.value)
        raceModel.previewRouteAnimation()
    }

    Connections {
        target: raceModel
        function onRoutePreviewReady(pngUrl, message) {
            if ( pngUrl !== "" )
                preview.source = pngUrl
            previewStatus.text = message
        }
    }

    // Wait until the user stops changing values before rendering a preview
    Timer {
        id: previewTimer
        interval: 600
        onTriggered: requestPreview()
    }

    // Scrolls when the window is too small for it
    ScrollView {
        id: scroll
        clip: true
        contentWidth: content.implicitWidth
        contentHeight: content.implicitHeight
        anchors.fill: parent
        enabled: raceModel.route.hasRoute

    ColumnLayout {
        id: content
        Label { id: routeName; font.bold: true }

        Image {
            id: preview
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
        Label {
            id: previewStatus
            color: "#F2C356"
        }

        GridLayout {
            columns: 3

            Label { text: "Duration (s)" }
            SpinBox {
                id: duration
                from: 5; to: 120; editable: true
                onValueModified: previewTimer.restart()
            }
            Item { Layout.fillWidth: true }

            Label { text: "Up is (° true)" }
            SpinBox {
                id: rotation
                from: 0; to: 359; stepSize: 5; editable: true; wrap: true
                onValueModified: previewTimer.restart()
            }
            Button {
                text: "North up"
                onClicked: { rotation.value = 0; previewTimer.restart() }
            }
        }

        CurrentsSettings {
            id: currents
            raceModel: routeAnimationPage.raceModel
            onEdited: function (style) {
                raceModel.setRouteCurrents(style)
                previewTimer.restart()
            }
            onDownloaded: previewTimer.restart()
        }
        Label {
            text: "The currents are those met by a boat leaving at the gun and making 5 kn VMC along the course"
            color: "#a0a0a0"
            visible: currents.style.show
        }
    }
    }
}
