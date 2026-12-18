import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Fusion

// Tidal current particles of a map clip (CurrentStyle as JSON), the Tidetech API key and the forecast download.
// Shared by the route and the race animation dialogs.
ColumnLayout {
    id: currentsSettings

    required property var raceModel
    // CurrentStyle::toJson(); set it when the dialog opens
    property var style: ({"show": false, "color": "#B3FFFFFF", "density": 1, "speed": 1})
    // Why the clip has no currents, shown in place of the download status (e.g. no gun)
    property string note: ""

    // The user changed the style: save it and preview again
    signal edited(var style)
    // A forecast was downloaded: preview again
    signal downloaded()

    function load(s) {
        style = Object.assign({"show": false, "color": "#B3FFFFFF", "density": 1, "speed": 1}, s || {})
        density.value = Math.round(style.density * 100)
        speed.value = Math.round(style.speed * 100)
        apiKey.text = raceModel.tidetechApiKey()
        archive.text = decodeURIComponent(raceModel.currentsArchive().replace(/^file:\/\//, ""))
    }

    function changed() {
        style = Object.assign({}, style)
        edited(style)
    }

    function colorString(c) {
        let hex = v => Math.round(v * 255).toString(16).padStart(2, "0").toUpperCase()
        return "#" + (c.a < 1 ? hex(c.a) : "") + hex(c.r) + hex(c.g) + hex(c.b)
    }

    Connections {
        target: raceModel
        function onCurrentsDownloaded(message) {
            downloadButton.enabled = true
            downloadStatus.text = message
            currentsSettings.downloaded()
        }
    }

    SvFolderDialog {
        id: archiveDialog
        settingsKey: "currentsArchive"
        title: "Folder of daily Tidetech forecasts (<dataset>-YYYY-MM-DD-HH.grb)"
        onAccepted: {
            raceModel.setCurrentsArchive(selectedFolder)
            archive.text = decodeURIComponent(raceModel.currentsArchive().replace(/^file:\/\//, ""))
            currentsSettings.downloaded()
        }
    }

    ColorDialog {
        id: colorDialog
        options: ColorDialog.ShowAlphaChannel
        onAccepted: {
            style.color = colorString(selectedColor)
            changed()
        }
    }

    Label { text: "Tidal currents"; font.bold: true }
    RowLayout {
        CheckBox {
            text: "Show"
            checked: style.show
            ToolTip.visible: hovered
            ToolTip.text: "Particles drifting with the tidal current, from the Tidetech model"
            onToggled: {
                style.show = checked
                changed()
            }
        }
        Button {
            implicitWidth: 40
            background: Rectangle { color: style.color || "#B3FFFFFF"; radius: 4; border.color: "#5b5a5a" }
            ToolTip.visible: hovered
            ToolTip.text: "Color and transparency"
            onClicked: {
                colorDialog.selectedColor = style.color
                colorDialog.open()
            }
        }
        Label { text: Math.round(Qt.color(style.color || "#B3FFFFFF").a * 100) + "%"; Layout.preferredWidth: 40 }
        Label { text: "Density (%)" }
        SpinBox {
            id: density
            from: 10; to: 500; stepSize: 10; editable: true
            ToolTip.visible: hovered
            ToolTip.text: "Number of particles"
            onValueModified: {
                style.density = value / 100
                changed()
            }
        }
        Label { text: "Speed (%)" }
        SpinBox {
            id: speed
            from: 10; to: 1000; stepSize: 10; editable: true
            ToolTip.visible: hovered
            ToolTip.text: "How fast the particles move on screen; a stronger current is always faster"
            onValueModified: {
                style.speed = value / 100
                changed()
            }
        }
    }
    RowLayout {
        Label { text: "Tidetech API key" }
        TextField {
            id: apiKey
            Layout.preferredWidth: 300
            echoMode: TextInput.PasswordEchoOnEdit
            placeholderText: "from tidetechmarinedata.com"
            onEditingFinished: raceModel.setTidetechApiKey(text)
        }
        Button {
            id: downloadButton
            text: "Download forecast"
            ToolTip.visible: hovered
            ToolTip.text: "Tidetech gives only the forecast from 00:00 UTC today for five days.\n" +
                          "Download it on race day (or up to four days before): every download is kept."
            onClicked: {
                raceModel.setTidetechApiKey(apiKey.text)
                enabled = false
                downloadStatus.text = "Downloading..."
                raceModel.downloadCurrents()
            }
        }
    }
    RowLayout {
        Label { text: "Forecast archive" }
        Label {
            id: archive
            Layout.preferredWidth: 300
            elide: Text.ElideMiddle
            color: text === "" ? "#a0a0a0" : palette.text
            text: ""
            ToolTip.visible: archiveMouse.containsMouse && text !== ""
            ToolTip.text: text
            MouseArea { id: archiveMouse; anchors.fill: parent; hoverEnabled: true }
        }
        Button {
            text: "Choose..."
            ToolTip.visible: hovered
            ToolTip.text: "Whole forecasts downloaded earlier, one file a day: past races take the newest one issued on or before race day"
            onClicked: archiveDialog.open()
        }
    }
    Label {
        id: downloadStatus
        Layout.maximumWidth: 640
        wrapMode: Text.Wrap
        color: "#a0a0a0"
        visible: text !== ""
    }
    Label {
        text: note
        Layout.maximumWidth: 640
        wrapMode: Text.Wrap
        color: "#F2C356"
        visible: note !== "" && style.show
    }
}
