#include <algorithm>
#include <set>
#include <iostream>
#include <fstream>
#include <QQmlApplicationEngine>
#include <QDir>
#include <QFileInfo>
#include "adobe_premiere/PremiereTemplate.h"
#include "adobe_premiere/PremiereManifest.h"
#include "Workflow.h"
#include "movie/RaceAnimationMaker.h"
#include "movie/RouteAnimationMaker.h"
#include "adobe_premiere/RaceFacts.h"
#include "movie/MarkCloseUpMaker.h"
#include "movie/CurrentSource.h"
#include "navcomputer/RaceTrackFilter.h"
#include "RaceTreeModel.h"
#include "Worker.h"
#include "navcomputer/NavStats.h"
#include "navcomputer/AutoChapters.h"
#include "navcomputer/ToneDetector.h"
#include "ffmpeg/AudioReader.h"
#include "navcomputer/TimeDeltaComputer.h"

TreeItem::TreeItem(RaceData *pRaceData, Chapter *pChapter, TreeItem *parent)
        : m_pRaceData(pRaceData), m_pChapter(pChapter), m_parentItem(parent)
{

}

TreeItem::~TreeItem()
{
    qDeleteAll(m_childItems);
}

void TreeItem::appendChild(TreeItem *item)
{
    m_childItems.append(item);
}

int TreeItem::insertChapterChild(TreeItem *child) {
    // insert chapters in order of startIdx
    int chapterRow = 0;
    for(auto it = m_childItems.begin(); it != m_childItems.end(); it++){
        if( (*it)->getChapter()->getStartIdx() > child->getChapter()->getStartIdx() ){
            m_childItems.insert(it, child);
            return chapterRow;
        }
        chapterRow ++;
    }
    // The chapter is the last one
    m_childItems.append(child);
    return chapterRow;
}

void TreeItem::removeChild(TreeItem *item)
{
    m_childItems.removeOne(item);
}

void TreeItem::removeChildren(int i, int n)
{
    m_childItems.remove(i, n);
}

TreeItem *TreeItem::child(int row)
{
    if (row < 0 || row >= m_childItems.size())
        return nullptr;
    return m_childItems.at(row);
}

int TreeItem::childCount() const
{
    return int(m_childItems.count());
}

int TreeItem::row() const
{
    if (m_parentItem)
        return int(m_parentItem->m_childItems.indexOf(const_cast<TreeItem*>(this)));

    return 0;
}

int TreeItem::columnCount()
{
    return 3;
}

QVariant TreeItem::data(int column) const
{
    if ( m_pChapter != nullptr ) {  // Chapter
        if ( column == 0){
            return QString::fromStdString(m_pChapter->getName());
        }else{
            return m_pChapter->getChapterType();
        }
    }
    else if ( m_pRaceData != nullptr ) { // Race
        if( column == 0){
            return QString::fromStdString(m_pRaceData->getName());
        }else{
            return -1;
        }
    }
    else
        return {}; // Should never happen

}

bool TreeItem::setData(const QVariant &value, int column) {
    if ( m_pChapter != nullptr ) {  // Chapter
        if ( column == 0){
            std::string name = value.toString().toStdString();
            if ( name != m_pChapter->getName() ) m_pChapter->setAuto(false);
            m_pChapter->SetName(name);
            return true;
        }else if ( column == 1){
            auto type = ChapterTypes::ChapterType(value.toInt());
            if ( type == m_pChapter->getChapterType() ) return true;
            m_pChapter->setAuto(false);
            m_pChapter->setChapterType(type);
            // The moment of another type is not the finish: unknown until the user sets it
            if ( type == ChapterTypes::FINISH )
                m_pChapter->SetGunIdx(0);
            else if ( !m_pChapter->hasGunIdx() )
                m_pChapter->SetGunIdx((m_pChapter->getStartIdx() + m_pChapter->getEndIdx()) / 2);
            return true;
        }else if ( column == 2){
            // Delete chapter
        }else{
            return false;
        }
    }
    else if ( m_pRaceData != nullptr ) { // Race
        if( column == 0){
            m_pRaceData->SetName(value.toString().toStdString());
            return true;
        }else if ( column == 2){
            // delete race
        }else{
            return false;
        }
    }else{
        return false;
    }
    return false;
}



TreeItem *TreeItem::parentItem()
{
    return m_parentItem;
}

RaceData *TreeItem::getRaceData()  {
    return m_pRaceData;
}

Chapter *TreeItem::getChapter()  {
    return m_pChapter;
}



RaceTreeModel::RaceTreeModel(QObject *parent)
:QAbstractItemModel(parent),
 m_project(m_RaceDataList) {
    rootItem = new TreeItem();

    auto *worker = new Worker(m_CameraClipsList, m_InstrDataVector, m_PerformanceMap, m_RaceDataList);
    worker->moveToThread(&workerThread);
    connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);

    connect(this, &RaceTreeModel::readData, worker, &Worker::readData);
    connect(this, &RaceTreeModel::stop, worker, &Worker::stopWork);
    connect(worker, &Worker::ProgressStatus, this, &RaceTreeModel::handleProgress);
    connect(worker, &Worker::pathAvailable, this, &RaceTreeModel::handleNewInstrDataVector);



    connect(this, &RaceTreeModel::exportPremiere, worker, &Worker::exportPremiere);
    connect(this, &RaceTreeModel::planCut, worker, &Worker::planCut);
    connect(worker, &Worker::cutPlanned, this, &RaceTreeModel::narrationPlanned);
    connect(worker, &Worker::exportPremiereStarted, this, &RaceTreeModel::handleExportPremiereStarted);
    connect(worker, &Worker::exportPremiereFinished, this, &RaceTreeModel::handleExportPremiereFinished);


    connect(worker, &Worker::exportStarted, this, &RaceTreeModel::exportStarted);
    connect(worker, &Worker::exportFinished, this, &RaceTreeModel::exportFinished);
    connect(this, &RaceTreeModel::exportStats, worker, &Worker::exportStats);
    connect(this, &RaceTreeModel::exportGpx, worker, &Worker::exportGpx);
    connect(this, &RaceTreeModel::exportExpeditionCsvSignal, worker, &Worker::exportExpeditionCsv);
    connect(this, &RaceTreeModel::previewRouteAnimationSignal, worker, &Worker::previewRouteAnimation);
    connect(this, &RaceTreeModel::makeRouteAnimationSignal, worker, &Worker::makeRouteAnimation);
    connect(worker, &Worker::routePreviewReady, this, &RaceTreeModel::routePreviewReady);
    connect(this, &RaceTreeModel::downloadCurrentsSignal, worker, &Worker::downloadCurrents);
    connect(worker, &Worker::currentsDownloaded, this, &RaceTreeModel::currentsDownloaded);
    connect(this, &RaceTreeModel::findRaceTracksSignal, worker, &Worker::findRaceTracks);
    connect(this, &RaceTreeModel::previewRaceAnimationSignal, worker, &Worker::previewRaceAnimation);
    connect(this, &RaceTreeModel::makeRaceAnimationSignal, worker, &Worker::makeRaceAnimation);
    connect(worker, &Worker::raceTracksFound, this, &RaceTreeModel::raceTracksFound);
    connect(worker, &Worker::raceAnimationPreviewReady, this, &RaceTreeModel::raceAnimationPreviewReady);
    connect(this, &RaceTreeModel::previewMarkSignal, worker, &Worker::previewMark);
    connect(this, &RaceTreeModel::fitMarkSignal, worker, &Worker::fitMark);
    connect(worker, &Worker::markPreviewReady, this, &RaceTreeModel::markPreviewReady);
    connect(worker, &Worker::markFitted, this, &RaceTreeModel::markFitted);

    workerThread.start();
}

RaceTreeModel::~RaceTreeModel() {
    emit stop();   // A job under way: else the app stays until it is done
    // A job that handles events to see if it is stopped takes the wake-up of quit() too, and the thread sleeps on
    do {
        workerThread.quit();
    } while ( !workerThread.wait(200) );

    delete rootItem;
}

QModelIndex RaceTreeModel::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent))
        return {};

    TreeItem *parentItem;

    if (!parent.isValid())
        parentItem = rootItem;
    else
        parentItem = static_cast<TreeItem*>(parent.internalPointer());

    TreeItem *childItem = parentItem->child(row);
    if (childItem)
        return createIndex(row, column, childItem);

    return {};
}

QModelIndex RaceTreeModel::parent(const QModelIndex &index) const
{
    if (!index.isValid())
        return {};

    auto *childItem = static_cast<TreeItem*>(index.internalPointer());
    if ( childItem == nullptr )
        return {};

    TreeItem *parentItem = childItem->parentItem();

    if (parentItem == rootItem)
        return {};

    return createIndex(parentItem->row(), 0, parentItem);
}

int RaceTreeModel::rowCount(const QModelIndex &parent) const
{
    TreeItem *parentItem;
    if (parent.column() > 0)
        return 0;

    if (!parent.isValid())
        parentItem = rootItem;
    else
        parentItem = static_cast<TreeItem*>(parent.internalPointer());

    return parentItem->childCount();
}

int RaceTreeModel::columnCount(const QModelIndex &parent) const
{
    int i;
    if (parent.isValid()){
        i = static_cast<TreeItem*>(parent.internalPointer())->columnCount();
    }else{
        i = rootItem->columnCount();
    }

    return i;
}

QVariant RaceTreeModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};

    if (role != Qt::DisplayRole)
        return {};

    auto *item = static_cast<TreeItem*>(index.internalPointer());

    return item->data(index.column());
}

Qt::ItemFlags RaceTreeModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;

    return QAbstractItemModel::flags(index) | Qt::ItemIsEditable;
}

