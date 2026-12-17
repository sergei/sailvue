import QtQuick
import QtQuick.Dialogs
import sails

// A file dialog that opens where it was last used (per settingsKey, kept between sessions).
// If that folder is gone, it opens in the closest parent that still exists.
//
// It makes a new native FileDialog for each open(): Qt applies currentFolder only on a dialog's
// first show, and on macOS every later show reopens in that first folder.
// A QtObject rather than an Item, so it doesn't count as content where it's declared (e.g. in a Popup).
// The native dialog finds its window through the QObject parents.
QtObject {
    id: root
    required property string settingsKey
    property string title
    property bool visible: false   // Unused: the native dialog shows only on open()
    property var nameFilters: []
    property int fileMode: FileDialog.OpenFile
    property string defaultSuffix: ""

    // Set when the user accepts, before accepted() is emitted
    property url selectedFile
    property url currentFile     // Same as selectedFile

    signal accepted()
    signal rejected()

    function open() {
        let dialog = dialogComponent.createObject(root, {
            "title": title,
            "nameFilters": nameFilters,
            "fileMode": fileMode,
            "defaultSuffix": defaultSuffix,
            "currentFolder": DialogFolders.folder(settingsKey)
        })
        dialog.open()
    }

    property Component dialogComponent: Component {
        FileDialog {
            id: dialog
            onAccepted: {
                root.selectedFile = selectedFile
                root.currentFile = selectedFile
                DialogFolders.rememberFile(root.settingsKey, selectedFile)
                dialog.destroy()
                root.accepted()
            }
            onRejected: {
                dialog.destroy()
                root.rejected()
            }
        }
    }
}
