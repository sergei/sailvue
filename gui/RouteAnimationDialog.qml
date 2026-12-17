import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// Make route animation: duration and map rotation with a preview of the first frame, then render
Dialog {
    id: routeAnimationDialog
    title: "Make route animation"
    modal: true
    anchors.centerIn: Overlay.overlay

    required property var raceModel
    property url produceFolder

    // Emitted with the produce folder chosen for the clip
    signal produceFolderChosen(url folder)

    standardButtons: Dialog.Close

    onOpened: {
        let route = raceModel.route
        duration.value = Math.round(route.durationSec)
        rotation.value = Math.round(route.rotationDeg)
        routeName.text = route.routeName + "  (start: " + route.startName + ", " + (route.points.length - 1) + " legs)"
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

    FolderDialog {
        id: produceFolderDialog
        title: "Select produce folder: the clip goes to 30-ROUTE/route.mov"
        currentFolder: produceFolder
        onAccepted: {
            produceFolderChosen(selectedFolder)
            raceModel.setRouteAnimation(duration.value, rotation.value)
            raceModel.makeRouteAnimation(selectedFolder)
            routeAnimationDialog.close()
        }
    }

    ColumnLayout {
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

        Button {
            text: "Render..."
            Layout.alignment: Qt.AlignRight
            onClicked: produceFolderDialog.open()
        }
    }
}