bool RaceTreeModel::setData(const QModelIndex &dataIndex, const QVariant &value, int role) {

    if (dataIndex.column() == 2){
        deleteItem(dataIndex);
        return true;
    }

    auto *item = static_cast<TreeItem*>(dataIndex.internalPointer());

    if ( item->setData(value, dataIndex.column()) )
    {
        if( item->isRace() ){

        }else{
            Chapter * chapter = item->getChapter();
            // Select the edited chapter first: chapterUpdated moves the timeline to its times, and the timeline
            // writes them to the selected chapter. With another chapter still selected, that one would get them.
            if (getSelectedChapter() != chapter) {
                QModelIndex newIdx = index(dataIndex.row(), 0, dataIndex.parent());
                m_selectionModel->setCurrentIndex(newIdx, QItemSelectionModel::SelectCurrent);
            }
            emit chapterUpdated(chapter->getUuid(), QString::fromStdString(chapter->getName()), chapter->getChapterType(),
                                chapter->getStartIdx(), chapter->getEndIdx(), chapter->getGunIdx());

        }
        emit dataChanged(dataIndex, dataIndex);

        m_project.raceDataChanged();
        emit isDirtyChanged();

        return true;
    }else{
        return false;
    }

}

QVariant RaceTreeModel::headerData(int section, Qt::Orientation orientation,
                               int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
        return rootItem->data(section);

    return {};
}

void RaceTreeModel::applyCameraSync() {
    const bool available = std::any_of(m_CameraClipsList.begin(), m_CameraClipsList.end(),
                                       [](const CameraClipInfo *clip) { return clip->gyroOffsetMs.has_value(); });
    const bool on = available && Project::gyroSyncWanted();
    Project::setGyroSynced(on);
    for ( auto clip : m_CameraClipsList )
        clip->setShiftMs(on ? clip->gyroOffsetMs.value_or(Project::manualCameraUtcOffset()) : 0);
    emit cameraUtcOffsetMsChanged();
}

void RaceTreeModel::setGyroSync(bool on) {
    Project::setGyroSyncWanted(on);
    applyCameraSync();
}

QVariantMap RaceTreeModel::gyroSync() const {
    const auto clips = m_CameraClipsList.size();
    const auto matched = std::count_if(m_CameraClipsList.begin(), m_CameraClipsList.end(),
                                       [](const CameraClipInfo *clip) { return clip->gyroOffsetMs.has_value(); });
    QString message;
    if ( clips == 0 ) message = "";
    else if ( matched == 0 ) message = "The camera's gyro did not match the compass";
    else if ( size_t(matched) == clips ) message = QString("All %1 clips matched the compass").arg(clips);
    else message = QString("%1 of %2 clips matched the compass, the others have the offset set by hand").arg(matched).arg(clips);
    return {{"available", matched > 0}, {"on", Project::gyroSynced()}, {"message", message}};
}

void RaceTreeModel::handleNewInstrDataVector() {
    applyCameraSync();

    // After the footage or logs changed: chapters of other data would point at the wrong moments
    if ( m_checkRacesAfterRead ){
        m_checkRacesAfterRead = false;
        if ( !racesFitData() ) {
            deleteAllRaces();
            m_project.raceDataChanged();
            emit isDirtyChanged();
        }
    }

    // Create GeoPath to be shown on a map
    m_geoPath.clearPath();
    for( auto &ii : m_InstrDataVector) {
        m_geoPath.addCoordinate(QGeoCoordinate(ii.loc.getLat(), ii.loc.getLon()));
    }
    emit fullPathReady(m_geoPath);

    makeRaceList();

    showRaceData();

    m_ulCurrentInstrDataIdx = 0;

    emit loadFinished();

    selectFirstChapter();
}

void RaceTreeModel::load(const QString &path) {
    // Keep the open project if the file can't be read
    if ( !QFileInfo(QUrl(path).toLocalFile()).isReadable() ){
        std::cerr << "Can't read project " << path.toStdString() << std::endl;
        return;
    }
    // Project::load adds the file's races to the list
    clearSelection();
    deleteAllRaces();
    m_project.reset();
    if ( m_project.load(path) ){
        m_checkRacesAfterRead = false;
        emit loadStarted();
        emit insta360PathChanged();
        emit nmeaPathChanged();
        emit logsTypeChanged();
        emit insta360ViewChanged();
        emit polarPathChanged();
        emit projectNameChanged();
        emit produceFolderChanged();
        emit routeChanged();
        emit isDirtyChanged();
        emit readData(m_project.insta360Path(),
                      m_project.logsType(), m_project.nmeaPath(), m_project.polarPath(), false);
    }
}

QVariantMap RaceTreeModel::projectSettings() const {
    return {{"insta360Path", m_project.insta360Path()}, {"nmeaPath", m_project.nmeaPath()},
            {"logsType", m_project.logsType() == "EXPEDITION" ? "EXPEDITION" : "YDVR"},   // Older projects: empty
            {"gpxPath", m_project.gpxPath()},
            {"raceInfoPath", m_project.raceInfoPath()}};
}

QString RaceTreeModel::applyProjectSettings(const QVariantMap &settings, bool newProject) {
    const QString insta360Path = settings["insta360Path"].toString();
    const QString nmeaPath = settings["nmeaPath"].toString();
    const QString logsType = settings["logsType"].toString();
    const QString gpxPath = settings["gpxPath"].toString();
    const QString raceInfoPath = settings["raceInfoPath"].toString();
    const bool ignoreCache = settings["ignoreCache"].toBool();
    const bool readNeeded = newProject || ignoreCache || insta360Path != m_project.insta360Path()
            || nmeaPath != m_project.nmeaPath() || logsType != projectSettings()["logsType"].toString();

    // Check everything before changing anything
    auto missing = [](const QString &url) { return !QFileInfo(QUrl(url).toLocalFile()).isDir(); };
    if ( readNeeded && missing(insta360Path) )
        return "Insta360 folder not found";
    if ( readNeeded && missing(nmeaPath) )
        return "Instrument logs folder not found";
    if ( !raceInfoPath.isEmpty() && (newProject || raceInfoPath != m_project.raceInfoPath()) && missing(raceInfoPath) )
        return "Race info folder not found";
    const bool importRoute = settings["importRoute"].toBool();
    SailedRoute route;   // Empty when there is no GPX file
    if ( importRoute && !gpxPath.isEmpty() ){
        QString error = routeFromGpx(settings["routeName"].toString(), settings["startName"].toString(), route);
        if ( !error.isEmpty() ) return error;
        // Keep the animation settings of the previous route
        if ( !newProject ) route.animation() = m_project.route().animation();
    }

    if ( newProject ){
        clearSelection();
        deleteAllRaces();
        m_project.reset();
        RaceTracksSettings tracks;
        tracks.ownName = QSettings().value(SETTINGS_BOAT_NAME, "").toString().toStdString();
        m_project.setRaceTracks(tracks);
    }
    if ( readNeeded ){
        m_project.setInsta360Path(insta360Path);
        m_project.setNmeaPath(nmeaPath);
        m_project.setLogsType(logsType);
    }
    if ( importRoute )
        m_project.setRoute(route);
    m_project.setGpxPath(gpxPath);
    m_project.setRaceInfoPath(raceInfoPath);

    emit projectNameChanged();
    emit produceFolderChanged();
    emit insta360PathChanged();
    emit nmeaPathChanged();
    emit logsTypeChanged();
    if ( newProject ) emit insta360ViewChanged();
    if ( newProject || importRoute ) emit routeChanged();
    emit isDirtyChanged();

    if ( readNeeded )
        readKeepingRaces(ignoreCache);
    return "";
}

RaceTreeModel::DataSpan RaceTreeModel::dataSpan() const {
    if ( m_InstrDataVector.empty() ) return {};
    return {m_InstrDataVector.size(), m_InstrDataVector.front().utc.getUnixTimeMs(),
            m_InstrDataVector.back().utc.getUnixTimeMs()};
}

void RaceTreeModel::clearSelection() {
    if ( m_selectionModel != nullptr )
        m_selectionModel->clear();
    m_selectedTreeIdx = QModelIndex();
    emit raceUnSelected();
}

void RaceTreeModel::readKeepingRaces(bool ignoreCache) {
    clearSelection();
    m_spanBeforeRead = dataSpan();
    m_checkRacesAfterRead = true;
    m_readStopped = false;
    emit loadStarted();
    emit readData(m_project.insta360Path(),
                  m_project.logsType(), m_project.nmeaPath(), m_project.polarPath(), ignoreCache);
}

bool RaceTreeModel::racesFitData() const {
    // Nothing read, or not all of it: that says nothing about the races
    if ( m_readStopped || m_InstrDataVector.empty() ) return true;
    if ( m_spanBeforeRead.count > 0 ) return dataSpan() == m_spanBeforeRead;
    // There was no data, e.g. the project's folders had been moved
    return std::all_of(m_RaceDataList.begin(), m_RaceDataList.end(),
                       [this](RaceData *race) { return race->getEndIdx() < m_InstrDataVector.size(); });
}

void RaceTreeModel::save() {
    if ( m_project.save() ) {
        emit isDirtyChanged();
    }
}

void RaceTreeModel::saveAs(const QString &path) {
    if ( m_project.saveAs(path) ) {
        emit projectNameChanged();
        emit produceFolderChanged();
        emit isDirtyChanged();
    }
}

void RaceTreeModel::handleProgress(const QString &state, int progress) {
    emit progressStatus(state, progress);
}

void RaceTreeModel::stopDataProcessing() {
    m_readStopped = true;
    emit stop();
}

