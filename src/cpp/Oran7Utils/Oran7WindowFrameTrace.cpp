#include "Oran7WindowFrameTrace.h"

#include <QAbstractEventDispatcher>
#include <QCoreApplication>
#include <QDebug>
#include <QEvent>
#include <QFile>
#include <QQuickWindow>
#include <QScreen>
#include <QTextStream>
#include <QThread>
#include <qt_windows.h>
#include <algorithm>
#include <utility>

namespace
{
qint64 performanceCounter()
{
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}
}

Oran7WindowFrameTrace::Oran7WindowFrameTrace(QString framePath, Mode mode)
    : m_framePath(std::move(framePath)),
      m_logTag(mode == Mode::Playlist ? QStringLiteral("[PlaylistFrame]") : QStringLiteral("[CoverWallLayout]")),
      m_csvPhaseCount(mode == Mode::Playlist ? phases.size() : coverWallPhaseCount)
{
    for (size_t i = 0; i < phases.size(); ++i)
        m_phaseIndices.insert(QString::fromLatin1(phases[i]), i);
    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(1200);
    connect(&m_flushTimer, &QTimer::timeout, this, &Oran7WindowFrameTrace::flushFrames);
}

Oran7WindowFrameTrace::~Oran7WindowFrameTrace()
{
    flushFrames();
}

bool Oran7WindowFrameTrace::begin(QQuickWindow* window)
{
    if (!window || m_clock.isValid()) return false;
    m_flushTimer.stop();
    m_timings = {};
    m_frameIntervals.clear();
    m_frameIntervals.reserve(4096);
    m_frame = {};
    m_frame.window = m_framePath.isEmpty() ? 0 : window->winId();
    m_frame.gesture = ++m_gesture;
    m_frame.frame = 1;
    m_idleStarted = 0;
    m_lastSwap = -1;
    m_refreshRate = window->screen() ? window->screen()->refreshRate() : 0;
    m_pointerMoves = 0;
    m_clock.start();
    // 当前播放器固定 basic 渲染循环，阶段时间和布局都从同一 GUI 线程采样。
    if (!m_framePath.isEmpty()) {
        m_window = window;
        window->installEventFilter(this);
        const auto mark = [this, window](auto signal, qint64 Frame::*field) {
            m_traceConnections.append(connect(window, signal, this, [this, field] {
                if (QThread::currentThread() == thread()) m_frame.*field = performanceCounter();
            }, Qt::DirectConnection));
        };
        m_traceConnections.append(connect(window, &QQuickWindow::afterAnimating, this,
                                         &Oran7WindowFrameTrace::animationBoundary, Qt::DirectConnection));
        mark(&QQuickWindow::beforeFrameBegin, &Frame::frameBegin);
        mark(&QQuickWindow::beforeSynchronizing, &Frame::sync);
        mark(&QQuickWindow::beforeRendering, &Frame::render);
        mark(&QQuickWindow::beforeRenderPassRecording, &Frame::renderPass);
        mark(&QQuickWindow::afterRenderPassRecording, &Frame::renderPassEnd);
        mark(&QQuickWindow::afterRendering, &Frame::renderEnd);
        if (auto* dispatcher = QAbstractEventDispatcher::instance()) {
            m_traceConnections.append(connect(dispatcher, &QAbstractEventDispatcher::aboutToBlock, this, [this] {
                m_idleStarted = performanceCounter();
            }));
            m_traceConnections.append(connect(dispatcher, &QAbstractEventDispatcher::awake, this, [this] {
                if (!m_idleStarted) return;
                m_frame.dispatcherWait += performanceCounter() - m_idleStarted;
                m_idleStarted = 0;
            }));
        }
    }
    m_traceConnections.append(connect(window, &QQuickWindow::frameSwapped, this, [this] {
        if (QThread::currentThread() != thread()) return;
        const double current = now();
        if (m_lastSwap >= 0 && m_frameIntervals.size() < 4096)
            m_frameIntervals.append(current - m_lastSwap);
        m_lastSwap = current;
        if (m_framePath.isEmpty()) return;
        m_frame.swap = performanceCounter();
        if (m_pendingFrames.size() < 32768) m_pendingFrames.append(m_frame);
        m_frame = Frame{m_frame.window, m_frame.gesture, m_frame.frame + 1};
    }, Qt::DirectConnection));
    return true;
}

bool Oran7WindowFrameTrace::eventFilter(QObject* watched, QEvent* event)
{
    // basic 循环从窗口 UpdateRequest 进入同步输入交付和 polish。
    if (watched == m_window && event->type() == QEvent::UpdateRequest)
        m_frame.updateRequest = performanceCounter();
    return false;
}

