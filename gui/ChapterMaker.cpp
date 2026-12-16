#include <iomanip>
#include <sstream>
#include "ChapterMaker.h"

ChapterMaker::ChapterMaker(TreeItem *raceTreeItem, std::vector<InstrumentInput> &instrDataVector)
        :m_pRaceTreeItem(raceTreeItem), m_rInstrDataVector(instrDataVector)
{

}

void ChapterMaker::onTack(uint32_t startIdx, uint32_t endIdx, bool isTack, double distLossMeters) {
    RaceData *pRaceData = m_pRaceTreeItem->getRaceData();

    if (startIdx < pRaceData->getStartIdx())
        startIdx = pRaceData->getStartIdx();

    if (endIdx > pRaceData->getEndIdx())
        endIdx = pRaceData->getEndIdx();

    std::string chapterName;
    if ( isTack ){
        chapterName = "Tack";
    }else{
        chapterName = "Gybe";
    }

    std::cout << "insertChapter " << chapterName << " startIdx " << startIdx << " endIdx " << endIdx << std::endl;

    auto *chapter = new Chapter(startIdx, endIdx);
    chapter->SetName(chapterName);
    chapter->setChapterType(ChapterTypes::ChapterType::TACK_GYBE);
    pRaceData->insertChapter(chapter);

    // Add data to the view model
    auto *chapterTreeItem = new TreeItem(pRaceData, chapter, m_pRaceTreeItem);
    m_pRaceTreeItem->insertChapterChild(chapterTreeItem);
}

void ChapterMaker::onMarkRounding(uint32_t eventIdx, uint32_t startIdx, uint32_t endIdx, bool isWindward) {

    RaceData *pRaceData = m_pRaceTreeItem->getRaceData();

    if (startIdx < pRaceData->getStartIdx())
        startIdx = pRaceData->getStartIdx();

    if (endIdx > pRaceData->getEndIdx())
        endIdx = pRaceData->getEndIdx();

    std::string chapterName;
    if ( isWindward ){
        chapterName = "Windward mark";
    }else{
        chapterName = "Leeward mark";
    }

    std::cout << "insertChapter " << chapterName << " startIdx " << startIdx << " endIdx " << endIdx << std::endl;

    auto *chapter = new Chapter(startIdx, endIdx);
    chapter->SetName(chapterName);
    chapter->setChapterType(ChapterTypes::ChapterType::MARK_ROUNDING);
    chapter->SetGunIdx(eventIdx);
    pRaceData->insertChapter(chapter);

    // Add data to the view model
    auto *chapterTreeItem = new TreeItem(pRaceData, chapter, m_pRaceTreeItem);
    m_pRaceTreeItem->insertChapterChild(chapterTreeItem);
}

Chapter *ChapterMaker::makeSurfChapter(const SurfEpisode &episode) {
    RaceData *pRaceData = m_pRaceTreeItem->getRaceData();

    std::ostringstream oss;
    oss << "Surf " << std::fixed << std::setprecision(1) << episode.maxSpeedKts << " kts";

    std::cout << "insertChapter " << oss.str() << " startIdx " << episode.startIdx << " endIdx " << episode.endIdx
              << " score " << episode.score << std::endl;

    auto *chapter = new Chapter(episode.startIdx, episode.endIdx);
    chapter->SetName(oss.str());
    chapter->setChapterType(ChapterTypes::ChapterType::SURF);
    pRaceData->insertChapter(chapter);

    // Add data to the view model
    auto *chapterTreeItem = new TreeItem(pRaceData, chapter, m_pRaceTreeItem);
    m_pRaceTreeItem->insertChapterChild(chapterTreeItem);

    return chapter;
}
