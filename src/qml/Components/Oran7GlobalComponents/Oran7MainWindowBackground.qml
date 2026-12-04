import QtQuick
import QtMultimedia
import Oran7Startup 1.0
import Oran7UI.Impl 1.0

// 背景在启动遮罩内预热，首帧/图片终态才就绪；回退一旦选定便不再被晚到视频抢回。
Item {
    id: root
    property string mode: "Image"
    property bool dwmEnabled: false
    property bool nativeReady: false
    property bool prepareActive: false
    property bool playbackAllowed: true
    property url videoUrl: ""
    property url imageUrl: ""
    property color baseColor: "#171a22"
    property int imageWidth: 1920
    property int imageHeight: 1080
    property bool parallaxEnabled: true
    property bool parallaxMotionAllowed: true
    property bool parallaxSuspended: false
    property real parallaxPadding: 30
    readonly property real mediaPadding: parallaxEnabled && isFinite(parallaxPadding)
        ? Math.max(0, Math.min(30, parallaxPadding)) : 0
    clip: true
    property int videoTimeoutMs: 5000
    property bool videoFailed: false
    property bool initialized: false
    readonly property bool wantsVideo: !dwmEnabled && mode === "Video"
    readonly property string selectedLayer: dwmEnabled ? "Dwm" : wantsVideo && !videoFailed ? "Video" : "Image"
    readonly property bool ready: prepareActive && nativeReady && (selectedLayer === "Dwm"
        || (selectedLayer === "Video" ? frameMonitor.frameReady
            : still.status === Image.Ready || still.status === Image.Error || still.status === Image.Null))
    readonly property var videoSink: videoLayer.item?.sink ?? null
    readonly property var mediaPlayer: videoLayer.item?.player ?? null
    function play() {
        if (mediaPlayer && playbackAllowed && prepareActive && wantsVideo && !videoFailed
                && mediaPlayer.source.toString().length && mediaPlayer.playbackState !== MediaPlayer.PlayingState)
            mediaPlayer.play()
    }
    function pause() { if (mediaPlayer) mediaPlayer.pause() }
    function prepareVideo() {
        if (!mediaPlayer || !initialized || !prepareActive || !wantsVideo || videoFailed) return
        // onLoaded 与配置变化可能在同一轮事件中到达，同一地址只提交一次。
        if (mediaPlayer.source.toString() !== videoUrl.toString()) mediaPlayer.source = videoUrl
        play()
        if (playbackAllowed && !frameMonitor.frameReady) deadline.restart()
    }
    function reloadVideo() {
        if (!initialized) return
        deadline.stop()
        if (mediaPlayer) mediaPlayer.stop()
        frameMonitor.reset()
        videoFailed = false
        prepareVideo()
    }
    function useImageFallback() {
        if (!wantsVideo || videoFailed) return
        videoFailed = true
        deadline.stop()
        if (mediaPlayer) mediaPlayer.stop()
        frameMonitor.reset()
    }
    onPlaybackAllowedChanged: {
        if (!initialized) return
        if (playbackAllowed) {
            play()
            if (prepareActive && wantsVideo && !videoFailed && !frameMonitor.frameReady) deadline.restart()
        } else { deadline.stop(); pause() }
    }
    onVideoUrlChanged: reloadVideo()
    onWantsVideoChanged: reloadVideo()
    onPrepareActiveChanged: {
        if (!initialized) return
        if (prepareActive) {
            play()
            if (playbackAllowed && wantsVideo && !videoFailed && !frameMonitor.frameReady) deadline.restart()
        } else { deadline.stop(); pause() }
    }
    Component.onCompleted: { initialized = true; reloadVideo() }
    Rectangle { anchors.fill: parent; color: root.baseColor; visible: !root.dwmEnabled }
    Oran7PointerParallax {
        id: imagePointer
        objectName: "mainBackgroundParallax"
        anchors.fill: parent
        maximumOffset: root.mediaPadding
        suspended: !root.playbackAllowed || root.parallaxSuspended
        active: root.parallaxEnabled && root.parallaxMotionAllowed && root.prepareActive
            && root.nativeReady && (still.visible
                || (root.selectedLayer === "Video" && frameMonitor.frameReady))
            && (!root.Window.window || root.Window.window.opacity > 0)
    }
    // 图片/视频共享同一取景窗口，切换模式不重置视差。
    Item {
        id: mediaStage
        objectName: "mainBackgroundMediaStage"
        property real parallaxX: imagePointer.offset.x
        property real parallaxY: imagePointer.offset.y
        Behavior on parallaxX { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Behavior on parallaxY { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        x: -root.mediaPadding + Math.max(-root.mediaPadding, Math.min(root.mediaPadding, parallaxX))
        y: -root.mediaPadding + Math.max(-root.mediaPadding, Math.min(root.mediaPadding, parallaxY))
        width: root.width + root.mediaPadding * 2
        height: root.height + root.mediaPadding * 2
        Image {
            id: still
            objectName: "mainBackgroundImage"
            anchors.fill: parent
            source: root.dwmEnabled ? "" : root.imageUrl
            sourceSize.width: root.imageWidth; sourceSize.height: root.imageHeight
            asynchronous: true
            cache: false; mipmap: false; smooth: true
            fillMode: Image.PreserveAspectCrop
            visible: root.selectedLayer === "Image" && status === Image.Ready
        }
        Loader {
            id: videoLayer
            objectName: "mainBackgroundVideoLayer"
            anchors.fill: parent
            // 图片、DWM与失败回退不保留Windows媒体会话/EVR设备。
            // 视频模式只是最小化时保持实例和最后一帧，继续沿用pause/play。
            active: root.initialized && root.prepareActive && root.wantsVideo && !root.videoFailed
            onLoaded: root.prepareVideo()
            sourceComponent: Item {
                property alias player: player
                property alias sink: output.videoSink
                VideoOutput {
                    id: output
                    objectName: "mainBackgroundVideoOutput"
                    anchors.fill: parent
                    fillMode: VideoOutput.PreserveAspectCrop
                    visible: root.selectedLayer === "Video"
                }
                MediaPlayer {
                    id: player
                    objectName: "mainBackgroundPlayer"
                    videoOutput: output
                    loops: MediaPlayer.Infinite
                    autoPlay: false
                    // 没有 AudioOutput，背景视频保持静音。
                    onErrorOccurred: root.useImageFallback()
                }
            }
        }
    }
    Oran7BackgroundFrameMonitor {
        id: frameMonitor
        sink: root.videoSink
        onFrameReadyChanged: if (frameReady) deadline.stop()
    }
    Timer {
        id: deadline
        interval: root.videoTimeoutMs
        onTriggered: root.useImageFallback()
    }
}