void Oran7WindowFrameTrace::animationBoundary()
{
    // 组件处理器和窗口信号都可记录边界，以先执行的那个为准。
    if (QThread::currentThread() == thread() && m_clock.isValid() && !m_framePath.isEmpty() && !m_frame.afterAnimating)
        m_frame.afterAnimating = performanceCounter();
}

double Oran7WindowFrameTrace::now() const
{
    return m_clock.isValid() ? m_clock.nsecsElapsed() / 1e6 : -1;
}

void Oran7WindowFrameTrace::record(const QString& phase, double started)
{
    if (!m_clock.isValid() || started < 0) return;
    const auto index = m_phaseIndices.constFind(phase);
    if (index == m_phaseIndices.cend()) return;
    const double elapsed = now() - started;
    auto& timing = m_timings[*index];
    ++timing.count;
    timing.sum += elapsed;
    timing.maximum = std::max(timing.maximum, elapsed);
    m_frame.milliseconds[*index] += elapsed;
}

void Oran7WindowFrameTrace::coverCounts(int visibleSlots, int assignedSlots, int candidates)
{
    m_frame.visibleSlots = visibleSlots;
    m_frame.assignedSlots = assignedSlots;
    m_frame.refillCandidates += candidates;
}

void Oran7WindowFrameTrace::pointerMove()
{
    if (m_clock.isValid()) {
        ++m_pointerMoves;
        ++m_frame.pointerMoves;
    }
}

void Oran7WindowFrameTrace::end()
{
    if (!m_clock.isValid()) return;
    if (m_window) m_window->removeEventFilter(this);
    m_window.clear();
    for (const auto& connection : m_traceConnections) disconnect(connection);
    m_traceConnections.clear();
    const double duration = now();
    m_clock.invalidate();
    if (!m_pendingFrames.isEmpty()) m_flushTimer.start();
    if (m_frameIntervals.isEmpty()) return;

    std::sort(m_frameIntervals.begin(), m_frameIntervals.end());
    const auto count = m_frameIntervals.size();
    const double p95 = m_frameIntervals[count * 95 / 100];
    const double max = m_frameIntervals.back();
    const auto longFrames = m_refreshRate > 0
        ? std::count_if(m_frameIntervals.cbegin(), m_frameIntervals.cend(), [this](double interval) {
            return interval > 2000.0 / m_refreshRate;
        }) : 0;
    qInfo().noquote() << m_logTag << "duration_ms" << duration
                      << "mouse_moves" << m_pointerMoves << "refresh_hz" << m_refreshRate
                      << "swap_intervals" << count << "swap_p95_ms" << p95 << "swap_max_ms" << max
                      << "over_two_refreshes" << longFrames;
    for (size_t i = 0; i < phases.size(); ++i) {
        const auto& timing = m_timings[i];
        if (!timing.count) continue;
        qInfo().noquote() << m_logTag << phases[i] << "count" << timing.count
                          << "total_ms" << timing.sum << "max_ms" << timing.maximum;
    }
}

void Oran7WindowFrameTrace::flushFrames()
{
    if (m_pendingFrames.isEmpty()) return;
    QFile file(m_framePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        qWarning().noquote() << m_logTag << "无法写入逐帧记录" << file.errorString();
        m_pendingFrames.clear();
        return;
    }
    QTextStream output(&file);
    output.setRealNumberNotation(QTextStream::FixedNotation);
    output.setRealNumberPrecision(3);
    if (!file.size()) {
        output << "pid,window,gesture,frame,qpc_hz,sync_qpc,render_qpc,render_end_qpc,swap_qpc,"
                  "visible_slots,assigned_slots,refill_candidates,update_request_qpc,after_animating_qpc,"
                  "frame_begin_qpc,pass_begin_qpc,pass_end_qpc,dispatcher_wait_ticks,pointer_moves";
        for (size_t i = 0; i < m_csvPhaseCount; ++i) output << ',' << phases[i];
        output << '\n';
    }
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    const auto pid = QCoreApplication::applicationPid();
    for (const auto& frame : m_pendingFrames) {
        output << pid << ',' << frame.window << ',' << frame.gesture << ',' << frame.frame << ','
               << frequency.QuadPart << ',' << frame.sync << ',' << frame.render << ',' << frame.renderEnd
               << ',' << frame.swap << ',' << frame.visibleSlots << ',' << frame.assignedSlots << ','
               << frame.refillCandidates << ',' << frame.updateRequest << ',' << frame.afterAnimating
               << ',' << frame.frameBegin << ',' << frame.renderPass << ',' << frame.renderPassEnd
               << ',' << frame.dispatcherWait << ',' << frame.pointerMoves;
        for (size_t i = 0; i < m_csvPhaseCount; ++i) output << ',' << frame.milliseconds[i];
        output << '\n';
    }
    m_pendingFrames.clear();
}
