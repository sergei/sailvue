#ifndef SAILVUE_DIALOGFOLDERS_H
#define SAILVUE_DIALOGFOLDERS_H

#include <QObject>
#include <QUrl>
#include <qqml.h>

// Remembers, per dialog, the folder it was last used in (stored in the app settings).
// Used by SvFileDialog and SvFolderDialog, which make a new native dialog for each open.
class DialogFolders : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit DialogFolders(QObject *parent = nullptr) : QObject(parent) {}

    // The folder to open the dialog in: the remembered one, or its closest existing parent,
    // or Documents if nothing is remembered or nothing of it exists any more
    Q_INVOKABLE QUrl folder(const QString &key) const;
    // Remembers the folder of a chosen file, or a chosen folder itself
    Q_INVOKABLE void rememberFile(const QString &key, const QUrl &file);
    Q_INVOKABLE void rememberFolder(const QString &key, const QUrl &folder);
};

#endif //SAILVUE_DIALOGFOLDERS_H
