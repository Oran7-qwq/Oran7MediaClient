import QtQuick 2.15
import QtQuick.Controls 2.15
import Qt5Compat.GraphicalEffects

import "../GlobalSettings"
import "../../Components/Oran7GlobalComponents"
import "../../Components/Oran7SettingUiWindowItems"

import Client 1.0
import Oran7UI.Impl

Oran7SettingsPanel {
    id: root
    width: Oran7Theme.Oran7MainGUI.settingWinItemDefalutWidth
    x: root.savedNormalX

    property int  winIndex : 1

    property real savedNormalX: 80 + Oran7Theme.Oran7MainGUI.settingWinItemDefalutWidth * root.winIndex
    savedNormalY: 40
    savedNormalHeight: 700

    property point clickPos: Qt.point(0, 0)
    property bool mouseIsPressed: false

    animationDuration: Oran7MainUiSetting.toggleOpenAniDuration

    // 独立阴影，避免 layer.effect 在退出销毁时触发 Qt5Compat 的 data 警告。
    DropShadow {
        anchors.fill: ui_root
        source: ui_root
        horizontalOffset: 0
        verticalOffset: 5
        radius: 12
        samples: 16
        spread: 0.7
        color: Oran7MainUiSetting.winShadowColor
        transparentBorder: true
        z: -1
    }

    Rectangle {
        id: ui_root
        anchors.fill: parent
        color: "transparent"
        radius: 10

        Rectangle {
            id: ui_content
            anchors.fill: parent
            anchors.margins: 16  // 避开阴影边缘
            color: Oran7MainUiSetting.backColor
            Behavior on color{PropertyAnimation{duration: Oran7Theme.Primary.durationMid}}
            radius: 10
            clip: true
            opacity: 1

            Oran7SetingTitleItem{
                id:topDragRect
                title:qsTranslate("Oran7Ui", "视频播放器设置")
                anchors.top: parent.top
                anchors.margins: 2
            }

            //<--- ui content goes here --->
            Column{
                id:contene_column
                anchors.top: topDragRect.bottom
                anchors.topMargin: 8
                anchors.left: parent.left
                anchors.leftMargin: 1
                anchors.right: parent.right
                spacing: 2

                // ~~~ VideoPlayerNormal ~~~
                Oran7SettingItem{
                    id: videoPlayerSetting
                    index: 0
                    text:qsTranslate("Oran7Ui", "视频播放")
                    fontBold:true
                    gradientMaskEnabled: true

                    enableMouseArea: true
                    property bool expand:false
                    onRightClicked: expand = !expand
                    onLeftClicked: expand = !expand

                    enableHoverHandler: true
                }
                Oran7ExpandItem{
                    expand: videoPlayerSetting.expand
                    Column{
                        // --- OpenVideoInfo ---
                        Oran7SettingItem {
                            text: qsTranslate("Oran7Ui", "显示视频信息")
                            Oran7SwitchToggleItem {
                                checked: Oran7MainUiSetting.openVideoInfo
                                onSwitchToggleChanged: function (checked) {
                                    Oran7MainUiSetting.openVideoInfo = checked
                                }
                            }
                        }
                        // --- ScaleMode ---
                        Oran7SettingItem {
                            text: qsTranslate("Oran7Ui", "缩放模式：%1").arg(
                                checked ? qsTranslate("Oran7Ui", "填充") : qsTranslate("Oran7Ui", "适应"))
                            readonly property bool checked: Oran7Theme.Oran7VideoPlayer.ScaleMode === "Fill"
                            Oran7SwitchToggleItem {
                                checked: parent.checked
                                onSwitchToggleChanged: function (checked) {
                                    Oran7Theme.saveComponentToken("Oran7VideoPlayer","ScaleMode",checked  ? "Fill" : "Fit")
                                }
                            }
                        }
                    }
                }

                // ~~~ Danmaku ~~~
                Oran7SettingItem {
                    id: danmakuSetting
                    objectName: "danmakuSettingsGroup"
                    index: 1
                    text: qsTranslate("Oran7Ui", "弹幕设置")
                    fontBold: true
                    gradientMaskEnabled: true

                    enableMouseArea: true
                    property bool expand: false
                    onRightClicked: expand = !expand
                    onLeftClicked: expand = !expand

                    enableHoverHandler: true
                }
                Oran7ExpandItem {
                    expand: danmakuSetting.expand
                    Column {
                        Oran7NumSettingGroup {
                            objectName: "danmakuOpacityGroup"
                            title: qsTranslate("Oran7Ui", "字体透明度")
                            value: Oran7Theme.Oran7VideoPlayer.DanmakuOpacity !== undefined
                                   ? Oran7Theme.Oran7VideoPlayer.DanmakuOpacity : 0.95
                            sliderValueFrom: 0.2
                            sliderValueTo: 1.0
                            stepSize: 0.05
                            valueDecimals: 2
                            onMoved: function (value) {
                                Oran7Theme.saveComponentToken("Oran7VideoPlayer", "DanmakuOpacity", value)
                            }
                            onCommitted: function (value) {
                                Oran7Theme.saveComponentToken("Oran7VideoPlayer", "DanmakuOpacity", value)
                            }
                        }
                        Oran7OptionSettingGroup {
                            objectName: "danmakuDensityGroup"
                            title: qsTranslate("Oran7Ui", "弹幕密度")
                            options: [
                                { label: "25%", enabled: true },
                                { label: "50%", enabled: true },
                                { label: "75%", enabled: true },
                                { label: "100%", enabled: true }
                            ]
                            currentIndex: {
                                const density = Oran7Theme.Oran7VideoPlayer.DanmakuDensity !== undefined
                                                ? Oran7Theme.Oran7VideoPlayer.DanmakuDensity : 1.0
                                return density <= 0.25 ? 0
                                     : density <= 0.5 ? 1
                                     : density <= 0.75 ? 2 : 3
                            }
                            onOptionSelected: function (index) {
                                const values = [0.25, 0.5, 0.75, 1.0]
                                Oran7Theme.saveComponentToken("Oran7VideoPlayer", "DanmakuDensity", values[index])
                            }
                        }
                        Oran7OptionSettingGroup {
                            objectName: "danmakuHeightGroup"
                            title: qsTranslate("Oran7Ui", "高度覆盖")
                            options: [
                                { label: "1", enabled: true },
                                { label: "1/2", enabled: true },
                                { label: "1/3", enabled: true },
                                { label: "2/3", enabled: true }
                            ]
                            currentIndex: {
                                const ratio = Oran7Theme.Oran7VideoPlayer.DanmakuHeightRatio !== undefined
                                              ? Oran7Theme.Oran7VideoPlayer.DanmakuHeightRatio : 1.0
                                if (ratio >= 0.99) return 0
                                if (Math.abs(ratio - 0.5) < 0.01) return 1
                                if (Math.abs(ratio - 1 / 3) < 0.01) return 2
                                if (Math.abs(ratio - 2 / 3) < 0.01) return 3
                                return 0
                            }
                            onOptionSelected: function (index) {
                                const values = [1.0, 0.5, 1 / 3, 2 / 3]
                                Oran7Theme.saveComponentToken("Oran7VideoPlayer", "DanmakuHeightRatio", values[index])
                            }
                        }
                        Oran7NumSettingGroup {
                            objectName: "danmakuFontSizeGroup"
                            title: qsTranslate("Oran7Ui", "字体大小 (px)")
                            value: Oran7Theme.Oran7VideoPlayer.DanmakuFontSize !== undefined
                                   ? Oran7Theme.Oran7VideoPlayer.DanmakuFontSize : 26
                            sliderValueFrom: 12
                            sliderValueTo: 48
                            stepSize: 1
                            valueDecimals: 0
                            onMoved: function (value) {
                                Oran7Theme.saveComponentToken("Oran7VideoPlayer", "DanmakuFontSize", Math.round(value))
                            }
                            onCommitted: function (value) {
                                Oran7Theme.saveComponentToken("Oran7VideoPlayer", "DanmakuFontSize", Math.round(value))
                            }
                        }
                    }
                }
            }

            Binding {
                target: root
                property: "savedNormalHeight"
                value: Math.max(contene_column.implicitHeight + topDragRect.height + 50, 200)
                when: root.visible // 只在窗口可见时更新
            }
            //<--- ui content ends here --->
        }
    }

    // 拖动区域
    MouseArea {
        id: dragArea

        anchors.left: parent.left
        anchors.right: parent.right
        y: 16
        height: topDragRect.height

        property point pressPos: Qt.point(0, 0)

        onPressed: function(mouse) {
            root.mouseIsPressed = true
            pressPos = Qt.point(mouse.x, mouse.y)
        }

        onReleased: function(mouse) {
            root.mouseIsPressed = false
            root.savedNormalX = root.x
            root.savedNormalY = root.y
        }

        onPositionChanged: function(mouse) {
            if (!root.mouseIsPressed)
                return

            let delta = Qt.point(mouse.x - pressPos.x, mouse.y - pressPos.y)
            root.x += delta.x
            root.y += delta.y
        }
    }
}
