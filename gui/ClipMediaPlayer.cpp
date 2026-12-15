#include <iostream>
#include <filesystem>
#include <QtCore>
#include  <QtDebug>
#include "ClipMediaPlayer.h"
#include "Project.h"

ClipMediaPlayer::ClipMediaPlayer(QObject *parent)
:QMediaPlayer(parent) {
    connect(this, &QMediaPlayer::playbackStateChanged, this, &ClipMediaPlayer::processStateChanged);
    connect(this, &QMediaPlayer::mediaStatusChanged, this, &ClipMediaPlayer::processMediaStatusChanged);
    connect(this, &QMediaPlayer::positionChanged, this, &ClipMediaPlayer::processPositionChanged);
    connect(this, &QMediaPlayer::sourceChanged, this, &ClipMediaPlayer::processSourceChanged);
    connect(this, &QMediaPlayer::errorOccurred, this, &ClipMediaPlayer::processErrorOccurred);
}

void ClipMediaPlayer::setModel(RaceTreeModel *model) {
    if ( m_pRaceTreeModel != nullptr )
        disconnect(m_pRaceTreeModel, nullptr, this, nullptr);
    m_pRaceTreeModel = model;
    if ( m_pRaceTreeModel != nullptr ){
        // Keep the frame where it is and move the instruments to the new time
        connect(m_pRaceTreeModel, &RaceTreeModel::cameraUtcOffsetMsChanged, this, [this]() {
            updateRaceIdx(position());
        });
    }
    emit modelChanged();
}

qint64 ClipMediaPlayer::currentCameraUtcMs() const {
    if ( m_pCurrentClipInfo == nullptr || m_newClip.isEmpty() )
        return -1;
    return qint64(m_pCurrentClipInfo->getClipStartUtcMs()) + position();
}

// Instrument UTC = camera UTC + offset
void ClipMediaPlayer::updateRaceIdx(qint64 clipPositionMs) {
    if( m_pCurrentClipInfo == nullptr || m_pRaceTreeModel == nullptr )
        return;
    uint64_t ulUtcMs = m_pCurrentClipInfo->getClipStartUtcMs() + clipPositionMs + Project::cameraUtcOffset();
    qint64 idx = m_pRaceTreeModel->getIdxForUtc(ulUtcMs);
    if ( idx >= 0 )
        emit racePathIdxChanged(idx);
}

void ClipMediaPlayer::moveByMs(qint64 ms) {
    qDebug() << "ClipMediaPlayer::moveByMs: " << ms << " " << ToString(m_clipState) ;
    if(m_pRaceTreeModel == nullptr )
        return;

    qint64 idx = m_pRaceTreeModel->getIdxOffsetByMs(ms);
    seekTo(idx);
}

void ClipMediaPlayer::seekTo(qint64 idx) {
    qDebug() << "ClipMediaPlayer::seekTo: " << idx << " " << ToString(m_clipState) ;

    if(m_pRaceTreeModel == nullptr || idx < 0 )
        return;

    // Camera UTC = instrument UTC - offset
    uint64_t currentUtcMs = m_pRaceTreeModel->getUtcForIdx(idx) - Project::cameraUtcOffset();

    // Find clip corresponding to idx
    for( const auto clip : *m_pRaceTreeModel->getCameraClipList()) {
        if (clip->getClipStartUtcMs() <= currentUtcMs && currentUtcMs <= clip->getClipEndUtcMs() ){
            auto position = qint64(currentUtcMs - clip->getClipStartUtcMs());
            setClip(clip, position);
            return;
        }
    }

    std::cerr << "Clip not found for utc ms " << currentUtcMs << std::endl;
}

void ClipMediaPlayer::playNextClip() {
    assert(m_pRaceTreeModel);

    std::list<CameraClipInfo *> *clips = m_pRaceTreeModel->getCameraClipList();
    // Find the first clip with a preview after the current one and play it
    bool currentFound = false;
    for( auto clip : *clips ){
        if ( currentFound && !clip->getPreviewFileName().empty() ){
            setClip(clip, 0);
            play();
            return;
        }
        if( clip == m_pCurrentClipInfo ){
            currentFound = true;
        }
    }
}


