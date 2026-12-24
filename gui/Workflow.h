#ifndef SAILVUE_WORKFLOW_H
#define SAILVUE_WORKFLOW_H

#include <filesystem>
#include <vector>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include "Project.h"
#include "navcomputer/InstrumentInput.h"

// The steps of making a video (File > Make video), what each one was made from, and which of them to redo after a
// change. What a step was made from is a JSON object, the inputs, kept in the project; for the two map clips it is
// in a file beside the clip, as projects can share a folder.
namespace Workflow {
    const QStringList STEPS{"marks", "boats", "chapters", "route", "race", "narration", "voices", "export"};

    struct Step {
        QString key;
        QString state;    // "done", "todo", "redo" (made, but something before it changed) or "none" (not possible)
        QString reason;   // For the user, may be empty when done
    };

    // Everything the steps depend on, as the project has it now. race may be null.
    QJsonObject inputs(const Project &project, RaceData *race, const std::vector<InstrumentInput> &instruments);
    // The part of the inputs that a step is made from
    QJsonObject inputsOf(const QString &step, const QJsonObject &inputs);
    // What changed, for the user: "YRA-16 was moved". What was not recorded is not compared.
    QStringList changes(const QJsonObject &was, const QJsonObject &now);
    // The marks that moved between two inputs
    QStringList movedMarks(const QJsonObject &was, const QJsonObject &now);

    // manifest: the project's export, see findManifest; may be empty
    std::vector<Step> steps(const Project &project, const QJsonObject &now, const QString &manifest);

    // ---- The narration. It belongs to the project: <race>/60-VOICEOVER/<project>/<project>-narrative.srt, with the
    // plan of the cut it was written for beside it. Projects from before may have one of their export.
    // The plan of the cut for a new narration, a manifest as the export writes; empty when no race folder is known
    QString planFile(const Project &project, const QString &manifest);
    // The .srt of the project's narration, never another project's; where a new one goes if there is none
    QString narrationFile(const Project &project, const QString &manifest);
    QString newNarrationFile(const Project &project, const QString &manifest);
    QString adjustedFile(const QString &srt);   // The .srt timed to the voices, beside it
    // The voices for the panel to place: {"srt", "introSec" (if known), "lines": [{"number", "startSec", "file", "joined" (if it is)}],
    // "missing": lines without an MP3}. Empty if the file can't be read.
    // The intro the narration was written for, sec: from the record make_narrative.py puts beside the .srt, else from the
    // project, which loses it if it is closed without saving. -1 if neither has it.
    double narrationIntroSec(const Project &project, const QString &srt);
    QJsonObject voiceover(const QString &adjustedSrt, double introSec);

    // A mark of the content of a file, to see later if it changed; empty if there is none
    QString fileStamp(const QString &path);

    // ---- The map clips and their records. job: a clip's job for the worker, with its record under "record"
    QJsonObject clipRecord(const Project &project, const QString &step, const QJsonObject &inputs);
    bool writeClipRecord(const std::filesystem::path &clip, const QJsonObject &record);
    QJsonObject readClipRecord(const std::filesystem::path &clip);
    // The clip exists and was made from the job's inputs, or it isn't known from what
    bool clipIsCurrent(const std::filesystem::path &clip, const QJsonObject &job);

    // ---- Files of a race: <race>/00-PROJECTS, <race>/80-SAILVUE/10-PROJECTS and 20-OVERLAYS, <race>/60-VOICEOVER
    // The race folder, the one above 80-SAILVUE, as race_root in make_narrative.py; empty if the path isn't in one
    QString raceRoot(const QString &path);
    bool sameFile(const QString &a, const QString &b);
    // The export of this project: its last one, else the newest made from it in the race's 00-PROJECTS. Never another
    // project's. Empty if none.
    QString findManifest(const QString &lastExport, const QString &projectFile);
    // The manifest is of another project
    bool isForeign(const QString &manifest, const QString &lastExport, const QString &projectFile);
    // Where the project's clips go: its own setting, else where its export has them, else a folder of its name.
    // Empty when the project isn't in a race folder.
    QString produceFolder(const Project &project, const QString &manifest);
    // Other projects that have clips there
    QStringList otherOwners(const QString &produceFolder, const QString &projectFile);
    // A new Premiere project named as this one, with -2, -3... if taken; empty when not in a race folder
    QString newPremiereProject(const QString &projectFile);
}

#endif //SAILVUE_WORKFLOW_H
