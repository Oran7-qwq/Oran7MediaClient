import QtQuick

Item {
    id: root
    property Item source: null
    property point sourcePosition: Qt.point(0, 0)
    property real radius: 0

    readonly property real cornerRadius: Math.max(0, Math.min(radius, width / 2, height / 2))
    readonly property vector2d targetSize: Qt.vector2d(width, height)
    readonly property vector4d sampleRegion: source && source.width > 0 && source.height > 0
        ? Qt.vector4d(sourcePosition.x / source.width, sourcePosition.y / source.height,
                      width / source.width, height / source.height)
        : Qt.vector4d(0, 0, 0, 0)

    // visible=false 仍可能同步已有材质。纹理回收时卸载采样器，保留外部布局项。
    // 恢复后仍直接使用原共享纹理，不增加占位纹理或常驻缓存。
    Loader {
        anchors.fill: parent
        active: root.source !== null && root.source.width > 0 && root.source.height > 0
            && root.width > 0 && root.height > 0
        sourceComponent: ShaderEffect {
            objectName: "playlistBlurSliceEffect"
            property Item source: root.source
            property vector2d targetSize: root.targetSize
            property vector4d sampleRegion: root.sampleRegion
            property real cornerRadius: root.cornerRadius
            fragmentShader: "qrc:/shaders/playlistBlurSlice.frag.qsb"
        }
    }
}
