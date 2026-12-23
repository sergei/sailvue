#include <functional>
#include <gtest/gtest.h>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include "gui/NarrationRunner.h"
#include "gui/SrtModel.h"

static void write(const QString &path, const QByteArray &text) {
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(text);
}

static QByteArray read(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("missing");
}

static const char *const SRT = "1\n00:00:08,500 --> 00:00:12,000\n[Shirley]: Hello Joe.\n\n"
                               "2\n00:00:12,500 --> 00:00:14,000\n[Joe]: Aaargh!\n\n"
                               "3\n01:00:00,000 --> 01:00:04,000\n[Shirley]: Goodbye.\n\n";

TEST(SrtModelTest, UnchangedFileIsSavedAsItWas) {
    QTemporaryDir dir;
    write(dir.filePath("a.srt"), SRT);
    SrtModel m;
    ASSERT_EQ(m.load(dir.filePath("a.srt")), "");
    EXPECT_EQ(m.count(), 3);
    EXPECT_FALSE(m.dirty());
    EXPECT_EQ(m.data(m.index(1), SrtModel::SpeakerRole).toString(), "Joe");
    EXPECT_EQ(m.data(m.index(1), SrtModel::LineRole).toString(), "Aaargh!");
    EXPECT_EQ(m.data(m.index(2), SrtModel::TimeRole).toString(), "01:00:00");
    ASSERT_EQ(m.save(), "");
    EXPECT_EQ(read(dir.filePath("a.srt")), SRT);
}

TEST(SrtModelTest, EditsAndDeletes) {
    QTemporaryDir dir;
    write(dir.filePath("a.srt"), SRT);
    SrtModel m;
    ASSERT_EQ(m.load(dir.filePath("a.srt")), "");
    EXPECT_FALSE(m.data(m.index(0), SrtModel::TooLongRole).toBool());
    m.setLine(0, "one two three four five six seven\n\neight nine ten eleven twelve");
    EXPECT_TRUE(m.dirty());
    EXPECT_TRUE(m.data(m.index(0), SrtModel::TooLongRole).toBool());   // 4.8 s of words in 4 s
    m.removeLine(1);
    EXPECT_FALSE(m.data(m.index(0), SrtModel::TooLongRole).toBool());  // Nothing until 01:00:00 now
    ASSERT_EQ(m.save(), "");
    EXPECT_FALSE(m.dirty());
    EXPECT_EQ(read(dir.filePath("a.srt")),
              "1\n00:00:08,500 --> 00:00:12,000\n[Shirley]: one two three four five six seven eight nine ten eleven "
              "twelve\n\n3\n01:00:00,000 --> 01:00:04,000\n[Shirley]: Goodbye.\n\n");
    m.setLine(1, "  ");
    ASSERT_EQ(m.save(), "");
    EXPECT_EQ(m.count(), 1);
}

TEST(SrtModelTest, JoinedLines) {
    QTemporaryDir dir;
    const QByteArray srt =
            "1\n00:00:10,000 --> 00:00:14,000\n[Shirley]: one two three four five six seven eight nine ten\n\n"
            "2\n00:00:14,000 --> 00:00:16,000\n[+Joe]: one two three four five\n\n"
            "3\n00:00:16,000 --> 00:00:17,000\n[+Shirley]: Aye.\n\n"
            "4\n00:00:17,500 --> 00:00:19,000\n[Joe]: Aye.\n\n";
    write(dir.filePath("a.srt"), srt);
    SrtModel m;
    ASSERT_EQ(m.load(dir.filePath("a.srt")), "");
    auto get = [&m](int row, int role) { return m.data(m.index(row), role); };
    EXPECT_EQ(get(1, SrtModel::SpeakerRole).toString(), "Joe");
    EXPECT_FALSE(get(0, SrtModel::JoinedRole).toBool());
    EXPECT_TRUE(get(1, SrtModel::JoinedRole).toBool());
    ASSERT_EQ(m.save(), "");
    EXPECT_EQ(read(dir.filePath("a.srt")), srt);

    // The time is the exchange's: a longer reply makes all three too long, and not the line after them
    EXPECT_FALSE(get(0, SrtModel::TooLongRole).toBool());
    m.setLine(2, "one two three four five six seven");
    for ( int row = 0; row < 3; row++ ) EXPECT_TRUE(get(row, SrtModel::TooLongRole).toBool()) << row;
    EXPECT_FALSE(get(3, SrtModel::TooLongRole).toBool());

    m.setJoined(0, true);   // There is no line before it
    EXPECT_FALSE(get(0, SrtModel::JoinedRole).toBool());
    m.setJoined(3, true);
    EXPECT_TRUE(get(3, SrtModel::JoinedRole).toBool());
    m.setJoined(3, false);

    m.removeLine(1);        // Inside the exchange: the rest stays joined
    EXPECT_TRUE(get(1, SrtModel::JoinedRole).toBool());
    m.removeLine(0);        // What it answered is gone
    EXPECT_FALSE(get(0, SrtModel::JoinedRole).toBool());
    ASSERT_EQ(m.save(), "");
    EXPECT_FALSE(read(dir.filePath("a.srt")).contains('+'));
}

