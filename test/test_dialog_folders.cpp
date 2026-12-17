#include <filesystem>
#include <gtest/gtest.h>
#include <QCoreApplication>
#include <QSettings>
#include <QStandardPaths>
#include "gui/DialogFolders.h"

namespace fs = std::filesystem;

// Settings go to an INI file in a temporary folder, so neither the app's remembered folders
// nor ~/Library/Preferences are touched
class DialogFoldersTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_dir = fs::temp_directory_path() / "sailvue_test_dialog_folders";
        fs::remove_all(m_dir);
        fs::create_directories(m_dir / "race" / "data");

        m_org = QCoreApplication::organizationName();
        m_app = QCoreApplication::applicationName();
        m_format = QSettings::defaultFormat();
        QCoreApplication::setOrganizationName("sailvue-test");
        QCoreApplication::setApplicationName("dialog-folders-test");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           QString::fromStdString((m_dir / "settings").string()));
    }
    void TearDown() override {
        QSettings::setDefaultFormat(m_format);
        QCoreApplication::setOrganizationName(m_org);
        QCoreApplication::setApplicationName(m_app);
        fs::remove_all(m_dir);
    }
    static QUrl url(const fs::path &p) { return QUrl::fromLocalFile(QString::fromStdString(p.string())); }
    // Compares canonical paths: the temp folder is reached through the /var -> /private/var link
    static fs::path local(const QUrl &u) { return fs::weakly_canonical(u.toLocalFile().toStdString()); }

    QString m_org, m_app;
    QSettings::Format m_format = QSettings::NativeFormat;
    fs::path m_dir;
    DialogFolders m_folders;
};

TEST_F(DialogFoldersTest, NothingRememberedGivesDocuments) {
    fs::path documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation).toStdString();
    EXPECT_EQ(local(m_folders.folder("never-used")), fs::weakly_canonical(documents));
}

TEST_F(DialogFoldersTest, RemembersFolderOfAFile) {
    m_folders.rememberFile("openProject", url(m_dir / "race" / "data" / "project.json"));
    EXPECT_EQ(local(m_folders.folder("openProject")), fs::weakly_canonical(m_dir / "race" / "data"));
}

TEST_F(DialogFoldersTest, RemembersChosenFolder) {
    m_folders.rememberFolder("insta360Folder", url(m_dir / "race" / "data"));
    EXPECT_EQ(local(m_folders.folder("insta360Folder")), fs::weakly_canonical(m_dir / "race" / "data"));
}

TEST_F(DialogFoldersTest, EachDialogHasItsOwnFolder) {
    m_folders.rememberFolder("a", url(m_dir / "race"));
    m_folders.rememberFolder("b", url(m_dir / "race" / "data"));
    EXPECT_EQ(local(m_folders.folder("a")), fs::weakly_canonical(m_dir / "race"));
    EXPECT_EQ(local(m_folders.folder("b")), fs::weakly_canonical(m_dir / "race" / "data"));
}

TEST_F(DialogFoldersTest, DeletedFolderGoesUpToExistingParent) {
    m_folders.rememberFolder("nmeaFolder", url(m_dir / "race" / "data"));
    fs::remove_all(m_dir / "race" / "data");
    EXPECT_EQ(local(m_folders.folder("nmeaFolder")), fs::weakly_canonical(m_dir / "race"));
}

TEST_F(DialogFoldersTest, KeptBetweenSessions) {
    m_folders.rememberFolder("produce", url(m_dir / "race"));
    DialogFolders another;  // A new instance reads the same settings, like the app after a restart
    EXPECT_EQ(local(another.folder("produce")), fs::weakly_canonical(m_dir / "race"));
}
