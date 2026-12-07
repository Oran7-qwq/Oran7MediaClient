import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import Qt5Compat.GraphicalEffects

// 歌词页左侧旋转黑胶唱机组件：
// 外层套半透明磨砂玻璃圆盘底座与底部外缘阴影，内层为黑胶唱片与大比例圆形专辑封面，
// 顶部配随播放状态平滑落针/抬针的极简白色唱针摆臂；旋转启停与 BottomPage 严格同步。
Item {
    id: root
    objectName: "lyricsVinylDisc"

    property url coverSource: ""
    property Item blurSource: null
    property bool playing: false
    property bool presentationActive: true
    property string vinylStyle: "acrylic" // "acrylic" | "classic"
    property real vinylOpacity: 0.55
    property bool renderingActive: true
    property bool showTonearm: true

    readonly property bool useShaderDisc: GraphicsInfo.api !== GraphicsInfo.Software && blurSource !== null
    readonly property real discDiameter: Math.min(width, height)
    readonly property real bezelWidth: 13
    readonly property real vinylDiameter: Math.max(0, discDiameter - bezelWidth * 2)
    readonly property real blurPadding: 24
    readonly property real shadowPadding: 22

    property real classicMix: vinylStyle === "classic" ? 1.0 : 0.0
    Behavior on classicMix {
        NumberAnimation { duration: 280; easing.type: Easing.InOutCubic }
    }

    signal togglePlaybackRequested()

    // 盘面主体容器（外圈半透明玻璃圆盘底座 + 内层黑胶本体 + 底部外缘阴影）
    Item {
        id: discBody
        anchors.centerIn: parent
        width: root.discDiameter
        height: root.discDiameter

        Loader {
            anchors.fill: parent
            active: root.useShaderDisc && root.discDiameter > 0
            sourceComponent: Item {
                anchors.fill: parent

                ShaderEffectSource {
                    id: discBackdropCapture
                    x: -root.blurPadding
                    y: -root.blurPadding
                    width: parent.width + root.blurPadding * 2
                    height: parent.height + root.blurPadding * 2
                    sourceItem: root.blurSource
                    sourceRect: {
                        if (!root.blurSource)
                            return Qt.rect(0, 0, width, height)
                        const _ = root.x + root.y + root.width + root.height
                            + (root.parent ? root.parent.x + root.parent.y + root.parent.width + root.parent.height : 0)
                            + root.blurSource.width + root.blurSource.height
                        var pos = discBody.mapToItem(root.blurSource, -root.blurPadding, -root.blurPadding)
                        return Qt.rect(pos.x, pos.y, width, height)
                    }
                    live: root.visible && root.renderingActive && root.presentationActive
                    recursive: false
                    visible: false
                }

                MultiEffect {
                    id: discBackdropBlur
                    x: -root.blurPadding
                    y: -root.blurPadding
                    width: parent.width + root.blurPadding * 2
                    height: parent.height + root.blurPadding * 2
                    source: discBackdropCapture
                    autoPaddingEnabled: false
                    blurEnabled: true
                    blurMax: 32
                    blur: 0.45
                    saturation: 0.05
                    brightness: 0.0
                    contrast: 0.0
                    visible: false
                    layer.enabled: true
                    layer.smooth: true
                    layer.sourceRect: Qt.rect(
                        root.blurPadding,
                        root.blurPadding,
                        Math.max(1, parent.width),
                        Math.max(1, parent.height)
                    )
                }

                ShaderEffect {
                    objectName: "lyricsVinylShaderSurface"
                    anchors.fill: parent
                    anchors.margins: -root.shadowPadding
                    property Item blurTexture: discBackdropBlur
                    property size discSize: Qt.size(Math.max(1, parent.width), Math.max(1, parent.height))
                    property real bezelWidth: root.bezelWidth
                    property real shadowPadding: root.shadowPadding
                    property real innerRadiusRatio: 0.62
                    property real classicMix: root.classicMix
                    property real discOpacity: root.vinylOpacity
                    property real discRotation: spinningCenter.rotation * Math.PI / 180.0
                    fragmentShader: "qrc:/shaders/vinylDisc.frag.qsb"
                }
            }
        }

        // 软件后端或无背景源时的回退盘面（保留外圈半透明玻璃圆盘 + 内层黑胶）
        Rectangle {
            objectName: "lyricsVinylFallbackBezel"
            anchors.fill: parent
            radius: width / 2
            visible: !root.useShaderDisc
            color: "#16ffffff"
            border.width: 1
            border.color: "#28ffffff"
            antialiasing: true
        }
        Rectangle {
            objectName: "lyricsVinylFallbackSurface"
            anchors.centerIn: parent
            width: root.vinylDiameter
            height: root.vinylDiameter
            radius: width / 2
            visible: !root.useShaderDisc
            color: root.vinylStyle === "classic"
                ? Qt.rgba(0.05, 0.055, 0.07, Math.min(0.96, 0.36 + root.vinylOpacity * 0.62))
                : Qt.rgba(1.0, 1.0, 1.0, Math.max(0.08, root.vinylOpacity * 0.20))
            border.width: 1
            border.color: root.vinylStyle === "classic" ? "#26ffffff" : "#52ffffff"
            antialiasing: true
        }

        // 斜向白色锥形渐变高光层（裁切至黑胶本体范围）
        ConicalGradient {
            id: discSheenSource
            anchors.centerIn: parent
            width: root.vinylDiameter
            height: root.vinylDiameter
            angle: 35
            visible: false
            gradient: Gradient {
                GradientStop { position: 0.00; color: "#00ffffff" }
                GradientStop { position: 0.12; color: "#20ffffff" }
                GradientStop { position: 0.24; color: "#00ffffff" }
                GradientStop { position: 0.50; color: "#00ffffff" }
                GradientStop { position: 0.62; color: "#18ffffff" }
                GradientStop { position: 0.74; color: "#00ffffff" }
                GradientStop { position: 1.00; color: "#00ffffff" }
            }
        }
        Rectangle {
            id: discSheenMask
            anchors.centerIn: parent
            width: root.vinylDiameter
            height: root.vinylDiameter
            radius: width / 2
            color: "white"
            antialiasing: true
            visible: false
            layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
            layer.smooth: true
        }
        MultiEffect {
            anchors.fill: discSheenSource
            source: discSheenSource
            visible: GraphicsInfo.api !== GraphicsInfo.Software && root.vinylDiameter > 0
            opacity: root.vinylStyle === "classic" ? 0.38 : 0.72
            maskEnabled: true
            maskSource: discSheenMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        // 旋转中心组件：细暗色包边环 + 干净大比例圆形专辑封面（占黑胶直径约 61%，无遮挡轴孔）
        Item {
            id: spinningCenter
            objectName: "lyricsVinylSpinner"
            anchors.centerIn: parent
            width: Math.round(root.vinylDiameter * 0.62)
            height: width

            // 与 BottomPage 黑胶采用相同的 RotationAnimation 启停策略，暂停时可靠停留在当前角度
            RotationAnimation on rotation {
                id: spinAnimation
                objectName: "lyricsVinylRotationAnimation"
                from: 0
                to: 360
                duration: 20000
                loops: Animation.Infinite
                running: true
                paused: !root.playing || !root.visible || !root.presentationActive
            }

            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: "#d00a0d14"
                border.width: 1
                border.color: "#2cffffff"
                antialiasing: true
            }

            Oran7RoundedImage {
                id: albumCover
                objectName: "lyricsVinylCover"
                anchors.centerIn: parent
                width: Math.round(root.vinylDiameter * 0.59)
                height: width
                radius: width / 2
                visible: String(root.coverSource).length > 0
                source: root.coverSource
            }
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: mouse => {
                const dx = mouse.x - width / 2
                const dy = mouse.y - height / 2
                if (dx * dx + dy * dy <= (width / 2) * (width / 2))
                    root.togglePlaybackRequested()
            }
        }
    }

    // 顶部极简白色唱针摆臂：播放时平滑落针贴近黑胶，暂停时优雅抬起离开盘面。
    Item {
        id: tonearm
        objectName: "lyricsVinylTonearm"
        visible: root.showTonearm && root.discDiameter > 0
        readonly property real armScale: Math.max(0.75, Math.min(1.15, root.discDiameter / 320))
        width: 160 * armScale
        height: 110 * armScale
        x: discBody.x + discBody.width * 0.5 - 14 * armScale
        y: discBody.y - 52 * armScale
        z: 2

        transform: Rotation {
            origin.x: 14 * tonearm.armScale
            origin.y: 14 * tonearm.armScale
            angle: root.playing ? 18 : -10
            Behavior on angle {
                NumberAnimation { duration: 420; easing.type: Easing.InOutCubic }
            }
        }

        // 唱臂弯曲细杆
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                fillColor: "transparent"
                strokeColor: "#f2f5fc"
                strokeWidth: 4.2 * tonearm.armScale
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                startX: 14 * tonearm.armScale
                startY: 14 * tonearm.armScale
                PathQuad {
                    x: 74 * tonearm.armScale
                    y: 54 * tonearm.armScale
                    controlX: 44 * tonearm.armScale
                    controlY: 44 * tonearm.armScale
                }
                PathLine {
                    x: 112 * tonearm.armScale
                    y: 58 * tonearm.armScale
                }
            }
        }

        // 唱头
        Rectangle {
            x: 108 * tonearm.armScale
            y: 50 * tonearm.armScale
            width: 24 * tonearm.armScale
            height: 14 * tonearm.armScale
            radius: 3.5 * tonearm.armScale
            rotation: 6
            color: "#ffffff"
            border.width: 1
            border.color: "#33000000"
            antialiasing: true
        }

        // 转轴底座（外半透明环 + 白色实心圆心）
        Rectangle {
            x: 2 * tonearm.armScale
            y: 2 * tonearm.armScale
            width: 24 * tonearm.armScale
            height: 24 * tonearm.armScale
            radius: width / 2
            color: "#38ffffff"
            antialiasing: true
            Rectangle {
                anchors.centerIn: parent
                width: 14 * tonearm.armScale
                height: 14 * tonearm.armScale
                radius: width / 2
                color: "#ffffff"
                antialiasing: true
            }
        }
    }
}
