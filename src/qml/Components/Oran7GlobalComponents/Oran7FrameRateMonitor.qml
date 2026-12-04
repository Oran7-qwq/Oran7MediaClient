import QtQml
import QtQuick.Window

// 只统计前台窗口的实际提交帧；后台停顿不能混入恢复后的第一个采样窗口。
QtObject {
    id: root
    property QtObject targetWindow: null
    property bool enabled: true
    readonly property bool samplingActive: enabled && targetWindow !== null && targetWindow.visible
        && targetWindow.visibility !== Window.Minimized
    property real framesPerSecond: 0
    property bool hasSample: false
    property int frameCount: 0
    property double sampleStartMs: -1
    readonly property int sampleIntervalMs: 250

    function reset() {
        frameCount = 0
        sampleStartMs = -1
        framesPerSecond = 0
        hasSample = false
    }
    function recordFrame(now) {
        if (!samplingActive) return
        if (sampleStartMs < 0) {
            sampleStartMs = now
            return
        }
        frameCount++
    }
    function publish(now) {
        if (!samplingActive || sampleStartMs < 0) return
        const elapsed = now - sampleStartMs
        if (elapsed <= 0) { reset(); return }
        // 恢复时可能先收到一次旧定时器事件，不用几毫秒的残缺窗口发布 0 FPS。
        if (elapsed < sampleIntervalMs) return
        framesPerSecond = frameCount * 1000 / elapsed
        hasSample = true
        frameCount = 0
        sampleStartMs = now
    }
    onSamplingActiveChanged: reset()
    onTargetWindowChanged: reset()
    property Connections windowEvents: Connections {
        target: root.targetWindow
        function onFrameSwapped() { root.recordFrame(Date.now()) }
    }
    property Timer publishTimer: Timer {
        interval: root.sampleIntervalMs
        repeat: true
        running: root.samplingActive
        onTriggered: root.publish(Date.now())
    }
}
