#ifndef SAILVUE_NARRATIONRUNNER_H
#define SAILVUE_NARRATIONRUNNER_H

#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QVariantMap>
#include <qqml.h>

// Runs the narration scripts (voiceover/) for File > Make narration: writing the narration with Claude and making
// its voices with ElevenLabs. They report with --progress-json, see voiceover/script_progress.py.
class NarrationRunner : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)            // -1 when it isn't known
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)  // Of the last job
public:
    struct Config {
        QString scriptsFolder;   // The repo's voiceover folder
        QString python;
        QString elevenLabsKey;   // May be empty: the script then looks for its key file
    };

    explicit NarrationRunner(QObject *parent = nullptr);
    ~NarrationRunner() override;

    [[nodiscard]] bool running() const { return m_process != nullptr; }
    [[nodiscard]] QString status() const { return m_status; }
    [[nodiscard]] int percent() const { return m_percent; }
    [[nodiscard]] QStringList warnings() const { return m_warnings; }

    // The files of one take, from the manifest of its export. The output folder is <race>/60-VOICEOVER/<take>-AI
    // unless another is given. {"error" (empty if usable), "name", "manifest", "factsFile", "notesFile",
    //  "outputFolder", "srt", "srtExists", "adjustedSrt"}
    Q_INVOKABLE [[nodiscard]] static QVariantMap take(const QString &manifestPath, const QString &outputFolder = "");
    // The manifest to start from: the project's last export, else the newest in the race's 00-PROJECTS; may be empty
    Q_INVOKABLE [[nodiscard]] static QString findManifest(const QString &lastExport, const QString &projectFile);

    // Notes on the whole race, <race>/20-DATA/narrative-notes.md
    Q_INVOKABLE [[nodiscard]] static QString readNotes(const QString &file);
    // Returns an error, empty on success. Without notes no file is made.
    Q_INVOKABLE static QString saveNotes(const QString &file, const QString &notes);

    // The jobs, one at a time; each ends with finished()
    Q_INVOKABLE void writeNarration(const QString &manifestPath, const QString &srt, double introSec);
    Q_INVOKABLE void makeVoices(const QString &srt);
    Q_INVOKABLE void checkSetup();
    Q_INVOKABLE void cancel();

    // Settings of the app. An empty folder or python is back to the default.
    Q_INVOKABLE [[nodiscard]] static QString scriptsFolder();
    Q_INVOKABLE static void setScriptsFolder(const QString &folder);
    Q_INVOKABLE [[nodiscard]] static QString python();
    Q_INVOKABLE static void setPython(const QString &file);
    Q_INVOKABLE [[nodiscard]] static QString elevenLabsKey();
    Q_INVOKABLE static void setElevenLabsKey(const QString &key);

    // Instead of the settings, for the tests
    void setConfig(const Config &config) { m_config = config; m_hasConfig = true; }

    // PATH for the scripts: an app opened from the Finder has only /usr/bin and the like
    static QString toolsPath(const QString &path);

signals:
    void changed();
    // job: "write", "voices" or "check". message: the error, or what was done. result: the script's result line
    void finished(const QString &job, bool ok, const QString &message, const QVariantMap &result);

private:
    void start(const QString &job, const QString &script, const QStringList &args);
    void readOutput();
    void handleLine(const QByteArray &line);
    void done(bool ok, const QString &message);

    Config m_config;
    bool m_hasConfig = false;
    QProcess *m_process = nullptr;
    QString m_job;
    QString m_status;
    int m_percent = -1;
    QStringList m_warnings;
    QString m_error;
    QVariantMap m_result;
    QByteArray m_buffer;
    QByteArray m_errorOutput;   // The end of stderr, for a script that dies without an error line
    bool m_cancelled = false;
};

#endif //SAILVUE_NARRATIONRUNNER_H
