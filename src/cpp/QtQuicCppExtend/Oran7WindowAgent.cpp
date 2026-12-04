#include "Oran7WindowAgent.h"
#include <QCoreApplication>

#ifdef WIN32
#include <windows.h>
#endif

Oran7WindowAgent::Oran7WindowAgent(QObject *parent)
    : QWK::QuickWindowAgent{parent}
{

}

Oran7WindowAgent::~Oran7WindowAgent()
{
    if (m_trackingResize && QCoreApplication::instance())
        QCoreApplication::instance()->removeNativeEventFilter(this);
}

void Oran7WindowAgent::classBegin()
{
    auto p = parent();
    Q_ASSERT_X(p, "Oran7WindowAgent", "parent() return nullptr!");
    if (p) {
        if (p->objectName() == QLatin1StringView("__Oran7Window__")) {
            m_window = qobject_cast<QQuickWindow *>(p);
            setup(m_window);
        }
        if (p->objectName() == QLatin1StringView("__BORDER__")) {
            m_window = qobject_cast<QQuickWindow *>(p);
            setup(m_window);
        }
        // if (p->objectName() == QLatin1StringView("__Oran7SettingsContainerWindow__")) {
        //     m_window = qobject_cast<QQuickWindow *>(p);
        //     setup(m_window);
        // }
    }
}

void Oran7WindowAgent::componentComplete()
{
    m_trackingResize = m_window && m_window->objectName() == QLatin1StringView("__Oran7Window__");
    if (!m_trackingResize)
        return;
    QCoreApplication::instance()->installNativeEventFilter(this);
    connect(m_window, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) {
            m_inMoveResizeLoop = false;
            setInteractiveResizing(false);
        }
    });
}

void Oran7WindowAgent::setInteractiveResizing(bool resizing)
{
    if (m_interactiveResizing == resizing)
        return;
    m_interactiveResizing = resizing;
    emit interactiveResizingChanged();
}

bool Oran7WindowAgent::nativeEventFilter(const QByteArray& eventType, void* message, qintptr*)
{
    if (eventType != QByteArrayLiteral("windows_generic_MSG") || !message)
        return false;
    const auto* msg = static_cast<const MSG*>(message);
    switch (msg->message) {
    case WM_ENTERSIZEMOVE:
    case WM_EXITSIZEMOVE:
    case WM_SIZING:
    case WM_SIZE:
    case WM_WINDOWPOSCHANGING:
        break;
    default:
        return false;
    }
    if (!m_window || !m_window->handle() || msg->hwnd != reinterpret_cast<HWND>(m_window->winId()))
        return false;

    if (msg->message == WM_ENTERSIZEMOVE) {
        m_inMoveResizeLoop = true;
    } else if (msg->message == WM_EXITSIZEMOVE) {
        m_inMoveResizeLoop = false;
        setInteractiveResizing(false);
    } else if (msg->message == WM_SIZING
               || (m_inMoveResizeLoop && msg->message == WM_SIZE && msg->wParam == SIZE_RESTORED)) {
        // QWindow 处理尺寸前标记拉伸；只移动窗口不会触发绘制降载。
        setInteractiveResizing(true);
    } else if (m_inMoveResizeLoop && !m_interactiveResizing && msg->message == WM_WINDOWPOSCHANGING) {
        // 无边框窗口可能先收到位置更新，早于 WM_SIZE 推送 QWindow 几何。
        const auto* position = reinterpret_cast<const WINDOWPOS*>(msg->lParam);
        RECT current{};
        if (position && !(position->flags & SWP_NOSIZE) && GetWindowRect(msg->hwnd, &current)
            && (position->cx != current.right - current.left || position->cy != current.bottom - current.top))
            setInteractiveResizing(true);
    }
    return false;
}