void RaceTreeModel::seekToRacePathIdx(uint64_t racePathIdx) {
    m_ulCurrentInstrDataIdx = racePathIdx;
    emit racePathIdxChanged(racePathIdx);
}

qint64 RaceTreeModel::getIdxForUtc(uint64_t ulUtcMs) {
    // Now find the corresponding instr data idx
    for( qint64 i = 0; i < m_InstrDataVector.size(); i++){  // TODO don't alawys start from 0 but from the last idx
        if (m_InstrDataVector[i].utc.getUnixTimeMs() >= ulUtcMs ){
            m_ulCurrentInstrDataIdx = i;
            return m_ulCurrentInstrDataIdx;
        }
    }
    std::cerr << "clipPositionToRacePathIdx: No instr data found for " << ulUtcMs << std::endl;

    return -1;
}

void RaceTreeModel::showRaceData() {
    emit layoutAboutToBeChanged();

    delete rootItem;
    rootItem = new TreeItem();

    for ( RaceData *race : m_RaceDataList ){
        // Add race
        auto *raceTreeItem = new TreeItem(race, nullptr, rootItem);
        rootItem->appendChild(raceTreeItem);

        for( Chapter *chapter: race->getChapters() ) {
            // Add chapter
            auto *chapterTreeItem = new TreeItem(race, chapter, raceTreeItem);
            raceTreeItem->appendChild(chapterTreeItem);
        }
    }

    emit layoutChanged();
}

void RaceTreeModel::selectFirstChapter() {// Select the first chapter in the first race
    if( m_RaceDataList.empty() )
        return;

    auto firstRace = m_RaceDataList.front();

    // Show first race chapters on a map
    for( Chapter *chapter: firstRace->getChapters() ) {
        emit chapterAdded(chapter->getUuid(),QString::fromStdString(chapter->getName()),
                          chapter->getChapterType(),chapter->getStartIdx(),chapter->getEndIdx(),
                          chapter->getGunIdx());
    }

    QModelIndex top = index(0, 0, QModelIndex());
    if( firstRace->getChapters().empty() ){
        // Select first race
        m_selectionModel->setCurrentIndex(top, QItemSelectionModel::SelectCurrent);
    }else{
        // Select first chapter
        QModelIndex chapter = index(0, 0, top);
        m_selectionModel->setCurrentIndex(chapter, QItemSelectionModel::SelectCurrent);
    }
}


void RaceTreeModel::deleteAllRaces() {
    emit layoutAboutToBeChanged();

    // Delete underlying data
    for (RaceData *race: m_RaceDataList){
        race->getChapters().clear();
    }
    m_RaceDataList.clear();
    m_pCurrentRace = nullptr;

    // Delete view model
    rootItem->removeChildren(0, rootItem->childCount());

    emit layoutChanged();
}


void RaceTreeModel::deleteItem(QModelIndex itemIndex) {

    if (!itemIndex.isValid())
        return ;

    int rowToDelete = itemIndex.row();
    auto *itemToDelete = static_cast<TreeItem*>(itemIndex.internalPointer());
    TreeItem *parent = itemToDelete->parentItem();

    // Get new selection (before current item is removed and its index becomes invalid)
    QModelIndex parentIdx = itemIndex.parent();

    int newRow = rowToDelete;
    if ( newRow >= parent->childCount() - 1) // Extra 1, since we are going to remove the item
        newRow = parent->childCount() - 2;

    if ( newRow  <  0 ) {
        newRow = parentIdx.row();
        parentIdx = parentIdx.parent();
    }

    // Get ready for removal from the view model
    emit beginRemoveRows(itemIndex.parent(), rowToDelete, rowToDelete);

    // Remove from underlying data
    auto *race = const_cast<RaceData*>(itemToDelete->getRaceData());

    if( itemToDelete->isRace() ){
        m_RaceDataList.remove(race);
        m_project.raceDataChanged();
        emit isDirtyChanged();
    }else{
        auto *chapter = const_cast<Chapter *>(itemToDelete->getChapter());
        race->getChapters().remove(chapter);
        m_project.raceDataChanged();
        emit isDirtyChanged();
        emit chapterDeleted(chapter->getUuid());
    }

    // Remove from the view model
    parent->removeChild(itemToDelete);

    // Notify to redraw
    emit endRemoveRows();

    // Select neighboring item
    m_selectedTreeIdx = index(newRow, 0, parentIdx);
    m_selectionModel->setCurrentIndex(m_selectedTreeIdx, QItemSelectionModel::SelectCurrent);
}

void RaceTreeModel::addChapter() {
    // Find race to insert chapter into
    for(int raceRow = 0; raceRow < rootItem->childCount(); raceRow++){
        TreeItem *raceTreeItem = rootItem->child(raceRow);
        RaceData *race = raceTreeItem->getRaceData();
        if ( race->getStartIdx() <= m_ulCurrentInstrDataIdx && race->getEndIdx() >= m_ulCurrentInstrDataIdx){

            emit layoutAboutToBeChanged();
            // Found the race the UTC is pointing at
            // Add data to underlying storage
            
            // Make chapter one minute long starting at current UTC
            u_int64_t startIdx = m_ulCurrentInstrDataIdx;
            auto chapterStartMs = m_InstrDataVector[m_ulCurrentInstrDataIdx].utc.getUnixTimeMs() - 30000;
            for(;startIdx > 0; startIdx--){
                if (m_InstrDataVector[startIdx].utc.getUnixTimeMs() <= chapterStartMs)
                    break;
            }
            
            u_int64_t endIdx = m_ulCurrentInstrDataIdx;
            auto chapterEndMs = m_InstrDataVector[m_ulCurrentInstrDataIdx].utc.getUnixTimeMs() + 30000;
            for(;endIdx <= race->getEndIdx(); endIdx++){
                if (m_InstrDataVector[endIdx].utc.getUnixTimeMs() >= chapterEndMs)
                    break;
            }

            int chapterNum = raceTreeItem->childCount() + 1;
            std::string chapterName = "Chapter " + std::to_string(chapterNum);


            auto *chapter = new Chapter(startIdx, endIdx);
            chapter->SetName(chapterName);
            race->insertChapter(chapter);

            // Add data to the view model
            auto *chapterTreeItem = new TreeItem(race, chapter, raceTreeItem);
            int chapterRow = raceTreeItem->insertChapterChild(chapterTreeItem);

            m_project.raceDataChanged();
            emit isDirtyChanged();
            emit chapterAdded(chapter->getUuid(), QString::fromStdString(chapter->getName()), chapter->getChapterType(),
                                 chapter->getStartIdx(),  chapter->getEndIdx(), chapter->getGunIdx());
            emit layoutChanged();

            // Select newly added chapter
            QModelIndex raceIndex = index(raceRow, 0 , QModelIndex());
            m_selectedTreeIdx = index(chapterRow, 0, raceIndex);
            m_selectionModel->setCurrentIndex(m_selectedTreeIdx, QItemSelectionModel::SelectCurrent);

            return;
        }
    }
    std::cerr << "No race found for the new chapter" << std::endl;
}

void RaceTreeModel::updateRace(const QString &raceName){
    emit layoutAboutToBeChanged();
    RaceData *race = getSelectedRace();

    race->SetName(raceName.toStdString());
    m_project.raceDataChanged();

    emit isDirtyChanged();
    emit layoutChanged();
}

void RaceTreeModel::updateChapter(const QString &uuid, const QString &chapterName, ChapterTypes::ChapterType chapterType, uint64_t startIdx,
                                  uint64_t endIdx, uint64_t gunIdx) {

    Chapter *chapter = getSelectedChapter();
    if ( chapter == nullptr ){
        std::cerr << "No chapter selected" << std::endl;
        return;
    }

    if ( chapter->getUuid() == uuid ) {
        emit layoutAboutToBeChanged();

        chapter->SetName(chapterName.toStdString());
        chapter->setChapterType(ChapterTypes::ChapterType(chapterType));
        chapter->setStartIdx(startIdx);
        chapter->setEndIdx(endIdx);
        chapter->SetGunIdx(gunIdx);
        chapter->setAuto(false);
        m_project.raceDataChanged();
        emit isDirtyChanged();
        emit layoutChanged();

    }else{
        std::cerr << "Chapter uuid mismatch" << std::endl;
    }

}

void RaceTreeModel::updateChapterStartIdx(uint64_t idx) {
    Chapter *chapter = getSelectedChapter();
    if ( chapter == nullptr ){
        std::cerr << "No chapter selected" << std::endl;
        return;
    }
    // The timeline also writes the times back when a chapter is selected: that is not an edit
    if ( chapter->getStartIdx() == idx ) return;
    chapter->setStartIdx(idx);
    chapter->setAuto(false);
    m_project.raceDataChanged();
    emit isDirtyChanged();
}

void RaceTreeModel::updateChapterEndIdx(uint64_t idx) {
    Chapter *chapter = getSelectedChapter();
    if ( chapter == nullptr ){
        std::cerr << "No chapter selected" << std::endl;
        return;
    }
    // The timeline also writes the times back when a chapter is selected: that is not an edit
    if ( chapter->getEndIdx() == idx ) return;
    chapter->setEndIdx(idx);
    chapter->setAuto(false);
    m_project.raceDataChanged();
    emit isDirtyChanged();
}

void RaceTreeModel::updateChapterGunIdx(uint64_t idx) {
    Chapter *chapter = getSelectedChapter();
    if ( chapter == nullptr ){
        std::cerr << "No chapter selected" << std::endl;
        return;
    }
    // The timeline also writes the times back when a chapter is selected: that is not an edit
    if ( chapter->getGunIdx() == idx ) return;
    chapter->SetGunIdx(idx);
    chapter->setAuto(false);
    m_project.raceDataChanged();
    emit isDirtyChanged();
}

