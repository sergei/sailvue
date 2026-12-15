#ifndef SAILVUE_CLIPMEDIAPLAYER_H
#define SAILVUE_CLIPMEDIAPLAYER_H

#include <QMediaPlayer>
#include <QtQmlIntegration>

#include "RaceTreeModel.h"

// Plays the camera clips in sync with the race path.
// For each clip it plays the clip's preview file (for Insta360 the LRV proxy).
class ClipMediaPlayer : public QMediaPlayer {
Q_OBJECT
    QML_ELEMENT
    QML_ADDED_IN_MINOR_VERSION(1)
    Q_PROPERTY(RaceTreeModel *model READ model WRITE setModel NOTIFY modelChanged)

public:
    explicit ClipMediaPlayer(QObject *parent = nullptr);

    Q_INVOKABLE void seekTo(qint64 idx);
    Q_INVOKABLE void moveByMs(qint64 ms);
    [[nodiscard]] RaceTreeModel *model() const { return m_pRaceTreeModel; }
    void setModel(RaceTreeModel *model);
    // Camera time of the current frame, -1 if no clip is loaded
    Q_INVOKABLE [[nodiscard]] qint64 currentCameraUtcMs() const;

public Q_SLOTS:
    void playClip();
    void pauseClip();

private:
    RaceTreeModel *m_pRaceTreeModel= nullptr;
    enum ClipState
    {
        ClipStoppedState,
        ClipPlayingState,
        ClipPausedState
    };

    static std::string ToString(ClipState state);
    static std::string ToString(QMediaPlayer::PlaybackState state);
    static std::string ToString(QMediaPlayer::MediaStatus state);

    ClipState m_clipState = ClipStoppedState;
    QUrl m_newClip = QUrl();
    qint64 m_NewPosition = -1;
    const CameraClipInfo *m_pCurrentClipInfo = nullptr;

    void setClip(const CameraClipInfo *clip, qint64 position);
    void playNextClip();
    void updateRaceIdx(qint64 position);

signals:
#pragma clang diagnostic push
#pragma ide diagnostic ignored "NotImplementedFunctions"
    void clipNameChanged(const QString &clipBaseName);
    void racePathIdxChanged(uint64_t racePathIdx);
    void modelChanged();
#pragma clang diagnostic pop

private slots:
    void processStateChanged(QMediaPlayer::PlaybackState playBackState);
    void processMediaStatusChanged(QMediaPlayer::MediaStatus status);
    void processPositionChanged(qint64 position);

    static void processSourceChanged(const QUrl &media);
    static void processErrorOccurred(QMediaPlayer::Error error, const QString &errorString);
};


#endif //SAILVUE_CLIPMEDIAPLAYER_H
