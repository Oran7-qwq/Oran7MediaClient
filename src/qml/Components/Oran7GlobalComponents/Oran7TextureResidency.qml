import QtQuick
import QtQuick.Window

// 只管理可重建的纹理子树，页面实例、模型、委托和滚动位置不参与回收。
Item {
    id: root
    objectName: "textureResidency"
    visible: false
    property bool requested: false
    property bool contentReady: true
    property int idleTimeout: 15000
    property bool resident: false
    property bool wasEvicted: false
    property int presentedFrames: 0
    property bool initialized: false
    readonly property var frameWindow: root.Window.window
    readonly property bool ready: resident && contentReady && (frameWindow === null || presentedFrames >= 2)

    function requestFrame() {
        if (requested && resident && contentReady && presentedFrames < 2 && frameWindow)
            frameWindow.update()
    }
    function syncRequest() {
        if (!initialized) return
        if (requested) {
            idleTimer.stop()
            resident = true
            requestFrame()
        } else if (resident) {
            idleTimer.restart()
        }
    }
    onRequestedChanged: syncRequest()
    onContentReadyChanged: {
        if (!contentReady) presentedFrames = 0
        requestFrame()
    }
    onResidentChanged: if (!resident) presentedFrames = 0
    onFrameWindowChanged: { presentedFrames = 0; requestFrame() }
    onIdleTimeoutChanged: if (initialized && !requested && resident) idleTimer.restart()
    Component.onCompleted: { initialized = true; syncRequest() }
    Timer {
        id: idleTimer
        interval: Math.max(0, root.idleTimeout)
        onTriggered: {
            if (root.requested) return
            root.wasEvicted = true
            root.resident = false
        }
    }
    Connections {
        target: root.frameWindow
        enabled: root.requested && root.resident && root.contentReady && root.presentedFrames < 2
        function onFrameSwapped() {
            ++root.presentedFrames
            root.requestFrame()
        }
    }
}
