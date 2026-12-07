import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import Oran7UI.Impl

// 歌词页右下角圆形毛玻璃样式按钮与向上弹出的界面样式设置菜单。
Item {
    id: root
    objectName: "lyricsStyleMenu"

    property Item blurSource: null
    property color accentColor: "#6d9bff"
    property bool ambientBlurEnabled: false
    property bool vinylEnabled: true
    property string vinylStyle: "acrylic"
    property real vinylOpacity: 0.55
    property bool lyricDepthBlurEnabled: true
    property bool renderingActive: true

    signal ambientBlurRequested(bool enabled)
    signal vinylEnabledRequested(bool enabled)
    signal vinylStyleRequested(string style)
    signal vinylOpacityRequested(real opacity)
    signal lyricDepthBlurRequested(bool enabled)

    readonly property font uiFont: typeof Oran7UiPreferences !== "undefined"
        ? Oran7UiPreferences.font : Qt.application.font
    readonly property alias popupOpen: stylePopup.opened

    width: 52
    height: 52

    function closeMenu() { stylePopup.close() }
    function toggleMenu() {
        if (stylePopup.opened) stylePopup.close()
        else stylePopup.open()
    }

    // 通用两段式胶囊切换控件（背景模式 / 黑胶样式）
    component SegmentedPill: Item {
        id: seg
        property string leftText: ""
        property string rightText: ""
        property bool rightSelected: false
        property string leftObjectName: ""
        property string rightObjectName: ""
        signal toggled(bool isRight)

        implicitWidth: 228
        implicitHeight: 34

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: "#24ffffff"
            border.width: 0
            border.color: "#2cffffff"
        }

        Rectangle {
            id: pillThumb
            x: seg.rightSelected ? seg.width / 2 + 2 : 2
            y: 2
            width: seg.width / 2 - 4
            height: seg.height - 4
            radius: height / 2
            color: "#58ffffff"
            border.width: 1
            border.color: "#48ffffff"
            Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        }

        Row {
            anchors.fill: parent
            ToolButton {
                objectName: seg.leftObjectName
                width: seg.width / 2
                height: seg.height
                hoverEnabled: true
                onClicked: seg.toggled(false)
                background: Rectangle {
                    radius: height / 2
                    color: parent.hovered && seg.rightSelected ? "#14ffffff" : "transparent"
                }
                contentItem: Label {
                    text: seg.leftText
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: !seg.rightSelected ? "#ffffff" : "#ccd4e4"
                    font.family: root.uiFont.family
                    font.pixelSize: 13
                    font.bold: !seg.rightSelected
                }
            }
            ToolButton {
                objectName: seg.rightObjectName
                width: seg.width / 2
                height: seg.height
                hoverEnabled: true
                onClicked: seg.toggled(true)
                background: Rectangle {
                    radius: height / 2
                    color: parent.hovered && !seg.rightSelected ? "#14ffffff" : "transparent"
                }
                contentItem: Label {
                    text: seg.rightText
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: seg.rightSelected ? "#ffffff" : "#ccd4e4"
                    font.family: root.uiFont.family
                    font.pixelSize: 13
                    font.bold: seg.rightSelected
                }
            }
        }
    }

    // 右下角圆形毛玻璃触发按钮（与底部播放条毛玻璃风格一致）
    Oran7BlurCard {
        id: triggerSurface
        anchors.fill: parent
        borderRadius: height / 2
        borderWidth: 1
        borderColor: styleButton.hovered || stylePopup.opened ? "#6effffff" : "#44ffffff"
        themeColor: styleButton.down ? "#36ffffff" : (styleButton.hovered || stylePopup.opened ? "#26ffffff" : "#18141d2e")
        showTopHighlight: false
        showBackdropWithoutBlur: true
        blurSource: root.blurSource
        blurEnabled: root.blurSource !== null
        renderingActive: root.renderingActive
        saturation: 0.25
        brightness: 0.08
        contrast: 0.25

        ToolButton {
            id: styleButton
            objectName: "lyricsStyleToggleButton"
            anchors.fill: parent
            hoverEnabled: true
            Accessible.name: qsTranslate("Oran7Ui", "界面样式设置")
            onClicked: root.toggleMenu()
            background: Item {}
            contentItem: Item {
                Shape {
                    anchors.centerIn: parent
                    width: 20
                    height: 18
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        fillColor: "transparent"
                        strokeColor: "#f2f5fc"
                        strokeWidth: 1.5
                        capStyle: ShapePath.RoundCap
                        PathSvg { path: "M2 4 H18 M2 9 H18 M2 14 H18" }
                    }
                    ShapePath {
                        fillColor: "#f2f5fc"
                        strokeColor: "#f2f5fc"
                        strokeWidth: 1.0
                        PathSvg {
                            path: "M7 4 m-2 0 a2 2 0 1 0 4 0 a2 2 0 1 0 -4 0 "
                                + "M13 9 m-2 0 a2 2 0 1 0 4 0 a2 2 0 1 0 -4 0 "
                                + "M8 14 m-2 0 a2 2 0 1 0 4 0 a2 2 0 1 0 -4 0"
                        }
                    }
                }
            }
            ToolTip.visible: hovered && !stylePopup.opened
            ToolTip.text: Accessible.name
        }
    }

    // 向上弹出的毛玻璃样式悬浮菜单：高度严格跟随 ColumnLayout 自适应，防止内容溢出。
    Popup {
        id: stylePopup
        objectName: "lyricsStylePopup"
        x: root.width - width
        y: -height - 12
        width: 260
        padding: 16
        height: menuContent.implicitHeight + topPadding + bottomPadding
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.94; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
            }
        }
        exit: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 140; easing.type: Easing.InCubic }
                NumberAnimation { property: "scale"; from: 1.0; to: 0.96; duration: 140; easing.type: Easing.InCubic }
            }
        }
        transformOrigin: Item.BottomRight

        background: Oran7BlurCard {
            implicitWidth: stylePopup.width
            implicitHeight: stylePopup.height
            width: stylePopup.width
            height: stylePopup.height
            borderRadius: 16
            borderWidth: 0
            borderColor: "#42ffffff"
            themeColor: "#92182032"
            showTopHighlight: false
            showBackdropWithoutBlur: true
            blurSource: root.blurSource
            blurEnabled: root.blurSource !== null && stylePopup.visible
            renderingActive: root.renderingActive && stylePopup.visible
            sourceCoordinateItem: root
            sourceCoordinateOffset: Qt.point(stylePopup.x, stylePopup.y)
            saturation: 0.2
            brightness: 0.04
            contrast: 0.2
        }

        contentItem: ColumnLayout {
            id: menuContent
            objectName: "lyricsStyleMenuContent"
            width: stylePopup.availableWidth
            spacing: 12

            Label {
                text: qsTranslate("Oran7Ui", "界面样式设置")
                color: "#ffffff"
                font.family: root.uiFont.family
                font.pixelSize: 15
                font.bold: true
                Layout.fillWidth: true
            }

            // 1. 背景模式：清晰壁纸 / 氛围模糊
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: qsTranslate("Oran7Ui", "背景模式")
                    color: "#cdd6e6"
                    font.family: root.uiFont.family
                    font.pixelSize: 13
                    Layout.fillWidth: true
                }
                SegmentedPill {
                    Layout.fillWidth: true
                    leftText: qsTranslate("Oran7Ui", "清晰壁纸")
                    rightText: qsTranslate("Oran7Ui", "氛围模糊")
                    leftObjectName: "lyricsBgModeClear"
                    rightObjectName: "lyricsBgModeBlur"
                    rightSelected: root.ambientBlurEnabled
                    onToggled: isRight => root.ambientBlurRequested(isRight)
                }
            }

            // 2. 黑胶唱片显示开关
            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: qsTranslate("Oran7Ui", "黑胶唱片")
                    color: "#cdd6e6"
                    font.family: root.uiFont.family
                    font.pixelSize: 13
                    Layout.fillWidth: true
                }
                Switch {
                    id: vinylEnabledSwitch
                    objectName: "lyricsVinylEnabledSwitch"
                    padding: 0
                    checked: root.vinylEnabled
                    onToggled: root.vinylEnabledRequested(checked)
                    indicator: Rectangle {
                        implicitWidth: 40
                        implicitHeight: 22
                        radius: 11
                        color: vinylEnabledSwitch.checked ? "#6ca6ff" : "#34ffffff"
                        border.width: 1
                        border.color: vinylEnabledSwitch.checked ? "#66ffffff" : "#2effffff"
                        Behavior on color { ColorAnimation { duration: 160 } }
                        Rectangle {
                            x: vinylEnabledSwitch.checked ? parent.width - width - 2 : 2
                            y: 2
                            width: 18
                            height: 18
                            radius: 9
                            color: "#ffffff"
                            Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                        }
                    }
                }
            }

            // 3. 黑胶样式：透明亚克力 / 经典深色
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8
                enabled: root.vinylEnabled
                opacity: root.vinylEnabled ? 1.0 : 0.45
                Behavior on opacity { NumberAnimation { duration: 160 } }
                Label {
                    text: qsTranslate("Oran7Ui", "黑胶样式")
                    color: "#cdd6e6"
                    font.family: root.uiFont.family
                    font.pixelSize: 13
                    Layout.fillWidth: true
                }
                SegmentedPill {
                    Layout.fillWidth: true
                    leftText: qsTranslate("Oran7Ui", "透明亚克力")
                    rightText: qsTranslate("Oran7Ui", "经典深色")
                    leftObjectName: "lyricsVinylStyleAcrylic"
                    rightObjectName: "lyricsVinylStyleClassic"
                    rightSelected: root.vinylStyle === "classic"
                    onToggled: isRight => root.vinylStyleRequested(isRight ? "classic" : "acrylic")
                }
            }

            // 4. 黑胶透明度滑块
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                enabled: root.vinylEnabled
                opacity: root.vinylEnabled ? 1.0 : 0.45
                Behavior on opacity { NumberAnimation { duration: 160 } }
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: qsTranslate("Oran7Ui", "黑胶透明度")
                        color: "#cdd6e6"
                        font.family: root.uiFont.family
                        font.pixelSize: 13
                        Layout.fillWidth: true
                    }
                    Label {
                        text: Math.round(root.vinylOpacity * 100) + "%"
                        color: "#e2e8f5"
                        font.family: root.uiFont.family
                        font.pixelSize: 12
                    }
                }
                Slider {
                    id: opacitySlider
                    objectName: "lyricsVinylOpacitySlider"
                    Layout.fillWidth: true
                    implicitHeight: 26
                    from: 0.15
                    to: 1.0
                    stepSize: 0.01
                    value: root.vinylOpacity
                    onMoved: root.vinylOpacityRequested(Math.round(value * 100) / 100)
                    background: Rectangle {
                        x: opacitySlider.leftPadding
                        y: opacitySlider.topPadding + opacitySlider.availableHeight / 2 - height / 2
                        width: opacitySlider.availableWidth
                        height: 4
                        radius: 2
                        color: "#38ffffff"
                        Rectangle {
                            width: opacitySlider.visualPosition * parent.width
                            height: parent.height
                            radius: 2
                            color: "#d8ffffff"
                        }
                    }
                    handle: Rectangle {
                        x: opacitySlider.leftPadding + opacitySlider.visualPosition * (opacitySlider.availableWidth - width)
                        y: opacitySlider.topPadding + opacitySlider.availableHeight / 2 - height / 2
                        width: 14
                        height: 14
                        radius: 7
                        color: "#ffffff"
                        border.width: 1
                        border.color: "#44000000"
                    }
                }
            }

            // 4. 歌词景深模糊开关
            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: qsTranslate("Oran7Ui", "歌词景深模糊")
                    color: "#cdd6e6"
                    font.family: root.uiFont.family
                    font.pixelSize: 13
                    Layout.fillWidth: true
                }
                Switch {
                    id: depthBlurSwitch
                    objectName: "lyricsDepthBlurSwitch"
                    padding: 0
                    checked: root.lyricDepthBlurEnabled
                    onToggled: root.lyricDepthBlurRequested(checked)
                    indicator: Rectangle {
                        implicitWidth: 40
                        implicitHeight: 22
                        radius: 11
                        color: depthBlurSwitch.checked ? "#6ca6ff" : "#34ffffff"
                        border.width: 1
                        border.color: depthBlurSwitch.checked ? "#66ffffff" : "#2effffff"
                        Behavior on color { ColorAnimation { duration: 160 } }
                        Rectangle {
                            x: depthBlurSwitch.checked ? parent.width - width - 2 : 2
                            y: 2
                            width: 18
                            height: 18
                            radius: 9
                            color: "#ffffff"
                            Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                        }
                    }
                }
            }
        }
    }
}
