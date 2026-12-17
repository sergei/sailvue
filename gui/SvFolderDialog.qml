import QtQuick
import QtQuick.Dialogs
import sails

// A folder dialog that opens where it was last used (per settingsKey, kept between sessions).
// If that folder is gone, it opens in the closest parent that still exists.
//
// It makes a new native FolderDialog for each open(): Qt applies currentFolder only on a dialog's
// first show, and on macOS every later show reopens in that first folder.
// A QtObject rather than an Item, so it doesn't count as content where it's declared (e.g. in a Popup).
// The native dialog finds its window through the QObject parents.
QtObject {
    id: root
    required property string settingsKey
    property string title
    property bool visible: false   // Unused: the native dialog shows only on open()

    // Set when the user accepts, before accepted() is emitted; kept after the dialog closes
    property url selectedFolder

    signal accepted()
    signal rejected()

    function open() {
        let dialog = dialogComponent.createObject(root, {
            "title": title,
            "currentFolder": DialogFolders.folder(settingsKey)
        })
        dialog.open()
    }

    property Component dialogComponent: Component {
        FolderDialog {
            id: dialog
            onAccepted: {
                root.selectedFolder = selectedFolder
                DialogFolders.rememberFolder(root.settingsKey, selectedFolder)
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
