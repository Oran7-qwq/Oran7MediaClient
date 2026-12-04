import QtQuick
import Qt5Compat.GraphicalEffects
import QtQuick.Controls
import Client 1.0
import "./TopMenuBar"
import "../Basic"
import "../Components/Oran7GlobalComponents"
import "./MainStackView"

import Oran7UI.Impl
import BilibiliAuth 1.0

Rectangle {
    id: root
    clip: false
    property bool renderingActive: true

    readonly property bool initialPageReady: mainStackView.currentItem !== null
        && mainStackView.currentItem.width > 0 && mainStackView.currentItem.height > 0

    property int topBarHeight: Oran7Theme.Oran7MainGUI.topBarDefaultHeight
    // 主窗口显式传入展开状态，页面只上报底部播放栏是否需要显示。
    property bool captionExpanded: true
    property bool captionWidthAnimating: false
    property bool windowButtonsHovered: false
    property real musicBottomInset: 0
    readonly property alias stackViewport: mainStackView
    readonly property string currentStackName: mainStackView.currentStackName
    readonly property var videoPage: currentStackName === "VideoPlayerStack" ? mainStackView.currentItem : null
    readonly property real videoControlsOpacity: videoPage ? videoPage.windowControlsOpacity : 1
    readonly property real networkLatencyOpacity: videoPage ? videoPage.networkLatencyOpacity : 1
    function wakeVideoControls() {
        if (videoPage && videoPage.isActive && videoPage.playbackView) videoPage.wakeControls()
    }
    readonly property bool musicTerminalActive: currentStackName === "MusicTerminalStack"
    readonly property bool musicPageActive: musicTerminalActive || currentStackName === "IntegratedMusicStack"
    readonly property bool recommendationQueueOpen: recommendationDrawer.opened
    readonly property bool recommendationQueueVisible: recommendationDrawer.visible
    property Item recommendationOverlayHost: null
    property real recommendationOverlayZ: 1

    function toggleRecommendationQueue() {
        recommendationDrawer.toggle()
    }

    function navigateTo(stackName) {
        return mainStackView.navigateTo(stackName)
    }
    // 导航项悬停/空闲时提前孵化重页面，避免首次点击才创建整棵播放列表。
    function preloadStack(stackName) {
        return mainStackView.preloadStack(stackName)
    }

    //===================background 动态渐变效果 - 在启用============
    // 创建渐变层
    LinearGradient {
        id: gradientLayer

        visible: false

        anchors.fill: parent
        start: Qt.point(0, 0)
        end: Qt.point(width, height)
        property color begainColor: gradientLayer.colorItems[gradientLayer.currentColorIndex].begainColorValue
        property color middleColor: gradientLayer.colorItems[gradientLayer.currentColorIndex].middleColorValue
        property color endColor: gradientLayer.colorItems[gradientLayer.currentColorIndex].endColorValue
        property int currentColorIndex: 7
        onCurrentColorIndexChanged: {
            gradientLayerColorAnimationTImer.start();
        }
        property var colorItems: [
            {
                begainColorValue: "#96fbc4",
                middleColorValue: "#7ed321",
                endColorValue: "#f9f586"
            }//自然绿
            ,
            {
                begainColorValue: "#fa709a",
                middleColorValue: "#fee140",
                endColorValue: "#ff9a8b"
            }//焦糖奶茶
            ,
            {
                begainColorValue: "#fd63a3",
                middleColorValue: "#fe9800",
                endColorValue: "#ffb74d"
            }//夕阳橙
            ,
            {
                begainColorValue: "#ff6b6b",
                middleColorValue: "#ff4757",
                endColorValue: "#ee5a52"
            }//热情红
            ,
            {
                begainColorValue: "#f093fb",
                middleColorValue: "#f5576c",
                endColorValue: "#4facfe"
            }//霓虹粉
            ,
            {
                begainColorValue: "#0093e9",
                middleColorValue: "#00f2fe",
                endColorValue: "#4facfe"
            }//清新蓝
            ,
            {
                begainColorValue: "#ffcc02",
                middleColorValue: "#f7971e",
                endColorValue: "#ffd200"
            }//金秋黄
            ,
            {
                begainColorValue: "#2d5016",
                middleColorValue: "#a4de6c",
                endColorValue: "#40e0d0"
            }//森林松绿色
        ]
        //动态渐变
        Timer {
            id: gradientLayerColorAnimationTImer
            interval: gradientLayerColorParallelAnimation.transDuration + 1
            repeat: false
            onTriggered: {
                //console.log("gradientLayerColorAnimationTImer be triggered.")
                gradientLayerColorParallelAnimation.start();
            }
        }
        ParallelAnimation {
            id: gradientLayerColorParallelAnimation
            property real transDuration: 1000 //2000ms
            PropertyAnimation {
                property: "begainColor"
                to: gradientLayer.colorItems[gradientLayer.currentColorIndex].begainColorValue
                target: gradientLayer
                duration: gradientLayerColorParallelAnimation.transDuration
            }
            PropertyAnimation {
                property: "middleColor"
                to: gradientLayer.colorItems[gradientLayer.currentColorIndex].middleColorValue
                target: gradientLayer
                duration: gradientLayerColorParallelAnimation.transDuration
            }
            PropertyAnimation {
                property: "endColor"
                to: gradientLayer.colorItems[gradientLayer.currentColorIndex].endColorValue
                target: gradientLayer
                duration: gradientLayerColorParallelAnimation.transDuration
            }
            onFinished: {
                //console.log("gradientLayerColorParallelAnimation finished,index:",gradientLayer.currentColorIndex)
                gradientLayer.currentColorIndex = (gradientLayer.currentColorIndex + 1) % gradientLayer.colorItems.length;
            }
        }

        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: gradientLayer.begainColor
            }
            GradientStop {
                position: 0.5
                color: gradientLayer.middleColor
            }
            GradientStop {
                position: 1.0
                color: gradientLayer.endColor
            }
        }
    }

    property bool start_gradientLayerColorAnimation: false
    onStart_gradientLayerColorAnimationChanged: {
        if (root.start_gradientLayerColorAnimation === false) {
            gradientLayerColorAnimationTImer.stop();
        } else {
            gradientLayerColorAnimationTImer.start();
        }
    }

    //========================Ui ---->顶部=====================//
    Rectangle {
        id: topBarRect
        // 折叠导航时，服务页签仍放在原生窗口按钮和标题栏拖动区下方。
        height: root.musicTerminalActive ? Math.max(root.topBarHeight, Oran7Theme.Oran7MainGUI.topBarDefaultHeight)
                                         : root.topBarHeight
        property bool haideUI: false
        // height:0
        Behavior on height {
            NumberAnimation {
                id: topBarHeightAnimation
                duration: 300
                easing.type: Easing.OutCubic
            }
        }
        clip: true

        anchors.left: parent.left
        anchors.right: parent.right

        color: "transparent"


        // ---- 暂停维护 2026/5/4 ---
        // TopRightBar {
        //     id: rightTopMenuItem
        //     visible: !topBarRect.haideUI
        //     anchors.top: parent.top
        //     anchors.right: parent.right
        //     height: 70
        //     width: 390
        // }

        // TopMiddleMenuBar {
        //     id: middleTopMenuItem
        //     visible: !topBarRect.haideUI
        //     anchors.top: parent.top
        //     anchors.right: rightTopMenuItem.left
        //     height: 70
        // }

        // TopLeftBar {
        //     id: leftTopMenuItem
        //     visible: !topBarRect.haideUI
        //     anchors.top: parent.top
        //     anchors.topMargin: -5
        //     anchors.left: parent.left
        //     height: 70
        // }
        // -----------------------------
    }

    // ---- 暂停维护 2026/5/4 ---
    // LoginPopup {
    //     id: loginPopup
    //     width: 380
    //     height: 520
    //     anchors.centerIn: parent
    // }
    // MainLoginPopup {
    //     id: mainLoginPopup
    //     width: loginPopup.width
    //     height: loginPopup.height
    //     anchors.centerIn: parent
    // }
    // -----------------------------

    // B站扫码登录弹窗
    BilibiliLoginPopup {
        id: bilibiliLoginPopup
        width: 380
        height: 480
        anchors.centerIn: parent
    }

    //=============  MainStackView  ===============
    MainStackView {
        id: mainStackView
        renderingActive: root.renderingActive
        viewportTransitionRunning: root.captionWidthAnimating || topBarHeightAnimation.running
            || root.Window.window?.interactiveResizing === true
        anchors.top: topBarRect.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.captionExpanded ? 7 : 0
        clip: true

        preloadStacks: ["MusicTerminalStack", "IntegratedMusicStack", "ScreenCaptureStack"]
        pageInitialProperties: ({
            VideoPlayerStack: {
                windowButtonsHovered: Qt.binding(function() { return root.windowButtonsHovered })
            },
            MusicTerminalStack: {
                bottomOverlayInset: Qt.binding(function() { return root.musicBottomInset }),
                qqAccountSession: Client.qqMusic,
                qqMusicService: Client.qqMusicService,
                qqLikedModel: Client.tracks.qqLiked,
                qqSearchModel: Client.tracks.qqSearch
            },
            IntegratedMusicStack: {
                bottomOverlayInset: Qt.binding(function() { return root.musicBottomInset })
            }
        })
    }

    Oran7RecommendationDrawer {
        id: recommendationDrawer
        anchors.top: mainStackView.top
        anchors.bottom: mainStackView.bottom
        anchors.right: parent.right
        width: Math.min(440, parent.width)
        z: 1
        overlayHost: root.recommendationOverlayHost
        overlayZ: root.recommendationOverlayZ
        available: root.musicPageActive
        bottomOverlayInset: root.musicBottomInset
    }

    Connections {
        target: BasicConfig
        function onOpenNeteaseLoginPopup() {
            mainStackView.navigateTo("MusicTerminalStack", terminal => terminal.openNeteaseLogin())
        }
    }
}
