import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Layouts
import QtMultimedia
import sails
import QtQuick.Controls.Fusion

Rectangle {
    id: raceVideoRoot
    anchors.fill: parent
    clip: true
    required property var raceModel
    color: "#848282"

    // View direction of the reprojected 360 video, degrees
    property real viewYaw: 0
    property real viewPitch: 0
    property real viewRoll: 0
    property real viewHfov: 90
    readonly property real defaultHfov: 90
    readonly property real minHfov: 30
    readonly property real maxHfov: 150

    function loadView() {
        let v = raceModel.insta360View
        viewYaw = v.yaw
        viewPitch = v.pitch
        viewRoll = v.roll
        viewHfov = v.hfov
    }

    function commitView() {
        raceModel.setInsta360View(viewYaw, viewPitch, viewRoll, viewHfov)
    }

    Component.onCompleted: loadView()

    // Instrument index of the current video frame, for the sync readout
    property int currentIdx: -1

    function formatAngle(deg) {
        return isNaN(deg) ? "--" : (deg > 0 ? "+" : "") + deg.toFixed(1) + "°"
    }

    function addOffsetMs(ms) {
        raceModel.cameraUtcOffsetMs = raceModel.cameraUtcOffsetMs + ms
        syncStatusLabel.text = ""
    }

    // Set the offset so the current frame is at the gun time of the start chapter
    function gunIsNow() {
        let gunUtc = raceModel.gunUtcMs()
        let cameraUtc = mediaplayer.currentCameraUtcMs()
        if (gunUtc < 0) {
            syncStatusLabel.text = "Select a race with a Start chapter"
            return
        }
        if (cameraUtc < 0) {
            syncStatusLabel.text = "No video at this position"
            return
        }
        mediaplayer.pauseClip()
        raceModel.cameraUtcOffsetMs = gunUtc - cameraUtc
        syncStatusLabel.text = "Synced to the gun"
    }

    Connections {
        target: raceModel
        function onInsta360ViewChanged() { loadView() }
    }

    ClipMediaPlayer {
        id: mediaplayer
        model: raceModel

        audioOutput: AudioOutput {}
        videoOutput: videoOutput

        // Called by the player during the playback
        onRacePathIdxChanged: function (idx) {
            raceVideoRoot.currentIdx = idx
            model.seekToRacePathIdx(idx)
        }

        // Called by the player during the playback
        onPositionChanged: function () {
            // Update time label
            let posSt = new Date(position).toISOString().substring(14, 19)
            let durSt = new Date(duration).toISOString().substring(14, 19)

            clipPositionLabel.text = posSt + " / " + durSt
        }

        onErrorOccurred: function (error, errorString) {
            console.log('error=', error, 'errorString=', errorString)
        }

        onClipNameChanged: function (clipName) {
            clipNameLabel.text = clipName
        }

    }

    // Decodes the dual fisheye frame at its native size. It is not shown itself,
    // the shader below samples it and draws the flat view.
    VideoOutput {
        id: videoOutput
        width: 1664
        height: 832
        fillMode: VideoOutput.Stretch
    }

    ShaderEffectSource {
        id: videoTexture
        sourceItem: videoOutput
        hideSource: true
        live: true
        visible: false
    }

    ShaderEffect {
        id: flatView
        // 16:9, letterboxed in the pane
        width: Math.min(parent.width, parent.height * 16 / 9)
        height: width * 9 / 16
        anchors.centerIn: parent

        property variant source: videoTexture
        property real yaw: raceVideoRoot.viewYaw * Math.PI / 180
        property real pitch: raceVideoRoot.viewPitch * Math.PI / 180
        property real roll: raceVideoRoot.viewRoll * Math.PI / 180
        property real hfov: raceVideoRoot.viewHfov * Math.PI / 180
        property real aspect: width / height
        property real lensFov: 200 * Math.PI / 180

        fragmentShader: "qrc:/gui/shaders/dfisheye2flat.frag.qsb"

        // Drag to look around, wheel to zoom, double-click to reset
        MouseArea {
            anchors.fill: parent
            property point lastPos

            onPressed: function (mouse) { lastPos = Qt.point(mouse.x, mouse.y) }
            onPositionChanged: function (mouse) {
                let degPerPixel = raceVideoRoot.viewHfov / flatView.width
                let yaw = raceVideoRoot.viewYaw - (mouse.x - lastPos.x) * degPerPixel
                // Keep yaw in [-180, 180)
                raceVideoRoot.viewYaw = ((yaw + 180) % 360 + 360) % 360 - 180
                let pitch = raceVideoRoot.viewPitch + (mouse.y - lastPos.y) * degPerPixel
                raceVideoRoot.viewPitch = Math.max(-89, Math.min(89, pitch))
                lastPos = Qt.point(mouse.x, mouse.y)
            }
            onReleased: raceVideoRoot.commitView()
            onDoubleClicked: {
                raceVideoRoot.viewYaw = 0
                raceVideoRoot.viewPitch = 0
                raceVideoRoot.viewRoll = 0
                raceVideoRoot.viewHfov = raceVideoRoot.defaultHfov
                raceVideoRoot.commitView()
            }
            onWheel: function (wheel) {
                let hfov = raceVideoRoot.viewHfov - wheel.angleDelta.y / 120 * 5
                raceVideoRoot.viewHfov = Math.max(raceVideoRoot.minHfov, Math.min(raceVideoRoot.maxHfov, hfov))
                wheelCommitTimer.restart()
            }
        }
    }

    // Save the zoom once the wheel stops
    Timer {
        id: wheelCommitTimer
        interval: 500
        onTriggered: raceVideoRoot.commitView()
    }

    // Clip name and time on the top row, playback buttons centred below
    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 10
        spacing: 6

        // Sync panel: adjust the camera time offset while watching the instruments
        Rectangle {
            id: syncPanel
            visible: syncButton.checked
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: syncColumn.implicitWidth + 20
            implicitHeight: syncColumn.implicitHeight + 16
            radius: 6
            color: "#b0202020"

            ColumnLayout {
                id: syncColumn
                anchors.centerIn: parent
                spacing: 6

                Label {
                    Layout.alignment: Qt.AlignHCenter
                    font.pixelSize: 16
                    property var values: raceModel.getInstrValues(raceVideoRoot.currentIdx)
                    text: values.time + "    TWA " + raceVideoRoot.formatAngle(values.twa)
                          + "    AWA " + raceVideoRoot.formatAngle(values.awa)
                }

                // The gyro finds the time of each clip; the offset below is then a trim on top
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    CheckBox {
                        id: gyroSyncBox
                        text: "Sync by the camera's gyro"
                        enabled: raceModel.gyroSync.available
                        checked: raceModel.gyroSync.on
                        onToggled: {
                            raceModel.setGyroSync(checked)
                            checked = Qt.binding(() => raceModel.gyroSync.on)
                            syncStatusLabel.text = ""
                        }
                    }
                    Label { text: raceModel.gyroSync.message }
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Button { text: "-1s"; onClicked: raceVideoRoot.addOffsetMs(-1000) }
                    Button { text: "-0.1s"; onClicked: raceVideoRoot.addOffsetMs(-100) }
                    Label {
                        Layout.minimumWidth: 110
                        horizontalAlignment: Text.AlignHCenter
                        text: (raceModel.gyroSync.on ? "Trim " : "Offset ") + (raceModel.cameraUtcOffsetMs / 1000).toFixed(1) + " s"
                    }
                    Button { text: "+0.1s"; onClicked: raceVideoRoot.addOffsetMs(100) }
                    Button { text: "+1s"; onClicked: raceVideoRoot.addOffsetMs(1000) }
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Button {
                        text: "Gun is now"
                        visible: !raceModel.gyroSync.on
                        onClicked: raceVideoRoot.gunIsNow()
                    }
                    Button {
                        text: "Find the gun"
                        visible: raceModel.gyroSync.on
                        ToolTip.visible: hovered
                        ToolTip.text: "Moves the gun of the Start chapter to the signal heard in the video"
                        onClicked: syncStatusLabel.text = raceModel.findGun()
                    }
                    Label {
                        id: syncStatusLabel
                        text: ""
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true

            Label {
                id: clipNameLabel
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: ""
            }

            Label {
                id: clipPositionLabel
                text: ""
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter

            Button {
                text: "<<"
                onClicked: mediaplayer.moveByMs(-60 * 1000)
            }
            Button {
                text: "<"
                onClicked: mediaplayer.moveByMs(-1000)
            }
            Button {
                text: mediaplayer.playbackState ===  MediaPlayer.PlayingState ? qsTr("Pause") : qsTr("Play")
                onClicked: {
                    switch(mediaplayer.playbackState) {
                        case MediaPlayer.PlayingState: mediaplayer.pauseClip(); break;
                        case MediaPlayer.PausedState: mediaplayer.playClip(); break;
                        case MediaPlayer.StoppedState: mediaplayer.playClip(); break;
                    }
                }
            }
            Button {
                text: ">"
                onClicked: mediaplayer.moveByMs(1000)
            }
            Button {
                text: ">>"
                onClicked: mediaplayer.moveByMs(60 * 1000)
            }
            Button {
                id: syncButton
                text: "Sync"
                checkable: true
            }
        }
    }

    function seekTo(idx) {
        mediaplayer.seekTo(idx)
    }

}