void RaceTreeModel::splitRace() {
    if ( m_ulCurrentInstrDataIdx == 0){
        std::cerr << "Ignore split " << std::endl;
        return;
    }

    // Find the race to be split
    for( int i = 0; i < rootItem->childCount(); i++) {
        TreeItem *prevRaceTreeItem = rootItem->child(i);
        RaceData *prevRace = prevRaceTreeItem->getRaceData();
        if (prevRace->getStartIdx() <= m_ulCurrentInstrDataIdx && prevRace->getEndIdx() >= m_ulCurrentInstrDataIdx) {
            emit layoutAboutToBeChanged();

            // Determine the new end of old race
            uint64_t ulPrevRaceEndIdx = m_ulCurrentInstrDataIdx - 1;
            // Old race duration
            uint64_t ulPrevRaceStartMs = m_InstrDataVector[prevRace->getStartIdx()].utc.getUnixTimeMs();
            uint64_t ulPrevRaceEndMs = m_InstrDataVector[ulPrevRaceEndIdx].utc.getUnixTimeMs();

            if ((ulPrevRaceEndMs - ulPrevRaceStartMs) <= 2000 ){
                std::cerr << "Old race will be too short" << std::endl;
                return;
            }

            // Determine new race start and end idx
            uint64_t newRaceStartIdx = m_ulCurrentInstrDataIdx;
            uint64_t newRaceEndIdx = m_InstrDataVector.size() - 1;

            // Check if there is a race after that and adjust newRaceEndIdx if necessary

            int nextRaceIdx = i+1;
            if ( nextRaceIdx < rootItem->childCount() ){
                TreeItem *nextRaceTreeItem = rootItem->child(nextRaceIdx);
                RaceData *nextRace = nextRaceTreeItem->getRaceData();
                newRaceEndIdx = nextRace->getStartIdx() - 1;
            }

            // Move chapters from old race to the new race if necessary
            QList<TreeItem *> replants;
            int prevChaptersNum = prevRaceTreeItem->childCount();
            int removeFrom = -1;
            int removeFromCount = 0;
            for( int j = 0; j < prevChaptersNum; j++){
                TreeItem *chapterItem = prevRaceTreeItem->child(j);
                Chapter *chapter = chapterItem->getChapter();
                if ( chapter->getStartIdx() >= newRaceStartIdx && chapter->getEndIdx() <= newRaceEndIdx){
                    if ( removeFrom == -1 )
                        removeFrom = j;
                    replants.append(chapterItem);
                    removeFromCount++;
                }
            }

            if ( removeFromCount != 0 ){
                // Remove from the old underlying data
                prevRace->removeChapters(removeFrom, removeFromCount);
                // Remove from the old race view model
                prevRaceTreeItem->removeChildren(removeFrom, removeFromCount);
            }

            // Adjust end of old race
            prevRace->setEndIdx(ulPrevRaceEndIdx);

            // Create new race
            auto *race = new RaceData(newRaceStartIdx, newRaceEndIdx);
            race->SetName("New race");

            // Add chapters to the new race
            for( TreeItem *chapterItem: replants){
                Chapter *chapter = chapterItem->getChapter();
                race->insertChapter(chapter);
            }

            m_RaceDataList.push_back(race);

            // Add data to the view model
            auto *raceTreeItem = new TreeItem(race, nullptr, rootItem);
            rootItem->appendChild(raceTreeItem);
            for ( Chapter *chapter: race->getChapters() ){
                auto *chapterTreeItem = new TreeItem(race, chapter, raceTreeItem);
                raceTreeItem->appendChild(chapterTreeItem);
            }

            m_project.raceDataChanged();
            emit isDirtyChanged();
            emit layoutChanged();
            return;
        }
    }

    std::cerr << "No race found to be split" << std::endl;
}


bool RaceTreeModel::isRaceSelected() const {
    if (!m_selectedTreeIdx.isValid())
        return false;

    auto *pSelectedItem = static_cast<TreeItem*>(m_selectedTreeIdx.internalPointer());

    return pSelectedItem->isRace();
}

bool RaceTreeModel::isChapterSelected() const {
    if (!m_selectedTreeIdx.isValid())
        return false;

    return !isRaceSelected();
}

QString RaceTreeModel::getSelectedName() const{
    if (isRaceSelected()){
        auto *pSelectedItem = static_cast<TreeItem*>(m_selectedTreeIdx.internalPointer());
        return QString::fromStdString(pSelectedItem->getRaceData()->getName());
    }else if ( isChapterSelected() ) {
        auto *pSelectedItem = static_cast<TreeItem *>(m_selectedTreeIdx.internalPointer());
        return QString::fromStdString(pSelectedItem->getChapter()->getName());
    }else{
        return "Nothing selected";
    }
}

Chapter *RaceTreeModel::getSelectedChapter() const {
    if ( isChapterSelected() ) {
        auto *pSelectedItem = static_cast<TreeItem *>(m_selectedTreeIdx.internalPointer());
        return pSelectedItem->getChapter();
    }else{
        return nullptr;
    }
}

RaceData *RaceTreeModel::getSelectedRace() const {
    auto *pSelectedItem = static_cast<TreeItem *>(m_selectedTreeIdx.internalPointer());
    return pSelectedItem->getRaceData();
}

void RaceTreeModel::currentChanged(QModelIndex current, QModelIndex previous) {
    m_selectedTreeIdx = current;

    if (!current.isValid())
        return ;

    auto newRace = static_cast<TreeItem*>(current.internalPointer())->getRaceData();
    bool chaptersWereDeleted = false;
    if ( previous.isValid()){
        auto *treeItem = static_cast<TreeItem*>(previous.internalPointer());
        auto prevRace = treeItem->getRaceData();

        if ( newRace != prevRace ){
            chaptersWereDeleted = true; // onRaceUnSelected signal below clears all chapters from the map
            emit raceUnSelected();
        }

        if ( !treeItem->isRace() ){
            emit chapterUnSelected(treeItem->getChapter()->getUuid());
        }
    }

    m_pCurrentRace = newRace;

    if ( chaptersWereDeleted ){
        // All chapter map elements are removed from the map now, so we need to add them back
        for( Chapter *chapter: m_pCurrentRace->getChapters() ){
            emit chapterAdded(chapter->getUuid(),QString::fromStdString(chapter->getName()),
                              chapter->getChapterType(),chapter->getStartIdx(),chapter->getEndIdx(),
                              chapter->getGunIdx());
        }
    }

    if ( isChapterSelected() ){
        // If the race has changed we need to emit raceSelected signal
        emit raceSelected(QString::fromStdString(m_pCurrentRace->getName()),
                          m_pCurrentRace->getStartIdx(), m_pCurrentRace->getEndIdx());

        Chapter *chapter = getSelectedChapter();
        emit chapterSelected(chapter->getUuid(), QString::fromStdString(chapter->getName()),
                             chapter->getChapterType(), chapter->getStartIdx(),  chapter->getEndIdx(),
                             chapter->getGunIdx());
    }else{
        emit raceSelected(QString::fromStdString(m_pCurrentRace->getName()),
                          m_pCurrentRace->getStartIdx(), m_pCurrentRace->getEndIdx());
    }

}



Q_INVOKABLE void RaceTreeModel::selectionChanged(QItemSelection selected, QItemSelection deselected){
    Q_UNUSED(selected);
    Q_UNUSED(deselected);
}

void RaceTreeModel::makeRaceList() {

    // If project we just finished to read contains no races, create one
    if( m_RaceDataList.empty() ){
        m_pCurrentRace = nullptr;
        if ( m_InstrDataVector.empty() ) return;   // No footage or logs found
        QDateTime raceTime = QDateTime::fromMSecsSinceEpoch(qint64(m_InstrDataVector[0].utc.getUnixTimeMs()));
        std::string raceName = "Race " + raceTime.toString("yyyy-MM-dd hh:mm").toStdString();

        auto *race = new RaceData(0, m_InstrDataVector.size() - 1);
        race->SetName(raceName);

        m_RaceDataList.push_back(race);
    }

    m_pCurrentRace = m_RaceDataList.front();
}

QString RaceTreeModel::getTimeString(uint64_t idx) const{
    if ( idx < m_InstrDataVector.size() ) {
        auto dt = QDateTime::fromMSecsSinceEpoch(qint64(m_InstrDataVector[idx].utc.getUnixTimeMs()));
        QString tz = dt.timeZoneAbbreviation();
        return dt.toString("hh:mm:ss") + " " + tz;
    }else{
        return "??:??:??";
    }

}

QVariantMap RaceTreeModel::getInstrValues(qint64 idx) const {
    QVariantMap values;
    if ( idx < 0 || idx >= qint64(m_InstrDataVector.size()) ){
        values["time"] = "??:??:??";
        values["twa"] = qQNaN();
        values["awa"] = qQNaN();
        return values;
    }
    const InstrumentInput &ii = m_InstrDataVector[idx];
    uint64_t utcMs = ii.utc.getUnixTimeMs();
    auto dt = QDateTime::fromMSecsSinceEpoch(qint64(utcMs));
    values["time"] = dt.toString("hh:mm:ss.zzz").chopped(2) + " " + dt.timeZoneAbbreviation();
    values["twa"] = ii.twa.isValid(utcMs) ? ii.twa.getDegrees() : qQNaN();
    values["awa"] = ii.awa.isValid(utcMs) ? ii.awa.getDegrees() : qQNaN();
    return values;
}

