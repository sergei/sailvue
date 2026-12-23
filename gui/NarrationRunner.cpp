#include <iostream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QSettings>
#include <QTimer>
#include "NarrationRunner.h"
#include "Settings.h"

static const QString MANIFEST_SUFFIX = ".sailvue-premiere.json";

NarrationRunner::NarrationRunner(QObject *parent) : QObject(parent) {}

NarrationRunner::~NarrationRunner() {
    if ( m_process != nullptr ){
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(2000);
    }
}

// The race folder, the one above 80-SAILVUE, as race_root in make_narrative.py; empty if the path isn't in one
static QString raceRoot(const QString &path) {
    for ( QDir dir(path); ; ){
        if ( dir.dirName() == "80-SAILVUE" )
            return QFileInfo(dir.absolutePath()).path();
        const QString parent = QFileInfo(dir.absolutePath()).path();
        if ( parent == dir.absolutePath() || parent == "." )
            return "";
        dir.setPath(parent);
    }
}

QVariantMap NarrationRunner::take(const QString &manifestPath, const QString &outputFolder) {
    QVariantMap t{{"error", ""}, {"name", ""}, {"manifest", manifestPath}, {"factsFile", ""}, {"notesFile", ""},
                  {"outputFolder", ""}, {"srt", ""}, {"srtExists", false}, {"adjustedSrt", ""}};
    auto error = [&t](const QString &text) { t["error"] = text; return t; };
    if ( manifestPath.isEmpty() )
        return error("Export the race to Adobe Premiere Pro first, or choose an earlier export");
    if ( !manifestPath.endsWith(MANIFEST_SUFFIX) )
        return error("Not an export of sailvue: its name ends with " + MANIFEST_SUFFIX);
    QFile file(manifestPath);
    if ( !file.open(QIODevice::ReadOnly) )
        return error(manifestPath + " not found");
    const QString produce = QJsonDocument::fromJson(file.readAll()).object()["produceFolder"].toString();
    if ( produce.isEmpty() )
        return error(manifestPath + " can't be read");

    const QString stem = manifestPath.chopped(MANIFEST_SUFFIX.size());
    const QString name = QFileInfo(stem).fileName();
    QString root = raceRoot(produce);
    if ( root.isEmpty() ) root = QFileInfo(QDir(produce).absolutePath()).path();
    const QString out = outputFolder.isEmpty() ? root + "/60-VOICEOVER/" + name + "-AI" : outputFolder;
    t["name"] = name;
    t["factsFile"] = stem + ".sailvue-race-facts.json";
    t["notesFile"] = root + "/20-DATA/narrative-notes.md";
    t["outputFolder"] = out;
    t["srt"] = out + "/" + name + "-narrative.srt";
    t["srtExists"] = QFileInfo::exists(t["srt"].toString());
    t["adjustedSrt"] = out + "/" + name + "-narrative_adjusted.srt";
    if ( !QFileInfo::exists(t["factsFile"].toString()) )
        return error("This export has no race facts: export the race to Premiere again");
    return t;
}

QString NarrationRunner::findManifest(const QString &lastExport, const QString &projectFile) {
    if ( !lastExport.isEmpty() && QFileInfo::exists(lastExport) )
        return lastExport;
    const QString root = raceRoot(projectFile);
    if ( root.isEmpty() )
        return "";
    const auto found = QDir(root + "/00-PROJECTS").entryInfoList({"*" + MANIFEST_SUFFIX}, QDir::Files, QDir::Time);
    return found.isEmpty() ? "" : found.first().absoluteFilePath();
}

QString NarrationRunner::readNotes(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : "";
}

QString NarrationRunner::saveNotes(const QString &path, const QString &notes) {
    if ( notes == readNotes(path) || (notes.trimmed().isEmpty() && !QFileInfo::exists(path)) )
        return "";
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    if ( !file.open(QIODevice::WriteOnly) || file.write(notes.toUtf8()) < 0 || !file.commit() )
        return "Race notes not saved: " + file.errorString();
    return "";
}

void NarrationRunner::writeNarration(const QString &manifestPath, const QString &srt, double introSec) {
    start("write", "narrative/make_narrative.py", {manifestPath, "--intro-sec", QString::number(introSec), "--out", srt});
}

void NarrationRunner::makeVoices(const QString &srt) {
    // The panel's Insert Voiceover looks for the MP3s beside the .srt
    start("voices", "elevenlabs/make_voiceover.py",
          {"--srt-name", srt, "--output-dir", QFileInfo(srt).path(), "--require-voice-name"});
}

void NarrationRunner::checkSetup() {
    start("check", "check_setup.py", {});
}