TEST(SrtModelTest, KeepsWhatItHasWhenTheFileIsBad) {
    QTemporaryDir dir;
    write(dir.filePath("a.srt"), SRT);
    write(dir.filePath("bad.srt"), "hello\nworld\n");
    SrtModel m;
    ASSERT_EQ(m.load(dir.filePath("a.srt")), "");
    EXPECT_NE(m.load(dir.filePath("bad.srt")), "");
    EXPECT_NE(m.load(dir.filePath("none.srt")), "");
    EXPECT_EQ(m.count(), 3);
}

class NarrationRunnerTest : public ::testing::Test {
protected:
    void SetUp() override {
        race = dir.filePath("RACE");
        manifest = race + "/00-PROJECTS/take1.sailvue-premiere.json";
        write(manifest, ("{\"produceFolder\": \"" + race + "/80-SAILVUE/20-OVERLAYS/TAKE-1\"}").toUtf8());
        write(race + "/00-PROJECTS/take1.sailvue-race-facts.json", "{}");
        runner.setConfig({dir.filePath("scripts"), "/usr/bin/python3", "the-key"});
    }

    void script(const QString &name, const QByteArray &body) {
        write(dir.filePath("scripts/" + name), "import json, os, sys, time\ndef say(**k): print(json.dumps(k))\n" + body);
    }

    // Runs until finished(), or fails after 20 s
    void run(const std::function<void()> &start) {
        QEventLoop loop;
        bool ended = false;
        auto c = QObject::connect(&runner, &NarrationRunner::finished, &loop,
                                  [&](const QString &j, bool o, const QString &m, const QVariantMap &r) {
            job = j; ok = o; message = m; result = r; ended = true;
            loop.quit();
        });
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        start();
        if ( !ended ) loop.exec();
        QObject::disconnect(c);
        ASSERT_TRUE(ended);
        EXPECT_FALSE(runner.running());
    }

    QTemporaryDir dir;
    QString race, manifest, job, message;
    bool ok = false;
    QVariantMap result;
    NarrationRunner runner;
};

TEST_F(NarrationRunnerTest, FindsTheFilesOfTheTake) {
    QVariantMap t = NarrationRunner::take(manifest);
    EXPECT_EQ(t["error"].toString(), "");
    EXPECT_EQ(t["name"].toString(), "take1");
    EXPECT_EQ(t["srt"].toString(), race + "/60-VOICEOVER/take1-AI/take1-narrative.srt");
    EXPECT_EQ(t["notesFile"].toString(), race + "/20-DATA/narrative-notes.md");
    EXPECT_FALSE(t["srtExists"].toBool());
    write(t["srt"].toString(), SRT);
    EXPECT_TRUE(NarrationRunner::take(manifest)["srtExists"].toBool());
    EXPECT_EQ(NarrationRunner::take(manifest, "/other")["srt"].toString(), "/other/take1-narrative.srt");

    EXPECT_NE(NarrationRunner::take("")["error"].toString(), "");
    EXPECT_NE(NarrationRunner::take(race + "/none.sailvue-premiere.json")["error"].toString(), "");
    QFile::remove(race + "/00-PROJECTS/take1.sailvue-race-facts.json");
    EXPECT_TRUE(NarrationRunner::take(manifest)["error"].toString().contains("export the race"));
}

