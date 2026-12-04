#include "Oran7PointerParallax.h"

#include <QCursor>
#include <QQuickWindow>
#include <QtMath>
#include <algorithm>

Oran7PointerParallax::Oran7PointerParallax(QQuickItem *parent) : QQuickItem(parent)
{
    setAcceptedMouseButtons(Qt::NoButton);
    m_timer.setInterval(32);
    connect(&m_timer, &QTimer::timeout, this, &Oran7PointerParallax::sample);
    connect(this, &QQuickItem::visibleChanged, this, &Oran7PointerParallax::updateTracking);
    connect(this, &QQuickItem::widthChanged, this, &Oran7PointerParallax::updateTracking);
    connect(this, &QQuickItem::heightChanged, this, &Oran7PointerParallax::updateTracking);
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *host) {
        QObject::disconnect(m_windowVisibility);
        if (host)
            m_windowVisibility = connect(host, &QWindow::visibilityChanged, this,
                                         &Oran7PointerParallax::updateTracking);
        updateTracking();
    });
}

void Oran7PointerParallax::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    emit activeChanged();
    updateTracking();
}

void Oran7PointerParallax::setMaximumOffset(qreal value)
{
    if (!qIsFinite(value))
        return;
    value = std::max(qreal(0), value);
    if (m_maximumOffset == value)
        return;
    m_maximumOffset = value;
    m_waitForPointerMove = false;
    emit maximumOffsetChanged();
    updateTracking();
}

void Oran7PointerParallax::setSuspended(bool suspended)
{
    if (m_suspended == suspended)
        return;
    m_suspended = suspended;
    emit suspendedChanged();
    updateTracking();
}

QPointF Oran7PointerParallax::offsetForPosition(QPointF position, QSizeF bounds, qreal maximum)
{
    if (bounds.width() <= 0 || bounds.height() <= 0 || !qIsFinite(maximum) || maximum <= 0
        || !qIsFinite(position.x()) || !qIsFinite(position.y()))
        return {};
    // 工作台中心为原点；鼠标移出窗口后也限制在每轴的最大行程内。
    return {-std::clamp(position.x() * 2 / bounds.width() - 1, qreal(-1), qreal(1)) * maximum,
            -std::clamp(position.y() * 2 / bounds.height() - 1, qreal(-1), qreal(1)) * maximum};
}

void Oran7PointerParallax::setOffset(QPointF offset)
{
    if (m_offset == offset)
        return;
    m_offset = offset;
    emit offsetChanged();
}

void Oran7PointerParallax::updateTracking()
{
    const auto *host = window();
    const bool shouldTrack = m_active && !m_suspended && isVisible() && width() > 0 && height() > 0
        && m_maximumOffset > 0 && host && host->isVisible()
        && host->visibility() != QWindow::Minimized;
    const bool wasTracking = tracking();
    if (shouldTrack) {
        if (!wasTracking) {
            if (m_resumePending) {
                // 点任务栏恢复时鼠标位置通常已改变，先保留最后画面，等真实移动再接续。
                m_resumePointerPosition = QCursor::pos();
                m_waitForPointerMove = true;
                m_resumePending = false;
            }
            m_timer.start();
        }
        sample();
    } else {
        m_timer.stop();
        // 后台挂起只停采样，保留最后位置；恢复时不再先回中心再追鼠标。
        // 用户关闭视差或移除有效范围时仍明确归零。
        if (!m_active || m_maximumOffset <= 0 || width() <= 0 || height() <= 0) {
            m_resumePending = false;
            m_waitForPointerMove = false;
            setOffset({});
        } else if (wasTracking && (m_suspended || (host && (!host->isVisible() || host->visibility() == QWindow::Minimized)))) {
            m_resumePending = true;
        }
    }
    if (wasTracking != tracking())
        emit trackingChanged();
}

void Oran7PointerParallax::sample()
{
    const auto position = QCursor::pos();
    if (m_waitForPointerMove && position == m_resumePointerPosition)
        return;
    m_waitForPointerMove = false;
    setOffset(offsetForPosition(mapFromGlobal(position), QSizeF(width(), height()), m_maximumOffset));
}