void NarrationRunner::start(const QString &job, const QString &script, const QStringList &args) {
    if ( running() ) return;
    m_job = job;
    m_status = "Starting";
    m_percent = -1;
    m_warnings.clear();
    m_error.clear();
    m_result.clear();
    m_buffer.clear();
    m_errorOutput.clear();
    m_cancelled = false;

    const Config config = m_hasConfig ? m_config : Config{scriptsFolder(), python(), elevenLabsKey()};
    const QString scriptFile = config.scriptsFolder + "/" + script;
    if ( !QFileInfo::exists(scriptFile) ){
        done(false, scriptFile + " not found: choose the scripts folder in Tools > Options > Narration");
        return;
    }
    if ( !QFileInfo(config.python).isExecutable() ){
        done(false, "Python not found at " + config.python + ": see Tools > Options > Narration");
        return;
    }

    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("PATH", toolsPath(env.value("PATH")));
    env.insert("PYTHONUNBUFFERED", "1");
    env.insert("PYTHONUTF8", "1");
    if ( !config.elevenLabsKey.isEmpty() ) env.insert("ELEVENLABS_API_KEY", config.elevenLabsKey);

    m_process = new QProcess(this);
    m_process->setProcessEnvironment(env);
    m_process->setWorkingDirectory(QFileInfo(scriptFile).path());
    connect(m_process, &QProcess::readyReadStandardOutput, this, &NarrationRunner::readOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        const QByteArray text = m_process->readAllStandardError();
        std::cerr << text.toStdString();
        m_errorOutput = (m_errorOutput + text).right(4000);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if ( e == QProcess::FailedToStart ) done(false, "Python did not start: " + m_process->errorString());
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        readOutput();
        if ( !m_buffer.isEmpty() ) handleLine(m_buffer);
        if ( m_cancelled )
            done(false, "Cancelled");
        else if ( code == 0 && status == QProcess::NormalExit )
            done(true, m_status);
        else
            done(false, !m_error.isEmpty() ? m_error : m_errorOutput.trimmed().isEmpty() ? "The script failed"
                        : QString::fromUtf8(m_errorOutput.trimmed().split('\n').last()));
    });
    m_process->start(config.python, QStringList{scriptFile} + args + QStringList{"--progress-json"});
    emit changed();
}

void NarrationRunner::cancel() {
    if ( !running() ) return;
    m_cancelled = true;
    m_status = "Cancelling";
    emit changed();
    m_process->terminate();
    QTimer::singleShot(3000, m_process, &QProcess::kill);
}

void NarrationRunner::readOutput() {
    m_buffer += m_process->readAllStandardOutput();
    for ( qsizetype end; (end = m_buffer.indexOf('\n')) >= 0; ){
        const QByteArray line = m_buffer.left(end);
        m_buffer.remove(0, end + 1);
        handleLine(line);
    }
}

void NarrationRunner::handleLine(const QByteArray &line) {
    std::cout << "narration: " << line.toStdString() << std::endl;
    const QJsonObject o = QJsonDocument::fromJson(line).object();   // Empty for the log lines
    const QString type = o["type"].toString(), text = o["text"].toString();
    if ( type == "progress" ){
        m_status = text;
        m_percent = o["percent"].toInt(-1);
    } else if ( type == "warning" ){
        m_warnings.append(text);
    } else if ( type == "error" ){
        m_error = text;
    } else if ( type == "result" ){
        m_result = o.toVariantMap();
    } else {
        return;
    }
    if ( !m_cancelled ) emit changed();
}

void NarrationRunner::done(bool ok, const QString &message) {
    if ( m_process != nullptr ){
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_status = message;
    emit changed();
    emit finished(m_job, ok, message, m_result);
}

QString NarrationRunner::toolsPath(const QString &path) {
    QStringList dirs = path.split(':', Qt::SkipEmptyParts);
    for ( const QString &dir : {QString("/opt/homebrew/bin"), QString("/usr/local/bin"), QString("/opt/local/bin"),
                                QString("/usr/bin"), QString("/bin")} ){
        if ( !dirs.contains(dir) ) dirs.append(dir);
    }
    return dirs.join(':');
}

QString NarrationRunner::scriptsFolder() {
    const QString folder = QSettings().value(SETTINGS_NARRATION_SCRIPTS).toString();
    return folder.isEmpty() ? QString(SAILVUE_SOURCE_DIR) + "/voiceover" : folder;
}

void NarrationRunner::setScriptsFolder(const QString &folder) {
    QSettings().setValue(SETTINGS_NARRATION_SCRIPTS, folder);
}

QString NarrationRunner::python() {
    const QString file = QSettings().value(SETTINGS_NARRATION_PYTHON).toString();
    return file.isEmpty() ? scriptsFolder() + "/.venv/bin/python" : file;
}

void NarrationRunner::setPython(const QString &file) {
    QSettings().setValue(SETTINGS_NARRATION_PYTHON, file);
}

QString NarrationRunner::elevenLabsKey() {
    return QSettings().value(SETTINGS_ELEVENLABS_KEY).toString();
}

void NarrationRunner::setElevenLabsKey(const QString &key) {
    QSettings().setValue(SETTINGS_ELEVENLABS_KEY, key.trimmed());
}
