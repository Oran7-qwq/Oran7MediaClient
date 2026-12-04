// Oran7LazyWindowHost.qml
// 按需创建独立顶层 Window，并在窗口隐藏一段时间后销毁其 QQuickWindow。
//
// QSG_RENDER_LOOP=basic 下，隐藏窗口不会释放它的 QRhi/D3D11 设备，驱动线程池会一直保留；
// 只有销毁 QQuickWindow（Qt 的 windowDestroyed → destroyRhi）才会真正释放。
// 因此这里不做“隐藏即保留对象”的缓存，而是延迟销毁，再次需要时重建。
import QtQuick

QtObject {
    id: host

    // 创建窗口用的 Component；根对象必须是 Window。
    property Component windowComponent: null
    // 是否需要窗口存在；由业务状态绑定，而不是直接绑定 visible。
    property bool wanted: false
    // 隐藏后延迟销毁，避免暂停/恢复等短时间往复反复重建。
    property int releaseDelay: 1500
    // 当前窗口实例；销毁后置空。
    property var window: null

    function sync() {
        if (!windowComponent)
            return
        if (wanted) {
            releaseTimer.stop()
            if (!window && !createScheduled) {
                // 不在 wanted 的变更处理里同步创建：容器创建时可能回写 wanted 依赖的属性，
                // 同步创建会被 QML 判成绑定环，后续 wanted=false 不再生效。
                createScheduled = true
                Qt.callLater(createNow)
            }
        } else if (window) {
            releaseTimer.restart()
        }
    }

    function createNow() {
        createScheduled = false
        if (!window && wanted && windowComponent)
            window = windowComponent.createObject(null)
    }

    function releaseNow() {
        if (!window)
            return
        window.destroy()
        window = null
    }

    onWantedChanged: sync()
    onWindowComponentChanged: sync()

    property bool createScheduled: false

    property Timer releaseTimer: Timer {
        interval: host.releaseDelay
        onTriggered: {
            if (!host.window)
                return
            // 仍在显示（例如歌词淡出/可视化衰减）时继续等，避免打断可见内容。
            if (host.window.visible) {
                restart()
                return
            }
            host.releaseNow()
        }
    }
}
