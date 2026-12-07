// Oran7BlurCard
import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Window
import "Oran7RenderActivity.js" as RenderActivity

Item {
    id: root

    property Item blurSource
    property real blurAmount: 0.65
    //property bool dragable: false

    property real blurMax: 48
    property real borderRadius: 7
    property color borderColor: "#44FFFFFF"
    property real borderWidth: 1
    property color themeColor: "#24FFFFFF"

    property color backGroundColor: "white"

    property bool blurEnabled: true
    property bool renderingActive: true
    readonly property bool renderingAllowed: RenderActivity.allowed(root)
    property int textureIdleTimeout: 15000
    readonly property bool presentationReady: !blurEnabled || !blurSource || textureResidency.ready
    property bool showBackdropWithoutBlur: false
    property real saturation: 0.3
    property real brightness: 0.1
    property real contrast: 0.3
    property bool showTopHighlight: true
    // 视口滚动时祖先会移动，卡片自己的 x、y 不一定变化。
    property point sourceTrackingPosition: Qt.point(0, 0)
    // 场景图位移动画期间可按固定宿主坐标采样，避免动画结束才跳换背景。
    property Item sourceCoordinateItem: root
    property point sourceCoordinateOffset: Qt.point(0, 0)

    // 当 blurSource 是 C++ 自定义渲染节点（QSGRenderNode）时设为 true。
    // 此模式下 sourceRect 直接使用 local 坐标（-padding, -padding），
    // 而不用 mapToItem()——避免 LeftPage/TopBar 等全局布局偏移被带入。
    property bool forceLocalSourceRect: false

    // 给 blur 预留额外采样区域
    property real blurPadding: Math.ceil(root.blurMax * root.blurAmount) + 4
    // RHI 下由解析 SDF 一次合成模糊、底色与描边，消除 MultiEffect 二值遮罩与无 MSAA 边框锯齿。
    readonly property bool useSdfSurface: GraphicsInfo.api !== GraphicsInfo.Software
    readonly property bool sdfSurfaceActive: useSdfSurface && effectLoader.active && effectLoader.status === Loader.Ready

    default property alias content: contentItem.data

    width: 300
    height: 200


    // MouseArea {
    //     anchors.fill: parent
    //     drag.target: root
    //     drag.axis: Drag.XAndYAxis
    //     enabled: root.dragable
    // }

    Oran7TextureResidency {
        id: textureResidency
        // 当前页被覆盖或主窗最小化时保留纹理，只停止采样；真正离页后才闲置回收。
        requested: root.blurEnabled && root.blurSource !== null && root.visible
        contentReady: effectLoader.status === Loader.Ready
        idleTimeout: root.textureIdleTimeout
    }

    // 隐藏时先保留短期复用，闲置后仅卸载采样/遮罩/模糊，内容区继续存活。
    Loader {
        id: effectLoader
        objectName: "blurCardEffectLoader"
        anchors.fill: parent
        active: root.blurEnabled && root.blurSource !== null && textureResidency.resident
        asynchronous: textureResidency.wasEvicted
        sourceComponent: Item {
            // 捕获背景内容：注意这里比 root 本身大一圈
            ShaderEffectSource {
                id: effectSource
                objectName: "blurCardSource"

                x: -root.blurPadding
                y: -root.blurPadding
                width: root.width + root.blurPadding * 2
                height: root.height + root.blurPadding * 2

                sourceItem: root.blurSource

                sourceRect: {
                    if (!root.blurSource)
                        return Qt.rect(0, 0, effectSource.width, effectSource.height)

                    // 强制 sourceRect 在窗口 resize、anchor 改变、root 移动时刷新
                    const forceUpdate =
                        root.x + root.y + root.width + root.height +
                        effectSource.width + effectSource.height +
                        (root.parent ? root.parent.width + root.parent.height : 0) +
                        root.sourceTrackingPosition.x + root.sourceTrackingPosition.y +
                        root.sourceCoordinateItem.x + root.sourceCoordinateItem.y +
                        root.sourceCoordinateOffset.x + root.sourceCoordinateOffset.y +
                        root.blurSource.width + root.blurSource.height

                    if (root.forceLocalSourceRect) {
                        // 直接使用 local 坐标，不经过 mapToItem()。
                        // 避免 LeftPage/TopBar 等窗口级偏移被混入 sourceRect。
                        return Qt.rect(
                            -root.blurPadding,
                            -root.blurPadding,
                            effectSource.width,
                            effectSource.height
                        )
                    }

                    var pos = root.sourceCoordinateItem.mapToItem(
                        root.blurSource,
                        root.sourceCoordinateOffset.x - root.blurPadding,
                        root.sourceCoordinateOffset.y - root.blurPadding
                    )

                    return Qt.rect(
                        pos.x,
                        pos.y,
                        effectSource.width,
                        effectSource.height
                    )
                }

                live: root.visible && root.renderingAllowed && root.Window.window?.visibility !== Window.Minimized
                recursive: false
                visible: false
            }

            // 软件后端回退时才创建位图遮罩，并开启平滑过渡避免硬切锯齿。
            Loader {
                id: maskLoader
                x: -root.blurPadding
                y: -root.blurPadding
                width: root.width + root.blurPadding * 2
                height: root.height + root.blurPadding * 2
                active: !root.useSdfSurface
                visible: false
                sourceComponent: Item {
                    anchors.fill: parent
                    layer.enabled: true
                    layer.smooth: true
                    visible: false

                    Rectangle {
                        x: root.blurPadding
                        y: root.blurPadding
                        width: root.width
                        height: root.height
                        radius: root.borderRadius
                        color: root.backGroundColor
                        antialiasing: true
                    }
                }
            }

            MultiEffect {
                id: blurEffect
                x: -root.blurPadding
                y: -root.blurPadding
                width: root.width + root.blurPadding * 2
                height: root.height + root.blurPadding * 2

                source: effectSource

                autoPaddingEnabled: false

                blurEnabled: true
                blurMax: root.blurMax
                blur: root.blurAmount

                maskEnabled: !root.useSdfSurface
                maskSource: root.useSdfSurface ? null : maskLoader.item
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0

                saturation: root.saturation
                brightness: root.brightness
                contrast: root.contrast
                colorization: 0.0

                visible: !root.useSdfSurface
                layer.enabled: root.useSdfSurface
                layer.smooth: true
                layer.sourceRect: Qt.rect(
                    root.blurPadding,
                    root.blurPadding,
                    Math.max(1, root.width),
                    Math.max(1, root.height)
                )
            }

            Loader {
                anchors.fill: parent
                active: root.useSdfSurface
                sourceComponent: ShaderEffect {
                    objectName: "blurCardSurface"
                    anchors.fill: parent
                    visible: root.width > 0 && root.height > 0
                    property Item blurTexture: blurEffect
                    property size cardSize: Qt.size(Math.max(1, width), Math.max(1, height))
                    property real cornerRadius: root.borderRadius
                    property real borderWidth: root.borderWidth
                    property color tintColor: root.themeColor
                    property color borderColor: root.borderColor
                    property real showTopHighlight: root.showTopHighlight ? 1.0 : 0.0
                    fragmentShader: "qrc:/shaders/blurCardSurface.frag.qsb"
                }
            }
        }
    }

    // 玻璃底色（RHI 模糊生效时已合并进 blurCardSurface.frag，避免与无 MSAA Rectangle 双重叠边）
    Rectangle {
        anchors.fill: parent
        radius: root.borderRadius
        color: root.themeColor
        antialiasing: true
        z: 1
        border.color: root.borderColor
        border.width: root.borderWidth
        visible: !root.sdfSurfaceActive && (root.blurEnabled || root.showBackdropWithoutBlur)
    }

    // 顶部高光线，增强玻璃质感
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        radius: root.borderRadius
        color: "#22FFFFFF"
        antialiasing: true
        opacity: 0.5
        z: 2
        visible: !root.sdfSurfaceActive && root.blurEnabled && root.showTopHighlight
    }

    Item {
        id: contentItem
        anchors.fill: parent
        clip: false
        z: 3
    }
}
