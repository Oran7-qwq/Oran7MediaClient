import QtQuick
import Qt5Compat.GraphicalEffects
import "../../Basic"

// 推荐列表、推荐模式菜单和音量弹窗共用的圆角磨砂背景。
Item {
    id: root
    property Item blurSource: BasicConfig.backgroundVideoSource
    property color surfaceColor: "#202735"
    property real radius: 18
    property point sourceTrackingPosition: Qt.point(0, 0)
    property Item stationaryBackdropAnchor: null
    property point stationaryBackdropOffset: Qt.point(0, 0)

    Rectangle {
        id: shadowShape
        anchors.fill: parent
        radius: root.radius
        color: "black"
        visible: false
        antialiasing: true
    }
    DropShadow {
        anchors.fill: parent
        source: shadowShape
        horizontalOffset: 0
        verticalOffset: 3
        radius: 12
        samples: 25
        color: "#99000000"
        transparentBorder: true
        cached: true
    }
    // 先合成底色和方形磨砂，最后一次性裁切圆角，保留边缘的渐变透明度。
    Item {
        id: backgroundContent
        anchors.fill: parent
        layer.enabled: true
        layer.smooth: true
        layer.effect: OpacityMask { maskSource: cornerMask }
        Rectangle {
            anchors.fill: parent
            color: root.surfaceColor
        }
        Oran7BlurCard {
            id: backdrop
            anchors.fill: parent
            blurSource: root.blurSource
            blurEnabled: root.visible && root.blurSource !== null
            borderRadius: 0
            borderWidth: 0
            showTopHighlight: false
            themeColor: "#b8212939"
            blurAmount: 0.7
            saturation: 0.1
            brightness: 0.02
            contrast: 0.15
            sourceTrackingPosition: root.sourceTrackingPosition
            sourceCoordinateItem: root.stationaryBackdropAnchor ?? backdrop
            sourceCoordinateOffset: root.stationaryBackdropOffset
        }
    }
    Rectangle {
        id: cornerMask
        anchors.fill: parent
        radius: root.radius
        color: "white"
        antialiasing: true
        visible: false
    }
}
