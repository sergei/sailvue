#ifndef SAILVUE_CHAPTER_H
#define SAILVUE_CHAPTER_H

#include <string>
#include <list>
#include <QUuid>
#include "InstrumentInput.h"
#include "ChapterTypes.h"


class Chapter {
public:
    Chapter(QUuid uuid, u_int64_t startIdx, u_int64_t endIdx);
    Chapter(u_int64_t startIdx, u_int64_t endIdx);
    [[nodiscard]] const std::string &getName() const { return name; }
    [[nodiscard]] u_int64_t getStartIdx() const { return m_startIdx; }
    [[nodiscard]] u_int64_t getEndIdx() const { return m_endIdx; }
    // The moment the chapter is about: the gun of a start, the pass by a mark, the finish
    [[nodiscard]] u_int64_t getGunIdx() const { return m_gunIdx; }
    // False for a finish whose time is not known: its gun index is 0
    [[nodiscard]] bool hasGunIdx() const { return m_gunIdx > 0 && m_gunIdx >= m_startIdx; }
    [[nodiscard]] QString getUuid() const { return m_uuid.toString(QUuid::WithoutBraces); }
    [[nodiscard]] ChapterTypes::ChapterType getChapterType() const { return m_chapterType; }
    [[nodiscard]] const std::string &getChapterClipFileName() const;

    // What happened, in the crew's words, for the narration; may be empty
    [[nodiscard]] const std::string &getNotes() const { return m_notes; }
    void setNotes(const std::string &notes) { m_notes = notes; }

    // Found by Auto chapters and not edited since: the next run may replace it
    [[nodiscard]] bool isAuto() const { return m_isAuto; }
    void setAuto(bool isAuto) { m_isAuto = isAuto; }

    void SetName(std::string name);
    void setEndIdx(u_int64_t endIdx) { m_endIdx = endIdx; }
    void setStartIdx(u_int64_t startIdx) { m_startIdx = startIdx; }
    void SetGunIdx(u_int64_t gunIdx) { m_gunIdx = gunIdx; }
    void setChapterType(ChapterTypes::ChapterType chapterType) { m_chapterType = chapterType; }
    void setChapterClipFileName(const std::string &chapterClipFileName);

    void setFetch(bool isFetch);
    [[nodiscard]] bool isFetch() const;

private:
    QUuid m_uuid;
    std::string name="Untitled Chapter";
    std::string m_chapterClipFileName;
    std::string m_notes;

private:
    u_int64_t m_startIdx=0;
    u_int64_t m_endIdx=0;
    u_int64_t m_gunIdx=0;
    ChapterTypes::ChapterType m_chapterType = ChapterTypes::TACK_GYBE;
    bool m_isFetch=false;
    bool m_isAuto=false;
};


#endif //SAILVUE_CHAPTER_H
