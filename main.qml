import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Shapes 1.10
import Qt5Compat.GraphicalEffects
import QtMultimedia

import "./src/qml/LeftPage"
import "./src/qml/RightPage"
import "./src/qml/BottomPage"
import "./src/qml/Basic"
import "./src/qml/Components/Oran7GlobalComponents"
import "./src/qml/Settings/SettingWindows"

import Client 1.0
import D3D11VideoItem 1.0
import Oran7NetEaseAuth 1.0
import Oran7Network 1.0
import Oran7UI.Impl 1.0
import Oran7Async 1.0

ApplicationWindow {
    id: mainWindow
    objectName: "__Oran7Window__"
    width: 990
    height: 564
    visible: !startupManaged
    color: "transparent"
    title: "Oran7MediaClient"
    minimumWidth: 990
    minimumHeight: 564

    readonly property var preferences: typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences : null
    readonly property bool interactiveResizing: __windowAgent.interactiveResizing

    Oran7HdrWindowOutput { window: mainWindow }

    readonly property bool startupManaged: typeof Oran7Startup !== "undefined" && Oran7Startup !== null
    readonly property bool startupReleased: !startupManaged || Oran7Startup.finished
    readonly property bool startupContentReady: rightRectangle.initialPageReady
    readonly property bool startupBackgroundReady: mainWindowBackground.ready
    readonly property bool startupPageReady: startupContentReady
        && startupBackgroundReady && width > 0 && height > 0
    readonly property alias normalWindowGeometry: windowGeometry.normalGeometry
    function prepareStartupGeometry() { windowGeometry.initialize() }
    function captureNormalGeometry() { windowGeometry.capture() }

    // 独立顶层窗口不在启动时常驻：需要显示时才创建，隐藏 1.5 秒后销毁 QQuickWindow。
    // QSG_RENDER_LOOP=basic 下隐藏本身不会释放 QRhi/D3D11 设备，销毁窗口对象才会。
    Oran7LazyWindowHost {
        id: audioVisualizerHost
        wanted: mainWindow.startupReleased && Client.visualizer.showing
        windowComponent: Component {
            Oran7AudioVisualizerWindow { visualizer: Client.visualizer }
        }
    }
    Oran7LazyWindowHost {
        id: lyricsFloatingHost
        wanted: mainWindow.startupReleased
            && Oran7Theme.Oran7MusicLyricsIsland.floatingEnabled === true
        windowComponent: Component {
            Oran7LyricsFloatingWindow {
                displayAllowed: mainWindow.startupReleased
                lyricsHeight: Oran7Theme.Oran7MusicLyricsIsland.floatingLyricsHeight ?? 52
            }
        }
    }
    // 悬浮歌词窗口按需创建后可能不存在，切换入口不能依赖窗口实例。
    function toggleFloatingLyrics() {
        const current = Oran7Theme.Oran7MusicLyricsIsland.floatingEnabled === true
        Oran7Theme.saveComponentToken("Oran7MusicLyricsIsland", "floatingEnabled", !current)
    }
    Oran7WindowGeometryState {
        id: windowGeometry
        targetWindow: mainWindow
        active: mainWindow.startupReleased
    }
    property bool backgroundStyleInitialized: false
    property bool backgroundNativeReady: false
    property bool backgroundDwmApplied: false
    readonly property bool backgroundDwmRequested: Oran7Theme.Oran7MainGUI.DWMBlurEffectEnabled === true
    // 直接观察开关值，不依赖主题大写分组信号的 Connections 名称匹配。
    onBackgroundDwmRequestedChanged: applyBackgroundWindowStyle()
    function applyBackgroundWindowStyle() {
        if (!backgroundStyleInitialized) return
        backgroundNativeReady = false
        var requested = backgroundDwmRequested
        var applied = __windowAgent.setWindowAttribute("dwm-blur", requested)
        backgroundDwmApplied = requested && applied
        backgroundNativeReady = true
    }

    property alias __Oran7WindowBackGround__: mainWindowBackground

    // 主窗口关闭 = 整体退出：桌面歌词悬浮窗是独立的顶层窗口（transientParent=null），
    // 主窗口关了它仍可见，会让 quitOnLastWindowClosed 失效 → 进程/控制台卡住不退出。
    onClosing: { captureNormalGeometry(); Qt.quit() }
    // 拖拽和缩放窗口持续播放、实时更新几何；窗口位置仍由 windowGeometry 防抖保存。
    Component.onCompleted: {
        if (!startupManaged) prepareStartupGeometry()

        // 设置全局mainWindow引用
        BasicConfig.mainWindow = mainWindow;
        Client.visualizer.setHostWindow(mainWindow)

        // 共享主窗口背景渲染源（视频/静态图一体），供开发者头像窗口、歌词窗口复用同一份背景
        BasicConfig.backgroundVideoSource = mainWindowBackground;

        // 启动后静默预拉取云端"我喜欢的音乐"歌单（登录态），让 BottomPage 小心心能正确显示喜欢状态。
        // Qt.callLater 延迟到 NcmSession.load()（Config 加载）之后执行；统一走 Oran7AsyncManager。
        Qt.callLater(function() {
            if (NcmSession.isLoggedIn)
                BasicConfig.fetchNeteaseLikedSongs();
        });
    }

    // 最终背景在启动遮罩内准备，真实首帧/图片终态是交接条件。
    Oran7MainWindowBackground {
        id: mainWindowBackground
        width: mainWindow.width; height: mainWindow.height
        mode: Oran7Theme.Oran7MainGUI.backgroundMode
        dwmEnabled: mainWindow.backgroundDwmApplied
        nativeReady: mainWindow.backgroundNativeReady
        // 启动阶段保留裁切余量，交接完成后才开始响应鼠标，避免交接时改变取景。
        parallaxMotionAllowed: mainWindow.startupReleased
        // 背景视差独立采样全局光标，播放栏持有手势时也要同步挂起。
        parallaxSuspended: bottomPage.coverMoving || bottomPage.dockPointerCaptured || bottomRectangle.dragging
        parallaxEnabled: Oran7Theme.Oran7MainGUI.backgroundParallaxEnabled === true
        parallaxPadding: Number(Oran7Theme.Oran7MainGUI.backgroundParallaxAmplitude)
        prepareActive: !mainWindow.startupManaged || Oran7Startup.preparingMain
        // 启动仍允许隐藏预热；正常运行后隐藏/最小化不再后台解码视频背景。
        playbackAllowed: !mainWindow.startupReleased || (mainWindow.visible && mainWindow.visibility !== Window.Minimized)
        baseColor: Oran7Theme.isDark ? "#171a22" : "#e9ebef"
        videoUrl: filehepler.fileExists("file:///" + Oran7Theme.Oran7MainGUI.backgroundVideo)
            ? "file:///" + Oran7Theme.Oran7MainGUI.backgroundVideo : "qrc:/image/background.mp4"
        imageUrl: filehepler.fileExists("file:///" + Oran7Theme.Oran7MainGUI.backgroundImage)
            ? "file:///" + Oran7Theme.Oran7MainGUI.backgroundImage : "qrc:/image/default_background.jpg"
        imageWidth: Math.min(Screen.width * Screen.devicePixelRatio, 1920)
        imageHeight: Math.min(Screen.height * Screen.devicePixelRatio, 1080)
    }

    // 设置background属性引用mainWindowBackground
    background: mainWindowBackground

    // --- MainWoindow functions ---
    function restoreFocus() {// 恢复主窗口焦点
        mainWindow.requestActivate();//native-api
    }

    // --- MainWindow 性能监测：固定贴在窗口最小化/最大化/关闭按钮左侧，顶部边距 4px ---
    readonly property real statusBadgeRightMargin: __captionBar.windowButtonsWidth + 14

    Text {
        id: netLatencyText
        opacity: rightRectangle.networkLatencyOpacity
        visible: opacity > 0
        anchors.top: parent.top
        anchors.topMargin: 4
        anchors.right: parent.right
        anchors.rightMargin: mainWindow.statusBadgeRightMargin
        z: 99
        color: !Oran7NetworkMonitor.online ? "#c42b1c"
              : (Oran7NetworkMonitor.latencyMs < 180 ? "#2ea44f" : "#e6a23c")
        font.pixelSize: 12
        font.bold: false
        // 由 Oran7NetworkMonitor.latencyMsChanged / onlineChanged 驱动绑定刷新
        text: Oran7NetworkMonitor.online
              ? ("NET: " + (Oran7NetworkMonitor.latencyMs < 0 ? "--" : Oran7NetworkMonitor.latencyMs) + "ms")
              : qsTranslate("Oran7Ui", "无网络")
    }

    Text {
        id: fpsText
        opacity: rightRectangle.videoControlsOpacity
        visible: opacity > 0
        anchors.top: parent.top
        anchors.topMargin: 4
        anchors.right: netLatencyText.visible ? netLatencyText.left : parent.right
        anchors.rightMargin: netLatencyText.visible ? 10 : mainWindow.statusBadgeRightMargin
        z: 99
        color: "#74ccd6"
        font.pixelSize: 12

        text: frameRate.hasSample ? "FPS: " + frameRate.framesPerSecond.toFixed(0) : "FPS: --"
        Oran7FrameRateMonitor {
            id: frameRate
            targetWindow: mainWindow
            enabled: mainWindow.startupReleased
        }
    }

    // --- 网易云 Cookie 失效自动重登（网络监测器触发） ---
    Connections {
        target: Oran7NetworkMonitor
        function onCookieExpired() {
            if (!NcmSession.isLoggedIn)
                return;   // 已处于未登录态，无需重复处理
            console.log("Oran7NetworkMonitor: 网易云 Cookie 已失效，自动退出登录并引导重新登录");
            NcmSession.logout();
            BasicConfig.openNeteaseLoginPopup();
        }
    }

    Oran7WindowAgent{
        id:__windowAgent
        Component.onCompleted: {
            mainWindow.backgroundStyleInitialized = true
            mainWindow.applyBackgroundWindowStyle()
        }
    }

    Oran7CaptionBar{
        id: __captionBar
        z: 65535
        width: parent.width
        height: Oran7Theme.Oran7MainGUI.topBarDefaultHeight
        anchors.top: parent.top
        targetWindow: mainWindow
        windowAgent:__windowAgent
        showWinTitle:false
        showWinIcon:false
        windowButtonsOpacity: rightRectangle.videoControlsOpacity
        onWindowButtonsHoveredChanged: rightRectangle.wakeVideoControls()
    }

    //====================== <Main ui> ========================//
    // --- MainUi Rectangle Container ---
    Rectangle {
        id: mainRectangle
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        radius: 20
        color: "transparent"
        clip: false
        //窗体拖拽功能
        MouseArea {
            id: mainRectangleMouseArea
            anchors.fill: parent
            propagateComposedEvents: true

            property point clickPos: Qt.point(0, 0)
            property bool mouseIsPressed: false

            // 检查是否在右上角的原生控制按钮区域
            function isInControlButtonArea(x, y) {
                var controlButtonWidth = 140; // Row的宽度
                var controlButtonHeight = 36;  // Row的高度
                var margin = 12;             // 边距
                var windowWidth = mainRectangle.width;
                return (x >= windowWidth - controlButtonWidth - margin && y <= controlButtonHeight + margin);
            }

            onPressed: mouse => {
                // 如果在控制按钮区域，不处理拖拽
                if (isInControlButtonArea(mouse.x, mouse.y)) {
                    return;
                }

                clickPos = Qt.point(mouse.x, mouse.y);
                // 调整拖拽区域高度，为原生控制按钮留出空间
                if (clickPos.y > 50)
                    return;
                mainRectangleMouseArea.mouseIsPressed = true;
            // oran7IconRectangle.layer.enabled = false
            //leftRectangle.blurEnabled=false
            }
            onReleased: {
                mainRectangleMouseArea.mouseIsPressed = false;
            }

            onPositionChanged: mouse => {
                mouse.accepted = false;
                //<---Discard 使用Windows原生窗体drag
                // if(mainRectangleMouseArea.mouseIsPressed === false)return;
                // if(mouse.y >= 80)return;
                // let delta = Qt.point(mouse.x-clickPos.x,mouse.y-clickPos.y)
                // mainWindow.x+=delta.x
                // mainWindow.y+=delta.y
            }

            onClicked: {
                BasicConfig.clickedOutside();
            }
        }

        // -- 主体右部 --
        RightPage {
            id: rightRectangle
            renderingActive: !bottomPage.coverOccludesMain
            captionExpanded: openCaptionBtn.openIngState
            captionWidthAnimating: leftRectangle.animating
            windowButtonsHovered: __captionBar.windowButtonsHovered

            musicBottomInset: bottomRectangle.dockHeight + 2 * bottomRectangle.dockMargin

            anchors.left: parent.left
            anchors.leftMargin: leftRectangle.extent
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            //anchors.bottomMargin: openCaptionBtn.openIngState ? 7 : 0
            anchors.right: parent.right

            property bool isTransparent: true
            color: isTransparent ? "transparent" : "#f8c7c7"

            topBarHeight: openCaptionBtn.openIngState ? Oran7Theme.Oran7MainGUI.topBarDefaultHeight : 0
        }

        // 封面阵列完全覆盖主界面后，仅保留其业务与缓存；关闭动画开始前立即恢复绘制。
        Oran7RenderOcclusion { target: rightRectangle; occluded: bottomPage.coverOccludesMain }
        Oran7RenderOcclusion { target: leftRectangle; occluded: bottomPage.coverOccludesMain }
        Oran7RenderOcclusion { target: mainWindowBackground; occluded: bottomPage.coverOccludesMain }
        Oran7RenderOcclusion { target: oran7IconAreaItem; occluded: bottomPage.coverOccludesMain }
        Oran7RenderOcclusion { target: openCaptionBtn; occluded: bottomPage.coverOccludesMain }

        // Oran7LyricsIsland {
        //     id: lyricsIsland
        //     anchors.top: parent.top
        //     anchors.topMargin: 14
        //     anchors.horizontalCenter: rightRectangle.horizontalCenter
        //     islandVisible: false
        //     lyricGradientColorIndex: 12

        //     // 点击底部播放栏的“灵动岛”按钮切换显示/隐藏
        //     Connections
        //     {
        //         target: bottomPage
        //         function onIslandClicked() {
        //             lyricsIsland.toggle()
        //         }
        //     }
        // }

        // ====== 桌面歌词悬浮窗（独立于主窗口） ======
        // 窗口由 mainWindow.lyricsFloatingHost 按需创建/销毁；这里只转发底部入口。
        Connections {
            target: bottomPage
            function onFloatingLyricsClicked() {
                mainWindow.toggleFloatingLyrics()
            }
        }

        // 与歌词窗口、底部播放栏共用宿主，打开和收起期间层级一致。
        Oran7RecommendationDrawer {
            id: recommendationDrawer
            anchors.right: parent.right
            y: rightRectangle.y + rightRectangle.stackViewport.y
            width: Math.min(440, rightRectangle.width)
            height: rightRectangle.stackViewport.height
            z: bottomPage.lyricsOverlayZ + 1
            available: rightRectangle.musicPageActive
            bottomOverlayInset: rightRectangle.musicBottomInset
        }

        // -- 主体底部 --
        Oran7BlurCard{
            id:bottomRectangle
            objectName: "musicBottomBar"

            readonly property Item stackViewport: rightRectangle.stackViewport
            readonly property real dockMargin: 12
            readonly property real dockHeight: 80
            readonly property bool lyricsDockArea: bottomPage.lyricsOverlayVisible
            // 范围切换共用一个进度，宽度动画期间 x 直接跟随实际宽度计算。
            property real dockAreaProgress: lyricsDockArea ? 1 : 0
            Behavior on dockAreaProgress {
                enabled: mainWindow.startupReleased && !bottomRectangle.dragging
                NumberAnimation { duration: 400; easing.type: Easing.InOutCubic }
            }
            readonly property real laneLeft: (1 - dockAreaProgress)
                * (rightRectangle.x + stackViewport.x) + dockMargin
            readonly property real availableWidth: Math.max(0,
                stackViewport.width + (mainRectangle.width - stackViewport.width) * dockAreaProgress - 2 * dockMargin)
            readonly property real laneBottom: rightRectangle.y + stackViewport.y + stackViewport.height
            readonly property real expandedWidth: Math.min(880, Math.max(0, availableWidth - 32))
            readonly property real travelWidth: Math.max(0, availableWidth - width)
            // 拖拽动画使用比例，配置只保存左、中、右的编号。
            property real dockPosition: (mainWindow.preferences?.musicBottomDock ?? 1) / 2
            property bool dragging: false
            property real dragPointerX: 0
            property real dragGrabFraction: 0
            x: laneLeft + (dragging
                ? Math.max(0, Math.min(travelWidth, dragPointerX - laneLeft - width * dragGrabFraction))
                : travelWidth * dockPosition)
            y: laneBottom - dockMargin - height

            NumberAnimation {
                id: snapBottomBar
                target: bottomRectangle
                property: "dockPosition"
                duration: 500
                easing.type: Easing.OutCubic
            }

            function startDockDrag(sceneX) {
                snapBottomBar.stop()
                moveDockDrag(sceneX)
                dragGrabFraction = width > 0 ? Math.max(0, Math.min(1, (dragPointerX - x) / width)) : 0.5
                dragging = true
            }

            function moveDockDrag(sceneX) {
                dragPointerX = parent.mapFromItem(null, sceneX, 0).x
            }

            function finishDockDrag() {
                if (!dragging) return
                if (travelWidth > 0)
                    dockPosition = (x - laneLeft) / travelWidth
                dragging = false
                const dock = Math.round(dockPosition * 2)
                const preferences = mainWindow.preferences
                const savedDock = preferences && !preferences.selectMusicBottomDock(dock)
                    ? preferences.musicBottomDock : dock
                snapBottomBar.to = savedDock / 2
                snapBottomBar.start()
            }

            property bool expanded: false
            readonly property bool musicPageActive: rightRectangle.musicPageActive
            readonly property bool keepExpanded: musicPageActive
                && (bottomPage.pinned || bottomHover.hovered || bottomPage.interacting || bottomPage.dockPressed || dragging)
            onMusicPageActiveChanged: {
                if (!musicPageActive) {
                    collapseBottomBar.stop()
                    expanded = false
                }
            }
            onKeepExpandedChanged: {
                if (keepExpanded) {
                    collapseBottomBar.stop()
                    expanded = true
                } else if (musicPageActive && expanded) {
                    collapseBottomBar.restart()
                }
            }
            HoverHandler { id: bottomHover }
            Timer {
                id: collapseBottomBar
                interval: 1000
                onTriggered: if (!bottomRectangle.keepExpanded) bottomRectangle.expanded = false
            }

            readonly property bool compact: !expanded || !musicPageActive
            width: compact ? Math.min(bottomPage.compactWidth, expandedWidth) : expandedWidth
            Behavior on width {
                NumberAnimation { duration: 500; easing.type: Easing.OutCubic }
            }

            borderRadius: height / 2
            borderWidth: Oran7Theme.Oran7MusicPlayControls.blurBorderWidth ?? 0
            showTopHighlight: false

            ShaderEffect {
                // 阴影仅绘制在胶囊外侧，让内部透明区域透出下方页面。
                parent: bottomRectangle
                anchors.fill: parent
                anchors.margins: -shadowPadding
                z: -1
                readonly property real shadowPadding: 16
                readonly property size panelSize: Qt.size(bottomRectangle.width, bottomRectangle.height)
                fragmentShader: "qrc:/shaders/musicBarShadow.frag.qsb"
            }

            // 底部播放条上方的天气氛围层（支持雪天/雨天/樱花/枫叶/关闭，后台线程异步预编译 DXBC）
            Oran7BottomSnowOverlay {
                parent: bottomRectangle
                z: 2
                shaderClient: Client
                prewarmReady: mainWindow.startupReleased
                active: bottomRectangle.musicPageActive && bottomRectangle.visible
                weatherMode: Oran7Theme.Oran7MusicPlayControls.weatherEffect ?? "snow"
            }

            Behavior on height {
                enabled: true
                NumberAnimation {
                    duration: 500
                    easing.type: Easing.OutCubic
                }
            }
            z: recommendationDrawer.z + 1

            //initilization
            height: rightRectangle.musicPageActive ? dockHeight : 0
            visible: height > 0
            themeColor: Qt.alpha(Oran7Theme.Oran7MusicPlayControls.backgroundColor ?? "#ffffff",
                                 Oran7Theme.Oran7MusicPlayControls.backgroundOpacity ?? 0.02)
            showBackdropWithoutBlur: true
            blurSource: mainWindowBackground
            blurEnabled: Oran7Theme.Oran7MusicPlayControls.blurEffectEnabled
            saturation:Oran7Theme.Oran7MusicPlayControls.saturation
            brightness:Oran7Theme.Oran7MusicPlayControls.brightness
            contrast:Oran7Theme.Oran7MusicPlayControls.contrast

            readonly property real visibleOpacity: rightRectangle.musicPageActive ? 1.0 : 0.0

            BottomPage {
                id: bottomPage
                preferences: mainWindow.preferences
                prewarmReady: mainWindow.startupReleased
                lyricsOverlayHost: mainRectangle
                lyricsWindowMinimizeButton: __captionBar.minimizeButtonItem
                anchors.fill: parent
                //initilization
                visible: bottomRectangle.visible
                visibleOpacity: bottomRectangle.visibleOpacity
                // 控件随当前宽度切换，收起时保留到宽度不足为止。
                expanded: rightRectangle.musicPageActive
                expandedWidth: bottomRectangle.expandedWidth
                islandOpen:Oran7Theme.Oran7MusicLyricsIsland.floatingEnabled
                recommendationQueueOpen: recommendationDrawer.opened
                onRecommendationQueueClicked: recommendationDrawer.toggle()
                onDockDragStarted: sceneX => bottomRectangle.startDockDrag(sceneX)
                onDockDragMoved: sceneX => bottomRectangle.moveDockDrag(sceneX)
                onDockDragEnded: bottomRectangle.finishDockDrag()
                onIslandClicked: toggleFloatingLyrics();
            }
        }

        // -- 主体左部 --
        Item {
            id: leftRectangle
            objectName: "mainSidebarViewport"
            property alias simpleMode: leftPage.simpleMode
            readonly property bool openIngState: openCaptionBtn.openIngState
            readonly property real gap: 7
            readonly property real panelWidth: simpleMode ? leftPage.simpleModeWidth : leftPage.defaultWidth
            readonly property bool animating: sidebarAnimation.running
            // 只动画可见宽度；侧栏的布局、磨砂源和遮罩保持最终尺寸。
            property real extent: openIngState ? panelWidth + 2 * gap : 0
            width: Math.min(panelWidth, Math.max(0, extent - 2 * gap))
            visible: width > 0
            clip: width < panelWidth

            Behavior on extent {
                NumberAnimation {
                    id: sidebarAnimation
                    duration: 200
                    easing.type: Easing.OutCubic
                }
            }

            anchors.top: parent.top
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: gap

            Oran7BlurCard {
                objectName: "mainSidebarSurface"
                width: leftRectangle.panelWidth
                height: leftRectangle.height
                renderingActive: !bottomPage.coverOccludesMain
                blurSource: mainWindowBackground
                blurEnabled: Oran7Theme.Oran7CaptionBar.blurEffectEnabled
                borderRadius: 17
                borderWidth: 1
                themeColor: "#04FFFFFF"

                saturation: Oran7Theme.Oran7CaptionBar.saturation
                brightness: Oran7Theme.Oran7CaptionBar.brightness
                contrast: Oran7Theme.Oran7CaptionBar.contrast
                LeftPage {
                    id: leftPage
                    simpleMode: Oran7Theme.Oran7CaptionBar.isSimpleMode
                    activeStackName: rightRectangle.currentStackName
                    onStackRequested: function(stackName) { rightRectangle.navigateTo(stackName) }
                    onStackHovered: function(stackName) { rightRectangle.preloadStack(stackName) }
                    anchors.fill: parent
                    enabled: leftRectangle.openIngState
                    color: "transparent"
                }
            }
        }
        // -- 左部导航栏->打开关闭button --
        Item {
            id: openCaptionBtn
            objectName: "mainSidebarToggle"

            readonly property int iconSize: Oran7Theme.Oran7MainGUI.topBarDefaultHeight
            readonly property Item shownIcon: !openIngState && closedCaptionIcon.status === Image.Ready
                ? closedCaptionIcon : openedCaptionIcon
            width: shownIcon.implicitWidth || iconSize
            height: shownIcon.implicitHeight || iconSize
            x: Math.max(0, leftRectangle.extent - leftRectangle.gap)
            y: Math.min(leftRectangle.extent, leftRectangle.gap) + iconSize * 0.1
            z: leftRectangle.z + 1

            property bool openIngState: true

            // 两种状态的图片在打开窗口后各解码一次，点击只切换显示。
            Image {
                id: openedCaptionIcon
                source: "qrc:/image/sitQiubi.png"
                sourceSize: Qt.size(openCaptionBtn.iconSize, openCaptionBtn.iconSize)
                asynchronous: true
                mipmap: true
                visible: openCaptionBtn.shownIcon === openedCaptionIcon
            }
            Image {
                id: closedCaptionIcon
                source: "qrc:/image/hideQiubi.png"
                sourceSize: Qt.size(openCaptionBtn.iconSize, openCaptionBtn.iconSize)
                asynchronous: true
                mipmap: true
                visible: openCaptionBtn.shownIcon === closedCaptionIcon
            }

            Connections {
                target: BasicConfig
                function onClearAllUi_inVIdeoRenderArea(ok) {
                    if (ok === false)
                        openCaptionBtn.visible = true;
                    else if (openCaptionBtn.openIngState !== true)
                        openCaptionBtn.visible = false;
                }
            }

            MouseArea {
                anchors.fill: parent
                onClicked: openCaptionBtn.openIngState = !openCaptionBtn.openIngState
            }

            Label{
                id:devDescribeLabel
                anchors.left: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: mainWindow.preferences.developerMode
                text: "Oran7MediaClient Dev v0.2"
                color: "white"
                font.pixelSize: 14
                font.bold: true
            }
        }

        // -- 最左上角关于开发者头像icon—Item --
        Item {
            id: oran7IconAreaItem
            width: 40
            height: width
            anchors.left: parent.left
            anchors.leftMargin: leftRectangle.simpleMode ? 22 :12
            anchors.top: parent.top
            anchors.topMargin: 18
            opacity: 1.0
            visible: openCaptionBtn.openIngState
            scale: 1.0

            Behavior on anchors.leftMargin { NumberAnimation { duration: 150 } }
            Rectangle {
                id: oran7IconRectangle
                anchors.fill: parent
                color: "transparent"

                // 使用layer.enabled和DropShadow组合
                layer.enabled: true
                layer.effect: DropShadow {
                    id: oran7IconRectangleDropShadow
                    anchors.fill: oran7IconRectangle
                    z: oran7IconRectangle.z
                    source: oran7IconRectangle
                    color: "transparent"
                    samples: 60
                    spread: 0.3
                    radius: oran7IconRectangle.width / 2 + (oran7IconRectangle.width * oran7IconRectangleDropShadow.spread)
                    horizontalOffset: 0
                    verticalOffset: 0
                    SequentialAnimation on color {
                        id: shadowAnimation
                        paused: bottomPage.coverOccludesMain
                        running: BasicConfig.runningInfinitePropertyAnimation
                        loops: Animation.Infinite
                        property real transDuration: 500

                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor("#Preset_Red")
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Volcano"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Orange"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Gold"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Yellow"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Lime"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Green"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Cyan"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Blue"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Geekblue"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Purple"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Magenta"))
                            duration: shadowAnimation.transDuration
                        }
                        PropertyAnimation {
                            to: Oran7ColorGenerator.presetToColor(String("#Preset_Grey"))
                            duration: shadowAnimation.transDuration
                        }
                    }
                }
                Image {
                    id: oran7IconImage
                    anchors.fill: parent
                    source: "qrc:/image/Oran7.png"
                    asynchronous: false  // 拖动时改为同步，避免异步计算导致的卡顿
                    smooth: false  // 拖动时关闭平滑，提高性能
                    mipmap: true
                    antialiasing: true
                }
            }
            MouseArea {
                anchors.fill: parent
                onPressed: parent.scale = 0.95
                onReleased: parent.scale = 1.0
                onCanceled: parent.scale = 1.0
                onClicked: {
                    animatedWindowWarper.open(oran7IconAreaItem);
                }
            }
        }

        //-- AnimatedWindow --
        Oran7AnimatedWindow {
            id: animatedWindowWarper
            buttonColor: "#04FFFFFF"/*"transparent"*/
            fullscreenColor: "#04FFFFFF"/*"transparent"*/
            maxTiltAngle: 30
            animDuration: 500
            //嵌入子项到内部contentArea区域
            //复用主窗口的共享背景源（视频/静态图一体），保证动态背景全局只解码一份
            ShaderEffectSource {
                id: animatedWindowWarperbackgoundImage
                width: mainWindow.width
                height: mainWindow.height
                sourceItem: BasicConfig.backgroundVideoSource
                live: true
            }
            Oran7BlurCard {
                anchors.fill: parent
                blurSource: animatedWindowWarperbackgoundImage
                // 叠加一层淡淡的黑色半透明阴影，提升作者简介区在亮色壁纸上的对比度
                themeColor: "#52080b14"
                saturation:0.0
                brightness:0.0
                contrast:0.8
                Oran7AuthorBriefItem {
                    layer.enabled: true
                    layer.effect: DropShadow {
                        horizontalOffset: 0
                        verticalOffset: 1
                        radius: 4
                        samples: 9
                        color: "#b3000000"
                        transparentBorder: true
                    }
                }
                Rectangle {
                    id:windowContentCloseBtnRectangle
                    anchors.top: parent.top;
                    anchors.left: parent.left
                    anchors.margins: 20
                    width: 40
                    height: width
                    radius:windowContentCloseBtnRectangle.width/2
                    visible: parent.visible;
                    color:"#f8c7c7"
                    layer.enabled: true
                    layer.effect:DropShadow{
                        id:windowContentCloseBtnDropShadow
                        anchors.fill: windowContentCloseBtnRectangle
                        source: windowContentCloseBtnRectangle
                        z:windowContentCloseBtnRectangle.z
                        spread: 0.05
                        samples: 60
                        radius:windowContentCloseBtnRectangle.width / 2 + windowContentCloseBtnRectangle.width*spread
                        horizontalOffset: 0
                        verticalOffset: 0
                        SequentialAnimation on color{
                            id: shadowAnimation_inner
                            running: BasicConfig.runningInfinitePropertyAnimation
                            loops: Animation.Infinite
                            property real transDuration: 500

                            PropertyAnimation { to: "#FFA500"; duration: shadowAnimation_inner.transDuration}
                            PropertyAnimation { to: "#FFFF00"; duration: shadowAnimation_inner.transDuration }
                            PropertyAnimation { to: "#00FF00"; duration: shadowAnimation_inner.transDuration }
                            PropertyAnimation { to: "#00FFFF"; duration: shadowAnimation_inner.transDuration }
                            PropertyAnimation { to: "#0000FF"; duration: shadowAnimation_inner.transDuration }
                            PropertyAnimation { to: "#800080"; duration: shadowAnimation_inner.transDuration }
                            PropertyAnimation { to: "#FF0000"; duration: shadowAnimation_inner.transDuration }
                        }
                    }
                    Image {
                        anchors.fill: parent
                        source: "qrc:/image/Oran7.png"
                        mipmap: true
                        antialiasing: true
                    }
                    MouseArea{
                        anchors.fill: parent
                        onClicked: {
                            if (animatedWindowWarper.isAnimating) return;
                            animatedWindowWarper.isAnimating = true;
                            animatedWindowWarper.state = "iconState";
                        }
                    }
                }
            }
        }

        //<-- MianUi Rectangle Container End -->
    }

    // --- Tools ---
    Oran7FileHelper{
        id:filehepler
    }

    // --- Setting windows ---
    // 设置容器同样按需创建：关闭动画结束后销毁，释放它的 QQuickWindow/D3D11 设备。
    // 打开入口是 callOpenSettingWindow 信号（左栏/关闭按钮）和全局 ESC，窗口不存在时必须由这里转发。
    property bool settingsOpenPending: false
    function requestSettingsWindowOpen() {
        if (!settingsContainerHost.window)
            settingsOpenPending = true
    }
    function openPendingSettingsWindow() {
        if (!settingsContainerHost.window || !settingsOpenPending)
            return
        // 先让容器把 openSettingWin 置 true，再清 pending；否则 wanted 会瞬时变 false。
        settingsContainerHost.window.handle_OpenSettingWin_signal()
        settingsOpenPending = false
    }
    Oran7LazyWindowHost {
        id: settingsContainerHost
        wanted: mainWindow.startupReleased
            && (mainWindow.settingsOpenPending || Oran7MainUiSetting.openSettingWin)
        windowComponent: Component {
            Oran7SettingsContainerWindow {
                displayAllowed: mainWindow.startupReleased
                activeMainPopup: BasicConfig.activeMusicAccountPopup
                // 监听设置窗口请求恢复焦点的信号
                onRestoreMainWindowFocusRequested: mainWindow.restoreFocus()
            }
        }
        onWindowChanged: mainWindow.openPendingSettingsWindow()
    }
    // 窗口存在时由容器自己的 Connections 处理开关，这里不能重复转发。
    Connections {
        target: Oran7MainUiSetting
        function onCallOpenSettingWindow() {
            if (!settingsContainerHost.window)
                Qt.callLater(function() { mainWindow.requestSettingsWindowOpen() })
        }
    }
    Connections {
        target: typeof globalEventFilter !== "undefined" ? globalEventFilter : null
        function onEscapeKeyPressed() {
            if (settingsContainerHost.window)
                return
            // 容器销毁后仍要保持原来的 ESC 优先级：先关账号浮层/设置浮层，再打开设置。
            if (BasicConfig.activeMusicAccountPopup) {
                BasicConfig.activeMusicAccountPopup.close()
                return
            }
            if (Oran7MainUiSetting.activeSettingsPopup) {
                Oran7MainUiSetting.activeSettingsPopup.close()
                return
            }
            Qt.callLater(function() { mainWindow.requestSettingsWindowOpen() })
        }
    }

    // 云端收藏加载与缓存统一由 Client.cloudMusic 管理。
    FocusScope {
        id: startupCover
        objectName: "oran7StartupCover"
        width: mainWindow.width; height: mainWindow.height
        z: 1000000
        visible: mainWindow.startupManaged && !Oran7Startup.revealMain
        onVisibleChanged: if (visible) forceActiveFocus()
        Keys.onEscapePressed: Oran7Startup.cancel()
        Rectangle { anchors.fill: parent; color: "#171a22" }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
    }

}
