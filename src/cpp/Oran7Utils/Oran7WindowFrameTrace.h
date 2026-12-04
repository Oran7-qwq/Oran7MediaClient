#pragma once

#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QTimer>
#include <QVector>
#include <array>

// 只在显式启用时跟踪真实窗口，交互结束后输出汇总和逐帧数据。
class Oran7WindowFrameTrace final : public QObject
{
    Q_OBJECT

  public:
    enum class Mode { CoverWall, Playlist };
    explicit Oran7WindowFrameTrace(QString framePath, Mode mode);
    ~Oran7WindowFrameTrace() override;
    Q_INVOKABLE bool begin(QQuickWindow* window);
    Q_INVOKABLE void end();
    Q_INVOKABLE double now() const;
    Q_INVOKABLE void record(const QString& phase, double started);
    Q_INVOKABLE void animationBoundary();
    Q_INVOKABLE void coverCounts(int visibleSlots, int assignedSlots, int candidates);
    Q_INVOKABLE void pointerMove();

  private:
    static constexpr std::array phases{
        "arrival_plan", "clip_publish", "pool", "playback_block", "region_solver_gui", "reflow_commit",
        "catalog_refresh", "visible_covers", "cover_prepare", "cover_scan", "cover_sort", "cover_lookup",
        "cover_bind", "artwork_requests", "artwork_admit", "wall_frame_work",
        "playlist_hover", "playlist_viewport_refresh", "playlist_frame_work"
    };
    static constexpr size_t coverWallPhaseCount = phases.size() - 3;
    struct Timing
    {
        int count = 0;
        double sum = 0;
        double maximum = 0;
    };

    struct Frame
    {
        quintptr window = 0;
        int gesture = 0;
        int frame = 0;
        qint64 sync = 0;
        qint64 render = 0;
        qint64 renderEnd = 0;
        qint64 swap = 0;
        int visibleSlots = 0;
        int assignedSlots = 0;
        int refillCandidates = 0;
        qint64 updateRequest = 0;
        qint64 afterAnimating = 0;
        qint64 frameBegin = 0;
        qint64 renderPass = 0;
        qint64 renderPassEnd = 0;
        qint64 dispatcherWait = 0;
        int pointerMoves = 0;
        std::array<double, phases.size()> milliseconds{};
    };
    bool eventFilter(QObject* watched, QEvent* event) override;
    void flushFrames();

    QElapsedTimer m_clock;
    QVector<QMetaObject::Connection> m_traceConnections;
    QPointer<QQuickWindow> m_window;
    qint64 m_idleStarted = 0;
    QMap<QString, size_t> m_phaseIndices;
    std::array<Timing, phases.size()> m_timings;
    QVector<double> m_frameIntervals;
    QString m_framePath;
    QString m_logTag;
    size_t m_csvPhaseCount;
    QTimer m_flushTimer;
    QVector<Frame> m_pendingFrames;
    Frame m_frame;
    int m_gesture = 0;
    double m_lastSwap = -1;
    double m_refreshRate = 0;
    int m_pointerMoves = 0;
};