Chapter *RaceTreeModel::gunChapter() const {
    auto hasGun = [this](const Chapter *chapter) {
        return chapter->getChapterType() == ChapterTypes::START && chapter->getGunIdx() < m_InstrDataVector.size();
    };
    if ( Chapter *selected = getSelectedChapter(); selected != nullptr && hasGun(selected) )
        return selected;
    if ( m_pCurrentRace != nullptr ){
        for ( Chapter *chapter : m_pCurrentRace->getChapters() ){
            if ( hasGun(chapter) ) return chapter;
        }
    }
    return nullptr;
}

qint64 RaceTreeModel::gunUtcMs() const {
    const Chapter *chapter = gunChapter();
    return chapter == nullptr ? -1 : qint64(m_InstrDataVector[chapter->getGunIdx()].utc.getUnixTimeMs());
}

qint64 RaceTreeModel::heardGunUtcMs(qint64 nearUtcMs) const {
    constexpr double REACH_SEC = 4, BEFORE_SEC = 2, AFTER_SEC = 2;   // Around the search: what a tone is told by
    if ( !Project::gyroSynced() ) return -1;
    const qint64 clipUtcMs = nearUtcMs - Project::cameraUtcOffset();
    for ( const CameraClipInfo *clip : m_CameraClipsList ){
        const auto from = qint64(clip->getClipStartUtcMs());
        if ( !clip->gyroOffsetMs || clipUtcMs < from || clipUtcMs > qint64(clip->getClipEndUtcMs()) ) continue;
        // The preview is the same recording in a smaller file
        const std::string &file = clip->getPreviewFileName().empty() ? clip->getFileName() : clip->getPreviewFileName();
        const double soundFrom = double(clipUtcMs - from) / 1000 - REACH_SEC - BEFORE_SEC;
        const auto tones = ToneDetector::find(AudioReader::read(file, soundFrom, 2 * REACH_SEC + BEFORE_SEC + AFTER_SEC));
        const ToneDetector::Tone *best = nullptr;
        for ( const auto &tone : tones ){
            if ( std::abs(tone.atSec - REACH_SEC - BEFORE_SEC) <= REACH_SEC && (best == nullptr || tone.score > best->score) )
                best = &tone;
        }
        return best == nullptr ? -1 : from + qint64(std::llround((soundFrom + best->atSec) * 1000)) + Project::cameraUtcOffset();
    }
    return -1;
}

QString RaceTreeModel::findGun() {
    Chapter *chapter = gunChapter();
    if ( chapter == nullptr ) return "Select a race with a Start chapter";
    if ( !Project::gyroSynced() ) return "Sync by the camera's gyro first";
    const qint64 was = gunUtcMs(), heard = heardGunUtcMs(was);
    if ( heard < 0 ) return "No start signal heard within 4 s of the gun";
    // The epoch nearest to it
    auto it = std::lower_bound(m_InstrDataVector.begin(), m_InstrDataVector.end(), uint64_t(heard),
                               [](const InstrumentInput &ii, uint64_t utc) { return ii.utc.getUnixTimeMs() < utc; });
    if ( it == m_InstrDataVector.end() ||
         (it != m_InstrDataVector.begin() && uint64_t(heard) - std::prev(it)->utc.getUnixTimeMs() < it->utc.getUnixTimeMs() - uint64_t(heard)) )
        --it;
    const auto idx = uint64_t(it - m_InstrDataVector.begin());
    if ( idx < chapter->getStartIdx() || idx > chapter->getEndIdx() ) return "The signal heard is outside the Start chapter";
    const QString time = getInstrValues(qint64(idx))["time"].toString();
    if ( idx == chapter->getGunIdx() ) return "The gun is where it is heard, " + time;
    chapter->SetGunIdx(idx);
    chapter->setAuto(false);
    m_project.raceDataChanged();
    emit isDirtyChanged();
    if ( chapter == getSelectedChapter() )   // The timeline shows it
        emit chapterUpdated(chapter->getUuid(), QString::fromStdString(chapter->getName()), chapter->getChapterType(),
                            chapter->getStartIdx(), chapter->getEndIdx(), chapter->getGunIdx());
    return "The gun is now where it is heard, " + time;
}

void RaceTreeModel::exportToPremiere(const QString &produceFolder, const QString &prprojFile, bool withNarration) {
    if ( m_pCurrentRace == nullptr ){
        emit exportPremiereFinished("Select a race first");
        return;
    }
    m_exportInputs = inputsNow();
    QJsonObject voiceover;
    if ( withNarration ){
        const QString srt = Workflow::narrationFile(m_project, premiereManifest());
        voiceover = Workflow::voiceover(Workflow::adjustedFile(srt), Workflow::narrationIntroSec(m_project, srt));
        if ( voiceover["lines"].toArray().isEmpty() ) voiceover = {};
    }
    emit exportPremiere(produceFolder, prprojFile, polarPath(), cameraUtcOffsetMs(), projectName(),
                        qint64(m_pCurrentRace->getStartIdx()), qint64(m_pCurrentRace->getEndIdx()),
                        routeJob(), exportRaceJob(), m_project.raceInfoPath(), voiceover);
}

QJsonObject RaceTreeModel::exportRaceJob() const {
    return m_project.raceTracks().selectionMade && !m_project.raceTracks().boats.empty() ? raceJob() : QJsonObject();
}

QVariantMap RaceTreeModel::narration() const {
    const QString manifest = premiereManifest();
    const QString srt = Workflow::narrationFile(m_project, manifest);
    const QString plan = Workflow::planFile(m_project, manifest);
    QString error;
    if ( projectName() == "Untitled" ) error = "Save the project first: the narration gets its name";
    else if ( plan.isEmpty() ) error = "The project is not in a race folder: save it in <race>/80-SAILVUE/10-PROJECTS";
    else if ( m_pCurrentRace == nullptr ) error = "Select a race in the main window first";
    // <race>/60-VOICEOVER/<project>/<file> -> <race>
    const QString root = QDir::cleanPath(QFileInfo(plan).path() + "/../..");
    return {{"srt", srt}, {"srtExists", QFileInfo::exists(srt)}, {"newSrt", Workflow::newNarrationFile(m_project, manifest)},
            {"planFile", plan}, {"notesFile", plan.isEmpty() ? QString() : root + "/20-DATA/narrative-notes.md"},
            {"error", error}};
}

double RaceTreeModel::templateIntroSec() const {
    return PremiereTemplate::introSec(PremiereManifest::templatePath()).value_or(-1);
}

void RaceTreeModel::planNarration() {
    if ( const QString error = narration()["error"].toString(); !error.isEmpty() ){
        emit narrationPlanned(error, {});
        return;
    }
    emit planCut(Workflow::planFile(m_project, premiereManifest()), produceFolder(), cameraUtcOffsetMs(), projectName(),
                 qint64(m_pCurrentRace->getStartIdx()), qint64(m_pCurrentRace->getEndIdx()),
                 routeJob(), exportRaceJob(), m_project.raceInfoPath());
}

QVariantMap RaceTreeModel::premiereExportInfo(const QString &prprojUrl) const {
    QVariantMap info;
    info["raceName"] = m_pCurrentRace ? QString::fromStdString(m_pCurrentRace->getName()) : QString();
    info["chapters"] = m_pCurrentRace ? int(m_pCurrentRace->getChapters().size()) : 0;
    info["hasRoute"] = !m_project.route().isEmpty();
    auto templatePath = PremiereManifest::templatePath();
    info["templatePath"] = QString::fromStdString(templatePath.string());
    info["templateExists"] = std::filesystem::exists(templatePath);
    QString local = QUrl(prprojUrl).toLocalFile();
    if ( local.isEmpty() ) {
        info["projectPath"] = QString();
        info["projectExists"] = false;
    } else {
        auto prproj = PremiereManifest::prprojPathFor(local.toStdString());
        info["projectPath"] = QString::fromStdString(prproj.string());
        info["projectExists"] = std::filesystem::exists(prproj);
    }
    const QString suggested = Workflow::newPremiereProject(projectName());
    info["suggestedProject"] = suggested.isEmpty() ? QString() : QUrl::fromLocalFile(suggested).toString();
    info["otherOwners"] = Workflow::otherOwners(QUrl(produceFolder()).toLocalFile(), projectName());
    QStringList remade, notes;
    for ( const auto &step : Workflow::steps(m_project, Workflow::inputs(m_project, m_pCurrentRace, m_InstrDataVector),
                                             premiereManifest()) ){
        if ( step.state == "redo" && (step.key == "route" || step.key == "race") )
            remade << (step.key == "route" ? "Route animation: " : "Race animation: ") + step.reason;
        if ( step.state == "redo" && step.key == "narration" )
            notes << step.reason + ", and the narration was written before: some lines may be off their footage.";
        if ( step.state == "redo" && step.key == "voices" )
            notes << "The lines were changed since their voices were made. These are the earlier ones.";
    }
    info["remade"] = remade;
    const QString srt = Workflow::narrationFile(m_project, premiereManifest());
    const QJsonObject voices = Workflow::voiceover(Workflow::adjustedFile(srt), -1);
    const int lines = int(voices["lines"].toArray().size()), missing = voices["missing"].toInt();
    if ( !QFileInfo::exists(srt) )
        notes = QStringList{"No narration is written yet."};
    else if ( lines == 0 )
        notes = QStringList{"The narration has no voices yet."};
    else if ( missing > 0 )
        notes.prepend(QString("%1 of its %2 lines have no MP3 beside it: they get a caption only.").arg(missing).arg(lines + missing));
    if ( lines > 0 && Workflow::narrationIntroSec(m_project, srt) < 0 )
        notes << "It is not known how long an intro the narration was written for: Build First Cut places it as written.";
    info["narrationLines"] = lines;
    info["narrationNote"] = notes.join("\n");
    return info;
}

