import QtQuick
import QtQuick.Effects

// 全屏歌词专用背景：一次限尺寸采样，模糊也在小纹理中完成，最后整体放大。
Item {
    id: root
    objectName: "lyricsWindowBackground"
    property Item backgroundSource: null
    property bool renderingActive: true
    property bool transitionActive: false
    property bool blurEnabled: true
    property color themeColor: "#05ffffff"
    property real saturation: 0.3
    property real brightness: 0.1
    property real contrast: 0.3
    property real borderWidth: 0
    readonly property int maximumTextureEdge: 1920
    property size sampleSize: Qt.size(1, 1)
    readonly property bool samplingLive: renderingActive && !transitionActive && !geometryTimer.running
    // 清晰壁纸与氛围模糊通过 MultiEffect 平滑过渡模糊度，不重建采样纹理。
    property real animatedBlurFactor: blurEnabled ? 1.0 : 0.0
    Behavior on animatedBlurFactor {
        NumberAnimation { duration: 360; easing.type: Easing.InOutCubic }
    }

    function commitSampling(initialFrame) {
        if (!renderingActive || (transitionActive && !initialFrame) || !backgroundSource) return
        geometryTimer.stop()
        const scale = Math.min(1, maximumTextureEdge / Math.max(width, height, 1))
        // 本组件存活期间只分配一次，宽高比变化只调整显示缩放。
        // 若同时改变 textureSize 和 MultiEffect 的尺寸，Qt 会撤销旧纹理再创建新资源。
        if (sampleSize.width <= 1 || sampleSize.height <= 1)
            sampleSize = Qt.size(Math.max(1, Math.round(width * scale)), Math.max(1, Math.round(height * scale)))
        capture.scheduleUpdate()
    }
    function requestSampling() {
        if (renderingActive) geometryTimer.restart()
    }
    onWidthChanged: requestSampling()
    onHeightChanged: requestSampling()
    onBackgroundSourceChanged: requestSampling()
    onRenderingActiveChanged: {
        if (renderingActive) {
            // 首次打开先准备一帧；是否持续采样由宿主区分打开、关闭和原生拉伸。
            if (sampleSize.width <= 1) commitSampling(true)
            else capture.scheduleUpdate()
            requestSampling()
        } else geometryTimer.stop()
    }
    onTransitionActiveChanged: if (!transitionActive) commitSampling()
    Connections {
        target: root.backgroundSource
        function onWidthChanged() { root.requestSampling() }
        function onHeightChanged() { root.requestSampling() }
    }
    Timer { id: geometryTimer; interval: 120; onTriggered: root.commitSampling() }
    Component.onCompleted: commitSampling()

    // 不依赖采样/着色器就绪，源临时失效也不能透出后面的主界面。
    Rectangle {
        objectName: "lyricsBackdropFallback"
        anchors.fill: parent
        color: "#201e29"
    }
    Item {
        id: sampledBackdrop
        width: root.sampleSize.width
        height: root.sampleSize.height
        transform: Scale { xScale: root.width / sampledBackdrop.width; yScale: root.height / sampledBackdrop.height }
        ShaderEffectSource {
            id: capture
            objectName: "lyricsBackdropCapture"
            width: sampledBackdrop.width
            height: sampledBackdrop.height
            textureSize: root.sampleSize
            sourceItem: root.backgroundSource
            // 保留空 sourceRect：Qt 在实际采样时使用源的完整当前尺寸。
            // 不能缓存源的旧宽高，否则最大化还原中的在途采样会把背景缩到左上角。
            live: root.samplingLive
            visible: !lyricsBackdropEffect.visible
            smooth: true
        }
        MultiEffect {
            id: lyricsBackdropEffect
            objectName: "lyricsBackdropEffect"
            anchors.fill: parent
            source: capture
            visible: root.animatedBlurFactor > 0.001
            autoPaddingEnabled: false
            blurEnabled: root.animatedBlurFactor > 0.001
            // 平滑插值模糊度与色彩参数，在「清晰壁纸」与「氛围模糊」间无跳变切换。
            blurMax: 32
            blur: root.animatedBlurFactor * Math.min(1, 31.2 / (32 * Math.max(root.width / sampledBackdrop.width,
                                                  root.height / sampledBackdrop.height, 1)))
            saturation: root.saturation * root.animatedBlurFactor
            brightness: root.brightness * root.animatedBlurFactor
            contrast: root.contrast * root.animatedBlurFactor
        }
    }
    Rectangle {
        anchors.fill: parent
        color: root.themeColor
        border.width: root.borderWidth
        border.color: "#44ffffff"
    }
}
