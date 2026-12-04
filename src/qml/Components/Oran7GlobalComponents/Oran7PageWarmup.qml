import QtQuick
import QtQuick.Window

// 隐藏目标页的正常绘制，以极小目标完成材质/纹理预热；等待真实呈现帧再交接。
// 预热只发生在切换期间，活动页面始终直接绘制，不增加常驻全屏离屏层。
ShaderEffectSource {
    id: root
    objectName: "pageFrameWarmup"
    property Item target: null
    property bool warming: false
    // 页面可提供可见区装载门槛；不等待曲库扫描或网络刷新。
    readonly property bool contentReady: target?.presentationReady !== false
    property int presentedFrames: 0
    signal ready(Item page)
    sourceItem: warming ? target : null
    hideSource: true
    live: false
    visible: warming && target !== null
    width: 1
    height: 1
    textureSize: Qt.size(1, 1)
    z: -1000
    function prepare(page) {
        target = page
        presentedFrames = 0
        warming = !!page
        if (warming) {
            scheduleUpdate()
            if (root.Window.window) root.Window.window.update()
        }
    }
    function cancel() {
        warming = false
        target = null
        presentedFrames = 0
    }
    Connections {
        target: root.Window.window
        enabled: root.warming
        function onFrameSwapped() {
            if (!root.warming) return
            if (!root.contentReady) root.presentedFrames = 0
            if (!root.contentReady || ++root.presentedFrames < 2) {
                root.scheduleUpdate()
                root.Window.window.update()
                return
            }
            const page = root.target
            root.cancel()
            root.ready(page)
        }
    }
}