QVariantMap RaceTreeModel::readGpx(const QString &url) {
    std::string error;
    QVariantList routes;
    QVariantList waypoints;
    if ( m_gpxFile.load(QUrl(url).toLocalFile().toStdString(), error) ){
        for (const auto &r : m_gpxFile.routes()) {
            routes.append(QVariantMap{{"name", QString::fromStdString(r.name)}, {"points", int(r.points.size())}});
        }
        for (const auto &w : m_gpxFile.waypoints()) {
            waypoints.append(QString::fromStdString(w.name));
        }
    }
    return {{"error", QString::fromStdString(error)}, {"routes", routes}, {"waypoints", waypoints}};
}

QString RaceTreeModel::routeFromGpx(const QString &routeName, const QString &startName, SailedRoute &sailed) const {
    const GpxRoute *route = m_gpxFile.findRoute(routeName.toStdString());
    const RoutePoint *start = m_gpxFile.findWaypoint(startName.toStdString());
    if ( route == nullptr ) return "Route " + routeName + " not found";
    if ( start == nullptr ) return "Waypoint " + startName + " not found";

    sailed = SailedRoute(*route, *start);
    if ( sailed.isEmpty() ) return "Route " + routeName + " has no points";
    return "";
}

void RaceTreeModel::setRouteAnimation(double durationSec, double rotationDeg) {
    bool wasDirty = m_project.isDirty();
    m_project.setRouteAnimation(durationSec, rotationDeg);
    emit routeChanged();
    if ( m_project.isDirty() != wasDirty )
        emit isDirtyChanged();
}

void RaceTreeModel::setRouteCurrents(const QVariantMap &style) {
    CurrentStyle s = CurrentStyle::fromJson(QJsonObject::fromVariantMap(style));
    if ( s == m_project.route().animation().currents ) return;
    m_project.route().animation().currents = s;
    m_project.routeChanged();
    emit routeChanged();
    emit isDirtyChanged();
}

QJsonObject RaceTreeModel::routeJob() const {
    QJsonObject job = m_project.route().toJson();
    job["gunUtcMs"] = gunUtcMs();
    job["record"] = Workflow::clipRecord(m_project, "route", Workflow::inputs(m_project, m_pCurrentRace, m_InstrDataVector));
    return job;
}

void RaceTreeModel::previewRouteAnimation() {
    // A new file name each time, so QML's Image doesn't show a cached preview
    QString png = QDir::temp().filePath(QString("sailvue-route-preview-%1.png").arg(++m_previewCount));
    emit previewRouteAnimationSignal(routeJob(), png);
}

void RaceTreeModel::makeRouteAnimation(const QString &produceFolder) {
    emit makeRouteAnimationSignal(produceFolder, routeJob());
}

QString RaceTreeModel::tidetechApiKey() const {
    return QString::fromStdString(CurrentSource::apiKey());
}

void RaceTreeModel::setTidetechApiKey(const QString &key) {
    CurrentSource::setApiKey(key.toStdString());
}

QString RaceTreeModel::currentsArchive() const {
    auto dir = CurrentSource::archiveDir();
    return dir.empty() ? QString() : QUrl::fromLocalFile(QString::fromStdString(dir.string())).toString();
}

void RaceTreeModel::setCurrentsArchive(const QString &folderUrl) {
    CurrentSource::setArchiveDir(QUrl(folderUrl).toLocalFile().toStdString());
}

void RaceTreeModel::downloadCurrents() {
    emit downloadCurrentsSignal(m_project.route().toJson());
}

QVariantMap RaceTreeModel::route() const {
    const SailedRoute &r = m_project.route();
    QVariantList points;
    for (const auto &p : r.points()) {
        points.append(QVariantMap{{"name", QString::fromStdString(p.name)}, {"lat", p.lat}, {"lon", p.lon}});
    }
    return {{"hasRoute", !r.isEmpty()},
            {"routeName", QString::fromStdString(r.routeName())},
            {"startName", QString::fromStdString(r.startName())},
            {"points", points},
            {"durationSec", r.animation().durationSec},
            {"rotationDeg", r.animation().rotationDeg},
            {"currents", r.animation().currents.toJson().toVariantMap()},
            {"hasGun", gunUtcMs() >= 0}};
}

QJsonObject RaceTreeModel::raceJob(QString *reason) const {
    auto fail = [&](const QString &why) {
        if ( reason ) *reason = why;
        return QJsonObject();
    };
    if ( m_project.route().isEmpty() )
        return fail("Choose the course GPX first: File > Project settings");
    if ( m_project.logsType() == "EXPEDITION" || m_project.nmeaPath().isEmpty() )
        return fail("The AIS is read from YDVR files: the project's logs must be a YDVR folder");
    if ( m_pCurrentRace == nullptr )
        return fail("Select a race first");
    qint64 gun = gunOrFoundUtcMs();
    if ( gun < 0 )
        return fail("The gun time is not known: add a start chapter with it to the race");
    auto endIdx = std::min<qint64>(qint64(m_pCurrentRace->getEndIdx()), qint64(m_InstrDataVector.size()) - 1);
    if ( endIdx < 0 )
        return fail("Read the data first");
    QJsonObject job;
    job["ydvrDir"] = QUrl(m_project.nmeaPath()).toLocalFile();
    job["route"] = m_project.route().toJson();
    job["gunUtcMs"] = gun;
    job["raceStartIdx"] = qint64(m_pCurrentRace->getStartIdx());
    job["raceEndIdx"] = endIdx;
    job["raceEndUtcMs"] = qint64(m_InstrDataVector[endIdx].utc.getUnixTimeMs());
    job["settings"] = m_project.raceTracks().toJson();
    job["pingedLine"] = pingedStartLine().toJson();
    job["record"] = Workflow::clipRecord(m_project, "race", Workflow::inputs(m_project, m_pCurrentRace, m_InstrDataVector));
    if ( reason ) reason->clear();
    return job;
}

StartLine RaceTreeModel::pingedStartLine() const {
    return CourseEventsFinder::pingedLine(m_InstrDataVector, m_project.route(), gunOrFoundUtcMs());
}

QString RaceTreeModel::startLineName() const {
    return MarkCloseUpMaker::START_LINE;
}

QVariantMap RaceTreeModel::startLineInfo() const {
    StartLine pinged = pingedStartLine();
    const StartLine &user = m_project.route().startLine();
    StartLine line = user.over(pinged);
    auto movedM = [](bool has, double lat, double lon, bool pHas, double pLat, double pLon) {
        return has && pHas ? SailedRoute::distanceM({"", lat, lon}, {"", pLat, pLon}) : 0.0;
    };
    return {{"pinged", pinged.valid()},
            {"valid", line.valid()},
            {"lengthM", line.lengthM()},
            {"hasPort", line.hasPort()},
            {"hasStbd", line.hasStbd()},
            {"portMovedM", movedM(user.hasPort(), user.portLat, user.portLon, pinged.hasPort(), pinged.portLat, pinged.portLon)},
            {"stbdMovedM", movedM(user.hasStbd(), user.stbdLat, user.stbdLon, pinged.hasStbd(), pinged.stbdLat, pinged.stbdLon)},
            {"userPlaced", !user.empty()}};
}

void RaceTreeModel::moveStartLineEndToImagePoint(bool port, const QVariantMap &geometry, double fx, double fy) {
    RoutePoint p = MarkCloseUpMaker::positionAt(QJsonObject::fromVariantMap(geometry), fx, fy);
    m_project.route().setStartLineEnd(port, p.lat, p.lon);
    m_project.routeChanged();
    emit routeChanged();
    emit isDirtyChanged();
}

void RaceTreeModel::resetStartLine() {
    if ( m_project.route().startLine().empty() ) return;
    m_project.route().resetStartLine();
    m_project.routeChanged();
    emit routeChanged();
    emit isDirtyChanged();
}

QVariantMap RaceTreeModel::raceTracksInfo() const {
    QString reason;
    QJsonObject job = raceJob(&reason);
    return {{"canCreate", !job.isEmpty()},
            {"reason", reason},
            {"gunUtcMs", job.isEmpty() ? QVariant() : QVariant(job["gunUtcMs"].toInteger())},
            {"lastBoatName", QSettings().value(SETTINGS_BOAT_NAME, "").toString()},
            {"settings", m_project.raceTracks().toJson().toVariantMap()}};
}

void RaceTreeModel::setRaceTracks(const QVariantMap &settings) {
    bool wasDirty = m_project.isDirty();
    m_project.setRaceTracks(RaceTracksSettings::fromJson(QJsonObject::fromVariantMap(settings)));
    if ( const auto &name = m_project.raceTracks().ownName; !name.empty() )
        QSettings().setValue(SETTINGS_BOAT_NAME, QString::fromStdString(name));
    if ( m_project.isDirty() != wasDirty )
        emit isDirtyChanged();
}

void RaceTreeModel::findRaceTracks(const QVariantMap &settings, bool ignoreCache) {
    setRaceTracks(settings);
    QString reason;
    QJsonObject job = raceJob(&reason);
    if ( job.isEmpty() ) {
        emit raceTracksFound({}, reason);
        return;
    }
    emit findRaceTracksSignal(job, ignoreCache);
}

void RaceTreeModel::previewRaceAnimation(double atFraction) {
    QString reason;
    QJsonObject job = raceJob(&reason);
    if ( job.isEmpty() ) {
        emit raceAnimationPreviewReady("", reason);
        return;
    }
    QString png = QDir::temp().filePath(QString("sailvue-race-preview-%1.png").arg(++m_previewCount));
    emit previewRaceAnimationSignal(job, png, atFraction);
}

