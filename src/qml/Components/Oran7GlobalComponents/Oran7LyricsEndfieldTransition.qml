import QtQuick

// 全屏歌词页的终末地工业风入场转场层：
// 机械扇区黑胶圆盘拼装 -> CMYK 色带与荧光黄绿像素十字星爆射 -> 45° 旋转菱格撕裂揭幕 -> 同心圆声波与双扫描指针余韵。
// 借助 Client.prepareShader 在启动空闲期后台异步预编译为 DXBC 字节码，首次点击打开零 GUI 阻塞；播放结束后自动卸载零 GPU 开销。
Item {
    id: root
    objectName: "lyricsEndfieldTransition"

    property var shaderClient: null
    property bool prewarmReady: false
    property int duration: 1380
    readonly property url shaderSource: "qrc:/shaders/lyricsEndfieldTransition.frag.qsb"
    readonly property bool rhiReady: GraphicsInfo.api !== GraphicsInfo.Software
    readonly property bool asyncPrecompilerAvailable: shaderClient !== null && shaderClient !== undefined
                                                      && typeof shaderClient.prepareShader === "function"

    property url preparedSource: ""
    property real progress: 1.0
    readonly property bool playing: transitionAnim.running
    // 揭幕完成前短暂阻止重复点击，防止中途误触关闭
    readonly property bool blockingInput: transitionAnim.running && progress < 0.76

    visible: rhiReady && (transitionAnim.running || progress < 0.999)

    function requestPrewarm() {
        if (!rhiReady || !prewarmReady || preparedSource.toString() !== "")
            return
        if (!asyncPrecompilerAvailable) {
            preparedSource = shaderSource
            return
        }
        const ready = shaderClient.prepareShader(shaderSource)
        if (ready && ready.toString() !== "")
            preparedSource = ready
    }

    function play() {
        if (!rhiReady)
            return
        // 若用户在启动后极短时间内即打开歌词页且后台预编译尚未返回，仍可平滑回退到原 qsb 立即播放
        if (preparedSource.toString() === "") {
            if (asyncPrecompilerAvailable) {
                const ready = shaderClient.prepareShader(shaderSource)
                preparedSource = (ready && ready.toString() !== "") ? ready : shaderSource
            } else {
                preparedSource = shaderSource
            }
        }
        transitionAnim.stop()
        progress = 0.0
        transitionAnim.start()
    }

    function stop() {
        transitionAnim.stop()
        progress = 1.0
    }

    onPrewarmReadyChanged: requestPrewarm()
    onShaderClientChanged: requestPrewarm()
    Component.onCompleted: requestPrewarm()

    Connections {
        target: root.asyncPrecompilerAvailable ? root.shaderClient : null
        function onShaderPrepared(sourceUrl, readyUrl) {
            if (sourceUrl.toString() === root.shaderSource.toString())
                root.preparedSource = readyUrl
        }
    }

    NumberAnimation {
        id: transitionAnim
        target: root
        property: "progress"
        from: 0.0
        to: 1.0
        duration: root.duration
        easing.type: Easing.Linear
    }

    // 着色器挂载前的同色兜底底板，确保窗口首帧显现瞬间绝不透出底层歌词内容
    Rectangle {
        anchors.fill: parent
        color: "#2e3036"
        visible: root.visible && shaderLoader.status !== Loader.Ready && root.progress < 0.44
    }

    // 仅在转场播放期间挂载着色器，结束后立即销毁释放 GPU 资源
    Loader {
        id: shaderLoader
        anchors.fill: parent
        active: root.visible && root.preparedSource.toString() !== ""
        sourceComponent: ShaderEffect {
            anchors.fill: parent
            property size itemSize: Qt.size(Math.max(1, width), Math.max(1, height))
            property real progress: root.progress
            fragmentShader: root.preparedSource
        }
    }
}
