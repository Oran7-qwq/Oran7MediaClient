import QtQuick

// 底部播放条上方的天气氛围层（雪天 / 雨天 / 樱花春叶 / 枫叶 / 关闭）。
// 各种场景拆分为独立精简着色器，并通过 Client.prepareShader 在后台线程异步预编译为 DXBC 字节码 +
// 异步 Loader 装载，彻底避免首次进入音乐页或切换天气时阻塞主 GUI 线程；
// 离开音乐页、关闭效果或窗口最小化时零 GPU 开销。
Item {
    id: root
    objectName: "bottomSnowOverlay"

    property bool active: false
    property bool prewarmReady: false
    property var shaderClient: null
    property string weatherMode: "snow" // "snow" | "rain" | "sakura" | "maple" | "none"
    property real snowHeight: 148
    property real sidePadding: 38

    readonly property bool rhiReady: GraphicsInfo.api !== GraphicsInfo.Software
    readonly property bool weatherActive: active && weatherMode !== "none" && rhiReady
    readonly property bool asyncPrecompilerAvailable: shaderClient !== null && shaderClient !== undefined
                                                      && typeof shaderClient.prepareShader === "function"
    property real effectTime: 0

    // 切换为 none 淡出时保持当前视觉模式，避免淡出瞬间闪回雪天
    property string lastVisualMode: "snow"
    function shaderUrlForMode(mode) {
        switch (mode) {
        case "rain":   return "qrc:/shaders/bottomRain.frag.qsb"
        case "sakura": return "qrc:/shaders/bottomSakura.frag.qsb"
        case "maple":  return "qrc:/shaders/bottomMaple.frag.qsb"
        case "snow":   return "qrc:/shaders/bottomSnow.frag.qsb"
        default:       return ""
        }
    }
    function prewarmCurrentMode() {
        if (!rhiReady || !prewarmReady || !asyncPrecompilerAvailable || weatherMode === "none")
            return
        const url = shaderUrlForMode(weatherMode)
        if (url !== "")
            shaderClient.prepareShader(url)
    }

    onWeatherModeChanged: {
        if (weatherMode !== "none")
            lastVisualMode = weatherMode
        prewarmCurrentMode()
    }
    onPrewarmReadyChanged: prewarmCurrentMode()
    onShaderClientChanged: prewarmCurrentMode()
    Component.onCompleted: {
        if (weatherMode !== "none")
            lastVisualMode = weatherMode
        prewarmCurrentMode()
    }

    property real snowWeight: lastVisualMode === "snow" ? 1.0 : 0.0
    property real rainWeight: lastVisualMode === "rain" ? 1.0 : 0.0
    property real sakuraWeight: lastVisualMode === "sakura" ? 1.0 : 0.0
    property real mapleWeight: lastVisualMode === "maple" ? 1.0 : 0.0

    Behavior on snowWeight {
        NumberAnimation { duration: 520; easing.type: Easing.InOutCubic }
    }
    Behavior on rainWeight {
        NumberAnimation { duration: 520; easing.type: Easing.InOutCubic }
    }
    Behavior on sakuraWeight {
        NumberAnimation { duration: 520; easing.type: Easing.InOutCubic }
    }
    Behavior on mapleWeight {
        NumberAnimation { duration: 520; easing.type: Easing.InOutCubic }
    }

    anchors.left: parent ? parent.left : undefined
    anchors.leftMargin: -sidePadding
    anchors.right: parent ? parent.right : undefined
    anchors.rightMargin: -sidePadding
    anchors.top: parent ? parent.top : undefined
    anchors.topMargin: -snowHeight
    anchors.bottom: parent ? parent.bottom : undefined

    opacity: weatherActive ? 1.0 : 0.0
    visible: opacity > 0.001 && parent !== null && parent.width > 0 && parent.height > 0

    Behavior on opacity {
        NumberAnimation {
            duration: root.weatherActive ? 500 : 320
            easing.type: root.weatherActive ? Easing.OutCubic : Easing.InCubic
        }
    }

    FrameAnimation {
        running: root.visible && root.Window.window?.visibility !== Window.Minimized
        onTriggered: root.effectTime = (root.effectTime + Math.min(frameTime, 0.05)) % 3600.0
    }

    component WeatherShaderLayer: Loader {
        id: layerLoader
        property url shaderSource
        property real layerWeight: 0
        property url preparedSource: ""
        readonly property bool layerNeeded: root.rhiReady && root.visible && layerWeight > 0.001

        function requestPrepare() {
            if (!layerNeeded || preparedSource.toString() !== "")
                return
            if (!root.asyncPrecompilerAvailable) {
                preparedSource = shaderSource
                return
            }
            const ready = root.shaderClient.prepareShader(shaderSource)
            if (ready && ready.toString() !== "")
                preparedSource = ready
        }

        onLayerNeededChanged: requestPrepare()
        Component.onCompleted: requestPrepare()

        Connections {
            target: root.asyncPrecompilerAvailable ? root.shaderClient : null
            function onShaderPrepared(sourceUrl, readyUrl) {
                if (sourceUrl.toString() === layerLoader.shaderSource.toString())
                    layerLoader.preparedSource = readyUrl
            }
        }

        anchors.fill: parent
        asynchronous: true
        active: layerNeeded && preparedSource.toString() !== ""
        opacity: status === Loader.Ready ? layerWeight : 0.0
        Behavior on opacity {
            NumberAnimation { duration: 360; easing.type: Easing.OutCubic }
        }
        sourceComponent: ShaderEffect {
            anchors.fill: parent
            property size itemSize: Qt.size(Math.max(1, width), Math.max(1, height))
            property size panelSize: Qt.size(
                Math.max(1, root.parent ? root.parent.width : 1),
                Math.max(1, root.parent ? root.parent.height : 1)
            )
            property real snowHeight: root.snowHeight
            property real sidePadding: root.sidePadding
            property real time: root.effectTime
            fragmentShader: layerLoader.preparedSource
        }
    }

    WeatherShaderLayer {
        shaderSource: "qrc:/shaders/bottomSnow.frag.qsb"
        layerWeight: root.snowWeight
    }

    WeatherShaderLayer {
        shaderSource: "qrc:/shaders/bottomRain.frag.qsb"
        layerWeight: root.rainWeight
    }

    WeatherShaderLayer {
        shaderSource: "qrc:/shaders/bottomSakura.frag.qsb"
        layerWeight: root.sakuraWeight
    }

    WeatherShaderLayer {
        shaderSource: "qrc:/shaders/bottomMaple.frag.qsb"
        layerWeight: root.mapleWeight
    }
}
