#pragma once
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include "Oran7RoamFilterStrategy.h"
#include "Oran7TrackListModel.h"
class Oran7TrackLibrary;
class Oran7TrackListModel;
class Oran7PlaybackState;
class Oran7CloudMusicService;

// 音乐播放意图、归属与队列策略；播放事实仍只存于 Oran7PlaybackState。
class Oran7PlaybackViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString owner READ owner NOTIFY ownerChanged)
    Q_PROPERTY(Oran7TrackListModel* model READ model NOTIFY modelChanged)
    Q_PROPERTY(bool roamFilterLiked READ roamFilterLiked WRITE setRoamFilterLiked NOTIFY roamFilterLikedChanged)
    Q_PROPERTY(int orderMode READ orderMode NOTIFY orderModeChanged)
    Q_PROPERTY(bool recommendationBusy READ recommendationBusy NOTIFY recommendationStatusChanged)
    Q_PROPERTY(QString recommendationError READ recommendationError NOTIFY recommendationStatusChanged)
public:
    Oran7PlaybackViewModel(Oran7TrackLibrary& tracks, Oran7PlaybackState& playback,
                          Oran7CloudMusicService& cloud);
    QString owner() const { return m_owner; }
    Oran7TrackListModel* model() const { return m_model; }
    bool roamFilterLiked() const { return m_roamFilterLiked; }
    void setRoamFilterLiked(bool enabled);
    int orderMode() const { return m_orderMode; }
    bool recommendationBusy() const { return m_roamRequest || m_waitingForLikes; }
    QString recommendationError() const { return m_recommendationError; }
    Q_INVOKABLE bool selectRecommendation(int mode);
    quint64 commandRevision() const { return m_commandRevision; }
    Q_INVOKABLE bool activate(Oran7TrackListModel* model, int index);
    Q_INVOKABLE void toggleCurrent();
    void advance(int direction);
    void resolveFailed(qint64 songId);
    void cancel(bool leaveMusic = false);
    void shutdown() { m_closed = true; cancel(true); }
signals:
    void ownerChanged();
    void modelChanged();
    void roamFilterLikedChanged();
    void orderModeChanged();
    void recommendationStatusChanged();
    void recommendationActivated();
    void musicActivated();
    void trackRequested(const QVariantMap& track, bool restart);
    void stopRequested();
private:
    void playRow(Oran7TrackListModel* model, int row, bool restart);
    void playTrack(QVariantMap fields, bool restart);
    void setModel(Oran7TrackListModel* model);
    void clearRoam();
    void nextRoam();
    void requestRoam(bool waiting);
    void prunePendingRoam();
    void publishRoamWindow();
    bool acceptsRoam(const QVariant& song) const;
    bool owns(Oran7TrackListModel* model) const;
    void adoptCurrent();
    bool recommendationActive() const;
    Oran7TrackLibrary& m_tracks;
    Oran7PlaybackState& m_playback;
    Oran7CloudMusicService& m_cloud;
    QPointer<Oran7TrackListModel> m_model;
    QString m_trackId, m_owner;
    int m_anchor = -1, m_failures = 0;
    bool m_enabled = false, m_waiting = false;
    bool m_skipOnResolveFailure = false;
    bool m_musicSuppressed = false;
    bool m_closed = false;
    QVariantList m_roam;
    int m_roamIndex = 0;
    // 当前游标可回看历史；此边界记录已消费区间，包含正在播放的歌曲。
    int m_roamHistoryEnd = 0;
    static constexpr int kRoamTotalLimit = 100;
    static constexpr int kRoamHistoryLimit = 75;
    static constexpr int kRoamPendingLimit = kRoamTotalLimit - kRoamHistoryLimit;
    // 上游每次只拉 20 首；待播低于“待播上限 - 一批”时再取，整批放得下，避免只截 1 首。
    static constexpr int kRoamRequestLimit = 20;
    static constexpr int kRoamRefillThreshold = kRoamPendingLimit - kRoamRequestLimit;
    std::unique_ptr<Oran7RoamFilterStrategy> m_roamFilter;
    bool m_roamFilterLiked = false, m_waitingForLikes = false;
    int m_filteredBatches = 0;
    quint64 m_roamRequest = 0;
    quint64 m_commandRevision = 0;
    int m_orderMode = 0;
    QString m_recommendationError;
};