void ClipMediaPlayer::setClip(const CameraClipInfo *clip, qint64 position) {
    m_pCurrentClipInfo = clip;
    QString clipBaseName = QString::fromStdString(std::filesystem::path(clip->getFileName()).filename().string());

    if( clip->getPreviewFileName().empty() ){
        qDebug() << "ClipMediaPlayer::setClip no preview for" << clipBaseName;
        emit clipNameChanged(clipBaseName + " (no preview)");
        m_newClip = QUrl();
        setSource(m_newClip);
        return;
    }

    QUrl clipUrl = QUrl::fromLocalFile(QString::fromStdString(clip->getPreviewFileName()));
    qDebug() << "ClipMediaPlayer::setClip" << position << " " << ToString(m_clipState) << "clip" << clipUrl;
    bool newClipNeeded = m_newClip != clipUrl;
    m_newClip = clipUrl;
    m_NewPosition = position;

    if( newClipNeeded ){
        emit clipNameChanged(clipBaseName);
        setSource(m_newClip);
    }

    setPosition(m_NewPosition);
}

void ClipMediaPlayer::processStateChanged(QMediaPlayer::PlaybackState playBackState){
    qDebug() << "ClipMediaPlayer::processStateChanged: " << ToString(playBackState) << " " << ToString(m_clipState) ;
}

void ClipMediaPlayer::processMediaStatusChanged(QMediaPlayer::MediaStatus status) {
    qDebug() << "ClipMediaPlayer::processMediaStatusChanged: " << ToString(status) << " " << ToString(m_clipState) ;

    switch (status) {
        case LoadedMedia:
            if ( m_clipState == ClipPausedState || m_clipState == ClipStoppedState){
                // Start playing clip so it will appear on a screen
                play();
            }
            break;
        case EndOfMedia:
            if ( m_clipState == ClipPlayingState){
                // Load the next clip
                playNextClip();
            }
            break;
        case NoMedia:
        case LoadingMedia:
        case StalledMedia:
        case BufferingMedia:
        case BufferedMedia:
        case InvalidMedia:
            break;
    }

}

void ClipMediaPlayer::processPositionChanged(qint64 position) {
    if ( m_clipState == ClipPausedState || m_clipState == ClipStoppedState){
        // Stop playing clip, since we are paused. The frame stays on the screen
        pause();
    }
    updateRaceIdx(position);
}

void ClipMediaPlayer::playClip() {
    m_clipState = ClipPlayingState;
    qDebug() << "ClipMediaPlayer::play()" ;
    play();
}

void ClipMediaPlayer::pauseClip() {
    m_clipState = ClipPausedState;
    qDebug() << "ClipMediaPlayer::pause()" ;
    pause();
}


std::string ClipMediaPlayer::ToString(ClipMediaPlayer::ClipState state) {
    switch (state) {
        case ClipStoppedState: return "ClipStoppedState";
        case ClipPlayingState: return "ClipPlayingState";
        case ClipPausedState: return "ClipPausedState";
        default: return "ClipUnknownState";
    }
}

std::string ClipMediaPlayer::ToString(QMediaPlayer::MediaStatus state) {
    switch(state){
        case QMediaPlayer::NoMedia: return "NoMedia";
        case QMediaPlayer::LoadingMedia: return "LoadingMedia";
        case QMediaPlayer::LoadedMedia: return "LoadedMedia";
        case QMediaPlayer::StalledMedia: return "StalledMedia";
        case QMediaPlayer::BufferingMedia: return "BufferingMedia";
        case QMediaPlayer::BufferedMedia: return "BufferedMedia";
        case QMediaPlayer::EndOfMedia: return "EndOfMedia";
        case QMediaPlayer::InvalidMedia: return "InvalidMedia";
        default: return "UnknownMediaStatus";
    }
}

std::string ClipMediaPlayer::ToString(QMediaPlayer::PlaybackState state){
    switch(state){
        case QMediaPlayer::StoppedState: return "StoppedState";
        case QMediaPlayer::PlayingState: return "PlayingState";
        case QMediaPlayer::PausedState: return "PausedState";
        default: return "UnknownState";
    }
}

void ClipMediaPlayer::processSourceChanged(const QUrl &media) {
    qDebug() << "ClipMediaPlayer::processSourceChanged()" << media;
}

void ClipMediaPlayer::processErrorOccurred(QMediaPlayer::Error error, const QString &errorString){
    qDebug() << "ClipMediaPlayer::processErrorOccurred()" << errorString << "(" << error << ")";
}
