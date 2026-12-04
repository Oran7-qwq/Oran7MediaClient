import QtQuick

// 仅抑制被完全遮挡区域的场景图绘制，保留页面实例、visible 状态与纹理缓存。
// 其它磨砂采样仍可引用 target，不因遮挡触发列表重新淡入或媒体启停。
ShaderEffectSource {
    property Item target: null
    property bool occluded: false
    sourceItem: occluded ? target : null
    hideSource: true
    live: false
    visible: false
    width: 0
    height: 0
    textureSize: Qt.size(1, 1)
}