void RaceTreeModel::makeRaceAnimation(const QString &produceFolder) {
    QString reason;
    QJsonObject job = raceJob(&reason);
    if ( job.isEmpty() ) {
        emit exportFinished(reason);
        return;
    }
    emit makeRaceAnimationSignal(produceFolder, job);
}

QVariantList RaceTreeModel::marks() const {
    QVariantList list;
    std::set<std::string> seen;
    const SailedRoute &route = m_project.route();
    for (const auto &p : route.points()) {
        if ( !seen.insert(p.name).second ) continue;
        double movedM = p.moved() ? SailedRoute::distanceM({"", p.gpxLat, p.gpxLon}, p) : 0;
        list.append(QVariantMap{{"name", QString::fromStdString(p.name)}, {"lat", p.lat}, {"lon", p.lon},
                                {"moved", p.moved()}, {"movedM", movedM}, {"isStart", p.name == route.startName()}});
    }
    return list;
}

void RaceTreeModel::moveMark(const QString &name, double lat, double lon) {
    if ( !m_project.route().moveMark(name.toStdString(), lat, lon) ) return;
    m_project.routeChanged();
    emit routeChanged();
    emit isDirtyChanged();
}

void RaceTreeModel::resetMark(const QString &name) {
    if ( !m_project.route().resetMark(name.toStdString()) ) return;
    m_project.routeChanged();
    emit routeChanged();
    emit isDirtyChanged();
}

void RaceTreeModel::previewMark(const QString &name, double viewWidthM) {
    QString reason;
    QJsonObject job = raceJob(&reason);
    if ( job.isEmpty() ) {
        // Without a race the close-up still shows the mark, with no tracks
        job["route"] = m_project.route().toJson();
    }
    QString png = QDir::temp().filePath(QString("sailvue-mark-preview-%1.png").arg(++m_previewCount));
    emit previewMarkSignal(job, name, png, viewWidthM);
}

void RaceTreeModel::moveMarkToImagePoint(const QString &name, const QVariantMap &geometry, double fx, double fy) {
    RoutePoint p = MarkCloseUpMaker::positionAt(QJsonObject::fromVariantMap(geometry), fx, fy);
    moveMark(name, p.lat, p.lon);
}

void RaceTreeModel::fitMark(const QString &name) {
    QString reason;
    QJsonObject job = raceJob(&reason);
    if ( job.isEmpty() ) {
        emit markFitted(name, false, 0, 0, reason);
        return;
    }
    emit fitMarkSignal(job, name);
}

void RaceTreeModel::handleExportPremiereStarted() {
    emit exportPremiereStarted();
}

void RaceTreeModel::handleExportPremiereFinished(const QString &moviePathUrl, const QString &message,
                                                 const QString &manifestPath) {
    if ( !manifestPath.isEmpty() ){
        m_project.setPremiereManifest(manifestPath);
        m_project.setMadeFrom("export", Workflow::inputsOf("export", m_exportInputs));
        emit isDirtyChanged();
    }
    emit exportPremiereFinished(message, manifestPath);
}

QVariantMap RaceTreeModel::selectedNotes() const {
    if ( const Chapter *chapter = getSelectedChapter(); chapter != nullptr ){
        return {{"kind", "chapter"}, {"name", QString::fromStdString(chapter->getName())},
                {"uuid", chapter->getUuid()}, {"notes", QString::fromStdString(chapter->getNotes())}};
    }
    if ( isRaceSelected() ){
        const RaceData *race = getSelectedRace();
        return {{"kind", "race"}, {"name", QString::fromStdString(race->getName())},
                {"beforeStart", QString::fromStdString(race->getNotesBeforeStart())},
                {"afterFinish", QString::fromStdString(race->getNotesAfterFinish())}};
    }
    return {{"kind", ""}};
}

void RaceTreeModel::setChapterNotes(const QString &uuid, const QString &notes) {
    for ( RaceData *race : m_RaceDataList ){
        for ( Chapter *chapter : race->getChapters() ){
            if ( chapter->getUuid() != uuid ) continue;
            if ( chapter->getNotes() == notes.toStdString() ) return;
            chapter->setNotes(notes.toStdString());
            chapter->setAuto(false);
            m_project.raceDataChanged();
            emit notesChanged();
            emit isDirtyChanged();
            return;
        }
    }
}

QVariantMap RaceTreeModel::raceNotes() const {
    if ( m_pCurrentRace == nullptr ) return {{"beforeStart", ""}, {"afterFinish", ""}, {"chapterNotes", 0}};
    const auto &chapters = m_pCurrentRace->getChapters();
    return {{"beforeStart", QString::fromStdString(m_pCurrentRace->getNotesBeforeStart())},
            {"afterFinish", QString::fromStdString(m_pCurrentRace->getNotesAfterFinish())},
            {"chapterNotes", int(std::count_if(chapters.begin(), chapters.end(), [](const Chapter *c) {
                return !QString::fromStdString(c->getNotes()).trimmed().isEmpty(); }))}};
}

void RaceTreeModel::setRaceNotes(const QString &beforeStart, const QString &afterFinish) {
    if ( m_pCurrentRace == nullptr ) return;
    const std::string before = beforeStart.toStdString(), after = afterFinish.toStdString();
    if ( before == m_pCurrentRace->getNotesBeforeStart() && after == m_pCurrentRace->getNotesAfterFinish() ) return;
    m_pCurrentRace->setNotes(before, after);
    m_project.raceDataChanged();
    emit notesChanged();
    emit isDirtyChanged();
}

CourseEventsInput RaceTreeModel::courseEventsInput() const {
    CourseEventsInput in;
    in.instruments = &m_InstrDataVector;
    in.raceStartIdx = m_pCurrentRace->getStartIdx();
    in.raceEndIdx = m_pCurrentRace->getEndIdx();
    in.route = m_project.route();
    in.gunUtcMs = AutoChapters::userGunUtcMs(*m_pCurrentRace, m_InstrDataVector);
    in.startBeforeMin = m_project.raceTracks().startBeforeMin;
    in.startAfterMin = m_project.raceTracks().startAfterMin;
    if ( !m_project.raceInfoPath().isEmpty() ){
        auto utc = [this](uint64_t idx) {
            return int64_t(m_InstrDataVector[std::min<uint64_t>(idx, m_InstrDataVector.size() - 1)].utc.getUnixTimeMs());
        };
        auto rows = RaceResults::readFolder(QUrl(m_project.raceInfoPath()).toLocalFile().toStdString(),
                                            QTimeZone::systemTimeZone());
        in.official = RaceResults::find(rows, m_project.raceTracks().ownName, utc(m_pCurrentRace->getStartIdx()), utc(m_pCurrentRace->getEndIdx()));
    }
    return in;
}

qint64 RaceTreeModel::gunOrFoundUtcMs() const {
    if ( const qint64 gun = gunUtcMs(); gun >= 0 ) return gun;
    if ( m_pCurrentRace == nullptr || m_pCurrentRace->getEndIdx() >= m_InstrDataVector.size() ) return -1;
    // Finding it goes through the whole race
    const QString key = QString::fromUtf8(QJsonDocument(m_project.route().toJson()).toJson())
            + QString("|%1|%2|%3|%4|%5").arg(m_pCurrentRace->getStartIdx()).arg(m_pCurrentRace->getEndIdx())
                    .arg(m_InstrDataVector.front().utc.getUnixTimeMs())
                    .arg(m_project.raceInfoPath(), QString::fromStdString(m_project.raceTracks().ownName));
    if ( key != m_foundGunKey ){
        m_foundGunKey = key;
        m_foundGunUtcMs = CourseEventsFinder::find(courseEventsInput()).gunUtcMs;
    }
    return m_foundGunUtcMs;
}

QString RaceTreeModel::premiereManifest() const {
    return Workflow::findManifest(m_project.premiereManifest(), projectName());
}

QVariantMap RaceTreeModel::stepInputs() const {
    return inputsNow().toVariantMap();
}

QJsonObject RaceTreeModel::inputsNow() const {
    QJsonObject inputs = Workflow::inputs(m_project, m_pCurrentRace, m_InstrDataVector);
    inputs["voices"] = Workflow::fileStamp(Workflow::adjustedFile(Workflow::narrationFile(m_project, premiereManifest())));
    return inputs;
}

QVariantList RaceTreeModel::workflow() const {
    QVariantList list;
    for ( const auto &step : Workflow::steps(m_project, Workflow::inputs(m_project, m_pCurrentRace, m_InstrDataVector),
                                             premiereManifest()) )
        list.append(QVariantMap{{"key", step.key}, {"state", step.state}, {"reason", step.reason}});
    return list;
}

void RaceTreeModel::stepDone(const QString &step, const QVariantMap &inputs, const QString &srt, double introSec) {
    QJsonObject from = Workflow::inputsOf(step, QJsonObject::fromVariantMap(inputs));
    if ( !srt.isEmpty() ) from["srt"] = srt;
    if ( introSec >= 0 ) from["introSec"] = introSec;
    if ( step == "voices" ) from["stamp"] = Workflow::fileStamp(srt);
    // Through QML 15 may have become 15.0
    m_project.setMadeFrom(step, QJsonDocument::fromJson(QJsonDocument(from).toJson()).object());
    emit isDirtyChanged();
}

void RaceTreeModel::keepStep(const QString &step) {
    const QJsonObject inputs = QJsonObject::fromVariantMap(stepInputs());
    if ( step == "route" || step == "race" ){
        const std::filesystem::path folder = QUrl(produceFolder()).toLocalFile().toStdString();
        const auto clip = step == "route" ? RouteAnimationMaker::clipPath(folder) : RaceAnimationMaker::clipPath(folder);
        if ( std::filesystem::exists(clip) )
            Workflow::writeClipRecord(clip, Workflow::clipRecord(m_project, step, inputs));
        return;
    }
    const QString srt = step == "narration" || step == "voices"
            ? Workflow::narrationFile(m_project, premiereManifest()) : QString();
    // The narration kept was written with the intro it had
    stepDone(step, inputs.toVariantMap(), srt, step == "narration" ? Workflow::narrationIntroSec(m_project, srt) : -1);
}

