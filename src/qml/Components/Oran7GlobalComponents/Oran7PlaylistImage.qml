import QtQuick
import QtQuick.Window

// 列表小图直接采样 Image 纹理，一次绘制完成染色或圆角，不为每行创建离屏遮罩。
Item {
    id: root
    property url source
    property alias sourceSize: image.sourceSize
    property bool tinted: false
    property color tint: "white"
    property real radius: 0
    property bool crop: false
    readonly property url safeSource: {
        const path = String(source)
        if (!path || path.indexOf("://") >= 0 || path.indexOf("qrc:") === 0) return path
        return "file:///" + path.replace(/\\/g, "/")
    }

    Image {
        id: image
        objectName: "playlistImageSource"
        anchors.fill: parent
        source: root.safeSource
        visible: false
        asynchronous: true
        cache: true
        smooth: true
        mipmap: false
        sourceSize: Qt.size(Math.max(1, Math.ceil(root.width * Screen.devicePixelRatio)),
                            Math.max(1, Math.ceil(root.height * Screen.devicePixelRatio)))
    }
    ShaderEffect {
        objectName: "playlistImageEffect"
        anchors.fill: parent
        visible: image.status === Image.Ready
        property Item source: image
        property color tintColor: root.tinted ? root.tint : "transparent"
        property real tintEnabled: root.tinted ? 1 : 0
        property real cornerRadius: Math.max(0, Math.min(root.radius, width / 2, height / 2))
        property vector2d targetSize: Qt.vector2d(Math.max(1, width), Math.max(1, height))
        property vector2d cropScale: {
            if (!root.crop || image.implicitWidth <= 0 || image.implicitHeight <= 0)
                return Qt.vector2d(1, 1)
            const ratio = (width / Math.max(1, height)) / (image.implicitWidth / image.implicitHeight)
            return ratio < 1 ? Qt.vector2d(ratio, 1) : Qt.vector2d(1, 1 / ratio)
        }
        fragmentShader: "qrc:/shaders/playlistImage.frag.qsb"
    }
}
