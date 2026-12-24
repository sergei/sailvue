import QtCore
import QtQuick
import QtQuick.Dialogs
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Layouts
import QtPositioning
import QtLocation
import QtMultimedia
import QtQuick.Controls.Fusion
import sails

ApplicationWindow {
    id: app

    visible: true
    title: raceTreeModel.projectName + (raceTreeModel.isDirty ? "*" : "")
    width: videoArea.implicitWidth + sideBar.implicitWidth + mapArea.implicitWidth
    height: 800

    property ApplicationWindow appWindow : app


    property bool quitUnsaved: false     // The user said not to save
    property bool quitOnceSaved: false   // "Save" when quitting: goes on when the file is written

    onClosing: function (close) {
        close.accepted = wizard.finishPage()
        if ( close.accepted && raceTreeModel.isDirty && !quitUnsaved ) {
            close.accepted = false
            unsavedDialog.open()
        }
    }

    // --------------------------------------------------
    // Functions
    // --------------------------------------------------

    // A project without a file yet asks for one
    function saveProject() {
        if ( !wizard.keepEdits() ) {
            quitOnceSaved = false
            return
        }
        if ( raceTreeModel.projectName === "Untitled" ) {
            projectSaveAsFileDialog.open()
            return
        }
        raceTreeModel.save()
        projectSaved()
    }

    function projectSaved() {
        let quit = quitOnceSaved
        quitOnceSaved = false
        if ( raceTreeModel.isDirty ) {
            notSavedDialog.open()
        } else if ( quit ) {
            Qt.quit()
        }
    }

    // Make video shows what became of its own jobs
    function jobFinished(message) {
        if ( wizard.visible ) {
            wizard.jobDone(message)
        } else {
            finishedDialogText.text = message
            finishedDialog.open()
        }
    }

    // --------------------------------------------------
    // Models
    // --------------------------------------------------
    RaceTreeModel {
        id: raceTreeModel

        // Reading data from files
        onProgressStatus: function (state, progress) {
            progressBar.value = progress
            progressText.text = state
        }

        onLoadStarted: function () {
            fileProgressDialog.open()
        }

        // All data read
        onLoadFinished: function () {
            fileProgressDialog.close()
            raceTreeModel.seekToRacePathIdx(0)
            raceVideo.seekTo(0)
            if ( projectSettingsDialog.wizardNext ) {
                projectSettingsDialog.wizardNext = false
                // Once the race is selected, which is next
                Qt.callLater(() => { if ( raceTreeModel.isRaceSelected() || raceTreeModel.isChapterSelected() ) wizard.openAt("") })
            }
        }

        onFullPathReady: function (raceGeoPath) {
            raceMap.onFullPathReady(raceGeoPath)

            raceTimeLine.raceLength = raceGeoPath.path.length
            raceTimeLine.raceStartidx = 0
        }

        onRacePathIdxChanged: function (racePathIdx) {
            // Set the position marker on the map
            raceMap.onRacePathIdxChanged(racePathIdx)

            // Update timeline
            raceTimeLine.onRacePathIdxChanged(racePathIdx)
        }

        onRaceSelected : function (raceName, startIdx, endIdx) {
            raceMap.onRaceSelected(startIdx, endIdx)
            raceTimeLine.onRaceSelected(startIdx, endIdx)
            raceVideo.seekTo(startIdx)
            raceTreeModel.seekToRacePathIdx(startIdx)
        }

        onRaceUnSelected : function () {
            raceMap.onRaceUnSelected()
        }

        onChapterSelected : function (uuid, chapterName, chapterType, startIdx, endIdx, gunIdx) {
            raceMap.onChapterSelected(uuid, chapterName, chapterType, startIdx, endIdx, gunIdx)
            // Update time after race map, since race map depends on race timeline
            raceTimeLine.onChapterSelected(uuid, chapterName, chapterType, startIdx, endIdx, gunIdx)

            if ( (chapterType === ChapterTypes.START || chapterType === ChapterTypes.MARK_ROUNDING || chapterType === ChapterTypes.FINISH) && gunIdx > 0 ) {
                raceVideo.seekTo(gunIdx)
                raceTreeModel.seekToRacePathIdx(gunIdx)
            } else{
                raceVideo.seekTo(startIdx)
                raceTreeModel.seekToRacePathIdx(startIdx)
            }
        }

        onChapterUnSelected : function (uuid) {
            raceTimeLine.onChapterUnSelected(uuid)
        }

        onChapterAdded : function (uuid, chapterName, chapterType, startIdx, endIdx, gunIdx) {
            raceMap.onChapterAdded(uuid, chapterName, chapterType, startIdx, endIdx, gunIdx)
        }

        onChapterUpdated: function (uuid, chapterName, chapterType, startIdx, endIdx, gunIdx) {
            raceTimeLine.onChapterSelected(uuid, chapterName, chapterType, startIdx, endIdx, gunIdx)
            raceMap.updateChapter(uuid, chapterName, chapterType, startIdx, endIdx, gunIdx)
        }

        onChapterDeleted : function (uuid) {
            raceTimeLine.onChapterDeleted(uuid)
            raceMap.onChapterDeleted(uuid)
        }

        onExportStarted: function () {
            fileProgressDialog.open()
        }

        onExportFinished: function (message) {
            fileProgressDialog.close()
            jobFinished(message)
        }

        onRouteChanged: function () {
            raceMap.showRoute(raceTreeModel.route)
        }

        onExportPremiereStarted: function () {
            fileProgressDialog.open()
        }

        onExportPremiereFinished: function (message, manifestPath) {
            fileProgressDialog.close()
            jobFinished(message)
        }

    }


    // --------------------------------------------------
    // Views
    // --------------------------------------------------

    // --------------------------------------------------
    // Menus
    // --------------------------------------------------

    menuBar: MenuBar {
        Menu {
            title: qsTr("&File")
            Action {
                text: qsTr("&New Project...")
                onTriggered: if ( wizard.finishPage() ) projectSettingsDialog.openNew()
            }
            Action {
                text: qsTr("&Open project...")
                onTriggered: if ( wizard.finishPage() ) projectOpenDialog.open()
            }
            Action {
                text: qsTr("Project se&ttings...")
                onTriggered: if ( wizard.finishPage() ) projectSettingsDialog.openEdit()
                enabled: raceTreeModel.projectName !== "Untitled" || raceTreeModel.insta360Path !== ""
            }
            Action {
                text: qsTr("&Save project (⌘S)")
                shortcut: "Ctrl+S"   // Cmd-S on a Mac
                onTriggered: saveProject()
                enabled: raceTreeModel.isDirty || wizard.visible
            }
            Action {
                text: qsTr("Save project &As...")
                onTriggered: projectSaveAsFileDialog.open()
                enabled: raceTreeModel.isDirty
            }

            Action {
                text: qsTr("Make &video...")
                onTriggered: wizard.openAt("")
                enabled: raceTreeModel.projectName !== "Untitled" || raceTreeModel.insta360Path !== ""
            }

            MenuSeparator { }

            Action {
                text: qsTr("Export &CSV...")
                onTriggered: statsFileDialog.open()
                enabled: raceTreeModel.projectName !== "Untitled"
            }

            Action {
                text: qsTr("Export &GPX...")
                onTriggered: gpxFileDialog.open()
                enabled: raceTreeModel.projectName !== "Untitled"
            }

            Action {
                text: qsTr("Export Expedition (&CSV)...")
                onTriggered: expeditionCsvFileDialog.open()
                enabled: raceTreeModel.projectName !== "Untitled"
            }

            MenuSeparator { }
            Action {
                text: qsTr("&Quit")
                onTriggered: Qt.quit()
            }
        }
        Menu {
            title: qsTr("&Edit")
            delegate: MenuItem {
                id: control

                contentItem: Item {
                    anchors.centerIn: parent

                    Text {
                        text: control.text
                        anchors.left: parent.left
                        color: "white"
                    }

                    Text {
                        text: control.action.shortcut
                        anchors.right: parent.right
                        color: "white"
                    }
                }
            }

            Action {
                text: qsTr("Chapter In -10 sec")
                shortcut: "a"
                onTriggered: moveChapterStartIdx(-10000)
            }
            Action {
                text: qsTr("Chapter In -1 sec")
                shortcut: "z"
                onTriggered: moveChapterStartIdx(-1000)
            }
            Action {
                text: qsTr("Chapter In +1 sec")
                shortcut: "x"
                onTriggered: moveChapterStartIdx(1000)
            }
            Action {
                text: qsTr("Chapter In +10 sec")
                shortcut: "s"
                onTriggered: moveChapterStartIdx(10000)
            }

            MenuSeparator {
                padding: 0
                topPadding: 12
                bottomPadding: 12
                contentItem: Rectangle {
                    implicitWidth: 200
                    implicitHeight: 1
                    color: "#1E000000"
                }
            }

            Action {
                text: qsTr("Chapter Out -10 sec")
                shortcut: ";"
                onTriggered: moveChapterEndIdx(-10000)
            }
            Action {
                text: qsTr("Chapter Out -1 sec")
                shortcut: "."
                onTriggered: moveChapterEndIdx(-1000)
            }
            Action {
                text: qsTr("Chapter Out +1 sec")
                shortcut: "/"
                onTriggered: moveChapterEndIdx(1000)
            }
            Action {
                text: qsTr("Chapter Out +10 sec")
                shortcut: "'"
                onTriggered: moveChapterEndIdx(10000)
            }

            MenuSeparator {
                padding: 0
                topPadding: 12
                bottomPadding: 12
                contentItem: Rectangle {
                    implicitWidth: 200
                    implicitHeight: 1
                    color: "#1E000000"
                }
            }

            Action {
                text: qsTr("Chapter Gun -10 sec")
                shortcut: "d"
                onTriggered: moveChapterGunIdx(-10000)
            }
            Action {
                text: qsTr("Chapter Gun -1 sec")
                shortcut: "c"
                onTriggered: moveChapterGunIdx(-1000)
            }
            Action {
                text: qsTr("Chapter Gun +1 sec")
                shortcut: "f"
                onTriggered: moveChapterGunIdx(1000)
            }
            Action {
                text: qsTr("Chapter Gun +10 sec")
                shortcut: "v"
                onTriggered: moveChapterGunIdx(10000)
            }

        }
        Menu {
            title: qsTr("&Tools")
            Action {
                text: qsTr("&Options...")
                onTriggered: options.open()
            }
        }
        Menu {
            title: qsTr("&Help")
            Action {
                text: qsTr("&About sailvue...")
                onTriggered: aboutDialog.open()
            }
        }
    }

    // --------------------------------------------------
    // File dialogs
    // --------------------------------------------------


    ProjectSettingsDialog {
        id: projectSettingsDialog
        raceModel: raceTreeModel
    }

    SvFileDialog {
        id: projectOpenDialog
        settingsKey: "openProject"
        visible: false
        title: "Open project file"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Project files (*.json)"]
        onAccepted: {
            raceTreeModel.load(currentFile)
        }
    }

    SvFileDialog {
        id: projectSaveAsFileDialog
        settingsKey: "saveProject"
        visible: false
        title: "Save project file"
        fileMode: FileDialog.SaveFile
        nameFilters: ["Project files (*.json)"]
        onAccepted: {
            raceTreeModel.saveAs(currentFile)
            projectSaved()
        }
        onRejected: quitOnceSaved = false
    }

    SvFileDialog {
        id: statsFileDialog
        settingsKey: "exportStats"
        visible: false
        title: "Export stats CSV file"
        fileMode: FileDialog.SaveFile
        nameFilters: ["Stat files (*.csv)"]
        onAccepted: {
            raceTreeModel.exportStats(raceTreeModel.polarPath, currentFile)
        }
    }

    SvFileDialog {
        id: gpxFileDialog
        settingsKey: "exportGpx"
        visible: false
        title: "Export GPX file"
        fileMode: FileDialog.SaveFile
        nameFilters: ["GPX files (*.gpx)"]
        onAccepted: {
            raceTreeModel.exportGpx(currentFile)
        }
    }

    SvFileDialog {
        id: expeditionCsvFileDialog
        settingsKey: "exportExpedition"
        visible: false
        title: "Export Expedition file"
        fileMode: FileDialog.SaveFile
        nameFilters: ["Expedition files (*.csv)"]
        onAccepted: {
            raceTreeModel.exportExpeditionCsvSignal(currentFile)
        }
    }

    MakeVideoWizard {
        id: wizard
        raceModel: raceTreeModel
        runAutoChapters: () => raceTreeView.runAutoChapters()
        working: fileProgressDialog.visible
        workText: progressText.text
        workPercent: progressBar.value
        onSaveProjectWanted: projectSaveAsFileDialog.open()
        onSaveWanted: saveProject()
    }

    // --------------------------------------------------
    // Progress dialogs
    // --------------------------------------------------


    Dialog {
        id: fileProgressDialog
        anchors.centerIn: Overlay.overlay
        title: "Processing data"
        modal: true
        closePolicy : Dialog.NoAutoClose
        contentItem: ColumnLayout {
            Text {
                id: progressText
                Layout.alignment: Qt.AlignCenter
                text: "Processing data..."
                color: "white"
            }
            ProgressBar {
                id: progressBar
                Layout.alignment: Qt.AlignLeft | Qt.AlignRight
                anchors.margins: 20
                from: 0
                to: 100
                value: 50
            }
        }
        standardButtons: Dialog.Cancel
        onRejected: {
            raceTreeModel.stopDataProcessing()
        }
    }

    Dialog {
        id: finishedDialog
        anchors.centerIn: Overlay.overlay
        title: "Done"
        modal: true
        contentItem: ColumnLayout {
            Text {
                id: finishedDialogText
                Layout.alignment: Qt.AlignCenter
                text: "Done"
                color: "white"
            }
        }
        standardButtons: Dialog.Ok
        onAccepted: {
            close()
        }
    }

    // On quitting. A click on Save or Don't save closes it first, so the window can close.
    Dialog {
        id: unsavedDialog
        objectName: "unsavedDialog"
        anchors.centerIn: Overlay.overlay
        title: "Save the project?"
        modal: true
        closePolicy: Dialog.CloseOnEscape
        contentItem: Label {
            text: raceTreeModel.projectName.replace(/^.*\//, "") + " has changes that are not saved."
        }
        footer: DialogButtonBox {
            Button {
                text: "Don't save"
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    unsavedDialog.close()
                    quitUnsaved = true
                    Qt.quit()
                }
            }
            Button {
                text: "Cancel"
                onClicked: unsavedDialog.close()
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: "Save"
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                onClicked: {
                    unsavedDialog.close()
                    quitOnceSaved = true
                    saveProject()
                }
            }
        }
    }

    Dialog {
        id: notSavedDialog
        anchors.centerIn: Overlay.overlay
        title: "Not saved"
        modal: true
        contentItem: Label {
            text: "The project could not be written. Try Save project As with another folder."
        }
        standardButtons: Dialog.Ok
    }

    Options {
        id: options
    }

    Dialog {
        id: aboutDialog
        visible: false
        title: qsTr("About")

        Label {
            text: "GIT hash: " + raceTreeModel.gitHash
        }
    }

    // --------------------------------------------------
    // Widgets
    // --------------------------------------------------
    SplitView {
        id: mainSplitView
        anchors.fill: parent
        orientation: Qt.Vertical

        Rectangle {
            id: topPane
            SplitView.minimumHeight: 100
            SplitView.fillHeight: true

            SplitView {
                id: mapVideoSplitView
                anchors.fill: parent
                orientation: Qt.Horizontal

                Rectangle {
                    id: sideBar
                    SplitView.minimumWidth: 320
                    implicitWidth: 480
                    SplitView.fillWidth: false
                    color: "#848282"

                    RaceTreeView {
                        id: raceTreeView
                        raceModel: raceTreeModel
                        onStepWanted: key => wizard.openAt(key)
                    }

                }

                Rectangle {
                    id: mapArea
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 200
                    implicitWidth: 640
                    color: "#5b5a5a"

                    RaceMap {
                        id: raceMap
                        model: raceTreeModel
                    }
                }

                Rectangle {
                    id: videoArea
                    SplitView.fillWidth: false
                    SplitView.minimumWidth: 200
                    implicitWidth: 640
                    color: "#848282"

                    RaceVideo {
                        id: raceVideo
                        raceModel: raceTreeModel
                    }
                }
            }
        }

        Rectangle {
            id: bottomPane
            SplitView.minimumHeight: 100
            implicitHeight: 150
            SplitView.fillHeight: false
            color: "#5b5a5a"

            RaceTimeLine {
                id: raceTimeLine
                model: raceTreeModel
                player: raceVideo

                onChapterStartIdxChanged: {
                    let idx = Math.round(chapterStartIdx)
                    broadcastChapterStartIdx(idx)
                }

                onChapterEndIdxChanged: {
                    let idx = Math.round(chapterEndIdx)
                    broadcastChapterEndIdx(idx)
                }

                onChapterGunIdxChanged: {
                    let idx = Math.round(chapterGunIdx)
                    broadcastChapterGunIdx(idx)
                }
            }
        }
    }

    function moveChapterStartIdx(ms) {
        raceTimeLine.chapterStartIdx = raceTreeModel.moveIdxByMs(raceTimeLine.chapterStartIdx, ms)
    }
    function moveChapterEndIdx(ms) {
        raceTimeLine.chapterEndIdx = raceTreeModel.moveIdxByMs(raceTimeLine.chapterEndIdx, ms)
    }
    function moveChapterGunIdx(ms) {
        let gunIdx = raceTimeLine.chapterGunIdx > 0 ? raceTimeLine.chapterGunIdx : raceTimeLine.chapterEndIdx
        raceTimeLine.chapterGunIdx = raceTreeModel.moveIdxByMs(gunIdx, ms)
    }

    function broadcastChapterStartIdx(idx) {
        raceMap.onSelectedChapterStartIdxChanged(idx)
        raceTreeModel.seekToRacePathIdx(idx)
        raceTreeModel.updateChapterStartIdx(idx)
        raceVideo.seekTo(idx)
    }

    function broadcastChapterEndIdx(idx) {
        raceMap.onSelectedChapterEndIdxChanged(idx)
        raceTreeModel.seekToRacePathIdx(idx)
        raceTreeModel.updateChapterEndIdx(idx)
        raceVideo.seekTo(idx)
    }
    function broadcastChapterGunIdx(idx) {
        // A finish whose time is not set
        if ( idx <= 0 )
            return
        raceMap.onSelectedChapterGunIdxChanged(idx)
        raceTreeModel.seekToRacePathIdx(idx)
        raceTreeModel.updateChapterGunIdx(idx)
        raceVideo.seekTo(idx)
    }




}
