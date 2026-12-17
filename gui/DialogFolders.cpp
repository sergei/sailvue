#include <filesystem>
#include <QSettings>
#include <QStandardPaths>
#include "DialogFolders.h"
#include "utils/PathUtils.h"

static QString settingsKey(const QString &key) {
    return "dialogFolders/" + key;
}

QUrl DialogFolders::folder(const QString &key) const {
    std::filesystem::path documents =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation).toStdString();
    QString stored = QSettings().value(settingsKey(key), "").toString();
    auto folder = existingFolder(stored.toStdString(), documents);
    return QUrl::fromLocalFile(QString::fromStdString(folder.string()));
}

void DialogFolders::rememberFile(const QString &key, const QUrl &file) {
    if (!file.isLocalFile()) return;
    auto parent = std::filesystem::path(file.toLocalFile().toStdString()).parent_path();
    QSettings().setValue(settingsKey(key), QString::fromStdString(parent.string()));
}

void DialogFolders::rememberFolder(const QString &key, const QUrl &folder) {
    if (!folder.isLocalFile()) return;
    QSettings().setValue(settingsKey(key), folder.toLocalFile());
}