TEST_F(NarrationRunnerTest, FindsTheLastExport) {
    const QString project = race + "/80-SAILVUE/10-PROJECTS/race.json";
    EXPECT_EQ(NarrationRunner::findManifest("", project), manifest);
    EXPECT_EQ(NarrationRunner::findManifest(manifest, "Untitled"), manifest);
    EXPECT_EQ(NarrationRunner::findManifest(race + "/gone.json", project), manifest);
    EXPECT_EQ(NarrationRunner::findManifest("", "Untitled"), "");
}

TEST_F(NarrationRunnerTest, RaceNotes) {
    const QString file = NarrationRunner::take(manifest)["notesFile"].toString();
    EXPECT_EQ(NarrationRunner::saveNotes(file, " "), "");
    EXPECT_FALSE(QFileInfo::exists(file));
    EXPECT_EQ(NarrationRunner::saveNotes(file, "Señor kite"), "");
    EXPECT_EQ(NarrationRunner::readNotes(file), "Señor kite");
}

TEST_F(NarrationRunnerTest, WritesTheNarration) {
    script("narrative/make_narrative.py",
           "say(type='progress', text='Writing', percent=40)\nprint('just a log line')\n"
           "say(type='warning', text='no wind forecast')\n"
           "say(type='result', args=sys.argv[1:], key=os.environ['ELEVENLABS_API_KEY'], path=os.environ['PATH'])\n");
    QStringList seen;
    QObject::connect(&runner, &NarrationRunner::changed, &runner, [&] {
        seen.append(runner.status() + " " + QString::number(runner.percent()));
    });
    run([&] { runner.writeNarration(manifest, "/out/a.srt", 8.5); });
    EXPECT_TRUE(ok);
    EXPECT_EQ(job, "write");
    EXPECT_TRUE(seen.contains("Writing 40"));
    EXPECT_EQ(runner.warnings(), QStringList{"no wind forecast"});
    EXPECT_EQ(result["args"].toStringList(),
              (QStringList{manifest, "--intro-sec", "8.5", "--out", "/out/a.srt", "--progress-json"}));
    EXPECT_EQ(result["key"].toString(), "the-key");
    EXPECT_TRUE(result["path"].toString().contains("/opt/homebrew/bin"));
}

TEST_F(NarrationRunnerTest, ReportsErrors) {
    script("elevenlabs/make_voiceover.py", "say(type='error', text='out of credits')\nsys.exit(1)\n");
    run([&] { runner.makeVoices("/out/a.srt"); });
    EXPECT_FALSE(ok);
    EXPECT_EQ(message, "out of credits");
    script("check_setup.py", "import no_such_module\n");     // Dies without an error line
    run([&] { runner.checkSetup(); });
    EXPECT_FALSE(ok);
    EXPECT_TRUE(message.contains("no_such_module")) << message.toStdString();
    run([&] { runner.writeNarration(manifest, "/out/a.srt", 0); });   // No script there
    EXPECT_FALSE(ok);
    runner.setConfig({dir.filePath("scripts"), "/no/python", ""});
    run([&] { runner.checkSetup(); });
    EXPECT_TRUE(message.contains("/no/python"));
}

TEST_F(NarrationRunnerTest, Cancels) {
    script("check_setup.py", "say(type='progress', text='Slow')\nsys.stdout.flush()\ntime.sleep(60)\n");
    QObject::connect(&runner, &NarrationRunner::changed, &runner, [&] {
        if ( runner.status() == "Slow" ) runner.cancel();
    });
    run([&] { runner.checkSetup(); });
    EXPECT_FALSE(ok);
    EXPECT_EQ(message, "Cancelled");
}