QString RaceTreeModel::produceFolder() const {
    const QString folder = Workflow::produceFolder(m_project, premiereManifest());
    return folder.isEmpty() ? "" : QUrl::fromLocalFile(folder).toString();
}

void RaceTreeModel::setProduceFolder(const QString &url) {
    m_project.setProduceFolder(QUrl(url).toLocalFile());
    emit produceFolderChanged();
    emit isDirtyChanged();
}

QVariantList RaceTreeModel::beforeAutoChapters() const {
    QVariantList list;
    for ( const auto &step : Workflow::steps(m_project, {}, "") ){
        const bool nameMissing = step.key == "boats" && m_project.raceTracks().ownName.empty();
        if ( step.state == "todo" && (step.key == "marks" || nameMissing) )
            list.append(QVariantMap{{"step", step.key}, {"text", step.reason}});
    }
    return list;
}

QVariantList RaceTreeModel::chapterList() const {
    QVariantList list;
    if ( m_pCurrentRace == nullptr ) return list;
    for ( const Chapter *c : m_pCurrentRace->getChapters() ){
        list.append(QVariantMap{{"name", QString::fromStdString(c->getName())}, {"auto", c->isAuto()},
                                {"time", getTimeString(c->hasGunIdx() ? c->getGunIdx() : c->getStartIdx())}});
    }
    return list;
}

QString RaceTreeModel::autoChapters() {
    if ( m_pCurrentRace == nullptr || m_InstrDataVector.empty() )
        return "Read the data and select a race first";

    int raceRow = 0;
    while ( raceRow < rootItem->childCount() && rootItem->child(raceRow)->getRaceData() != m_pCurrentRace ) raceRow++;
    if ( raceRow == rootItem->childCount() )
        return "Select a race first";
    TreeItem *raceItem = rootItem->child(raceRow);
    RaceData &race = *m_pCurrentRace;

    const CourseEventsInput in = courseEventsInput();
    const QJsonObject inputs = Workflow::inputs(m_project, &race, m_InstrDataVector);

    Polars polars;
    const bool havePolars = !m_project.polarPath().isEmpty();
    if ( havePolars )
        polars.loadPolar(QUrl(m_project.polarPath()).toLocalFile().toStdString());

    // Select the race: the selected chapter may go
    QModelIndex raceIndex = index(raceRow, 0, QModelIndex());
    m_selectedTreeIdx = raceIndex;
    m_selectionModel->setCurrentIndex(raceIndex, QItemSelectionModel::SelectCurrent);

    // The chapters of the race out of the list and off the map, and the new ones in
    if ( int n = raceItem->childCount(); n > 0 ){
        beginRemoveRows(raceIndex, 0, n - 1);
        QList<TreeItem *> items;
        for ( int i = 0; i < n; i++ ) items.append(raceItem->child(i));
        raceItem->removeChildren(0, n);
        endRemoveRows();
        for ( TreeItem *item : items ) emit chapterDeleted(item->getChapter()->getUuid());
        qDeleteAll(items);
    }
    CourseEvents events = CourseEventsFinder::find(in);
    // The results and the timer are to the second at best; the signal in the video tells the rest
    const qint64 heardGun = events.gunIsSignal ? heardGunUtcMs(events.gunUtcMs) : -1;
    QString gunNote;
    if ( heardGun >= 0 && in.gunUtcMs < 0 ){
        events.gunUtcMs = heardGun;
        events.gunFrom += ", to the signal heard in the video";
    } else if ( heardGun >= 0 && std::abs(heardGun - in.gunUtcMs) > 150 ){
        gunNote = QString("The start signal is heard %1 s %2 your gun: Sync > Find the gun moves it there")
                .arg(double(std::abs(heardGun - in.gunUtcMs)) / 1000, 0, 'f', 1).arg(heardGun > in.gunUtcMs ? "after" : "before");
    }
    auto result = AutoChapters::update(race, m_InstrDataVector, events,
                                       havePolars ? &polars : nullptr, Project::surfParams());
    qDeleteAll(result.removed);
    if ( auto n = int(race.getChapters().size()); n > 0 ){
        beginInsertRows(raceIndex, 0, n - 1);
        for ( Chapter *chapter : race.getChapters() ) raceItem->appendChild(new TreeItem(&race, chapter, raceItem));
        endInsertRows();
        for ( const Chapter *chapter : race.getChapters() ){
            emit chapterAdded(chapter->getUuid(), QString::fromStdString(chapter->getName()), chapter->getChapterType(),
                              chapter->getStartIdx(), chapter->getEndIdx(), chapter->getGunIdx());
        }
    }

    m_project.raceDataChanged();
    emit isDirtyChanged();

    QStringList notes;
    for ( const auto &note : result.notes ) notes << QString::fromStdString(note);
    if ( !gunNote.isEmpty() ) notes << gunNote;
    // The user's own chapters stay where they are when their mark moves
    const QStringList moved = Workflow::movedMarks(m_project.madeFrom("chapters"), inputs);
    for ( const Chapter *chapter : race.getChapters() ){
        const QString name = QString::fromStdString(chapter->getName()).trimmed();
        if ( !chapter->isAuto() && moved.contains(name) )
            notes << name + " was moved, but you edited its chapter: check its times";
    }
    stepDone("chapters", inputs.toVariantMap());
    return notes.join("\n");
}

// Durations are in seconds on the QML side
static QVariantMap surfParamsToMap(const SurfParams &params) {
    QVariantMap map;
    map["minTwaDeg"] = params.minTwaDeg;
    map["enterRatio"] = params.enterRatio;
    map["exitRatio"] = params.exitRatio;
    map["minDurationSec"] = double(params.minDurationMs) / 1000.;
    map["mergeGapSec"] = double(params.mergeGapMs) / 1000.;
    map["maxPerRace"] = qulonglong(params.maxPerRace);
    map["minSpacingSec"] = double(params.minSpacingMs) / 1000.;
    map["preRollSec"] = double(params.preRollMs) / 1000.;
    map["postRollSec"] = double(params.postRollMs) / 1000.;
    return map;
}

static SurfParams surfParamsFromMap(const QVariantMap &map) {
    SurfParams params;
    params.minTwaDeg = map.value("minTwaDeg", params.minTwaDeg).toDouble();
    params.enterRatio = map.value("enterRatio", params.enterRatio).toDouble();
    params.exitRatio = map.value("exitRatio", params.exitRatio).toDouble();
    params.minDurationMs = uint64_t(map.value("minDurationSec", double(params.minDurationMs) / 1000.).toDouble() * 1000);
    params.mergeGapMs = uint64_t(map.value("mergeGapSec", double(params.mergeGapMs) / 1000.).toDouble() * 1000);
    params.maxPerRace = map.value("maxPerRace", qulonglong(params.maxPerRace)).toULongLong();
    params.minSpacingMs = uint64_t(map.value("minSpacingSec", double(params.minSpacingMs) / 1000.).toDouble() * 1000);
    params.preRollMs = uint64_t(map.value("preRollSec", double(params.preRollMs) / 1000.).toDouble() * 1000);
    params.postRollMs = uint64_t(map.value("postRollSec", double(params.postRollMs) / 1000.).toDouble() * 1000);
    return params;
}

QVariantMap RaceTreeModel::surfParams() const {
    return surfParamsToMap(Project::surfParams());
}

QVariantMap RaceTreeModel::defaultSurfParams() const {
    return surfParamsToMap(SurfParams());
}

void RaceTreeModel::setSurfParams(const QVariantMap &params) {
    Project::setSurfParams(surfParamsFromMap(params));
}

qint64 RaceTreeModel::getIdxOffsetByMs(qint64 ms) const {
    auto idx = qint64(m_ulCurrentInstrDataIdx);

    if ( m_pCurrentRace == nullptr){
        std::cerr << "No race is set " << std::endl;
        return idx;
    }

    auto currentUtc = m_InstrDataVector[m_ulCurrentInstrDataIdx].utc.getUnixTimeMs();
    uint64_t  targetUtc = currentUtc + ms;

    if ( ms > 0 ){
        for( ; idx < m_pCurrentRace->getEndIdx(); idx++){
            if( m_InstrDataVector[idx].utc.getUnixTimeMs() >= targetUtc)
                return idx;
        }
    }else if (ms < 0 ) {
        for( ; idx >= m_pCurrentRace->getStartIdx(); idx--){
            if( m_InstrDataVector[idx].utc.getUnixTimeMs() <= targetUtc)
                return idx;
        }
    }
    
    return idx;
}

qint64 RaceTreeModel::moveIdxByMs(qint64 idx, qint64 ms) const {

    if ( m_pCurrentRace == nullptr){
        std::cerr << "No race is set " << std::endl;
        return idx;
    }


    auto currentUtc = m_InstrDataVector[idx].utc.getUnixTimeMs();
    uint64_t  targetUtc = currentUtc + ms;

    if ( ms > 0 ){
        for( ; idx < m_pCurrentRace->getEndIdx(); idx++){
            if( m_InstrDataVector[idx].utc.getUnixTimeMs() >= targetUtc)
                return idx;
        }
    }else if (ms < 0 ) {
        for( ; idx >= m_pCurrentRace->getStartIdx(); idx--){
            if( m_InstrDataVector[idx].utc.getUnixTimeMs() <= targetUtc)
                return idx;
        }
    }

    return idx;
}

