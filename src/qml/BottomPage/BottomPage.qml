import QtQuick 2.15
import QtQuick.Controls
import Qt5Compat.GraphicalEffects
import Client 1.0
import "../Basic"
import "../Components/Oran7GlobalComponents"
import LyricsModel 1.0

import Oran7UI.Impl

Item{
    id:root

    property alias visibleOpacity: musicPlayControls.visibleOpacity
    property bool expanded: true
    property bool prewarmReady: false
    property var preferences: null
    property bool sessionPinned: false
    readonly property bool pinned: preferences ? preferences.musicBottomPinned : sessionPinned
    property real expandedWidth: 840
    property bool islandOpen: false
    property Item lyricsOverlayHost: null
    property Item lyricsWindowMinimizeButton: null
    readonly property bool lyricsOverlayVisible: animatedWindow_LyricsWin.visible
    readonly property bool coverOccludesMain: animatedWindow_LyricsWin.visible && !animatedWindow_LyricsWin.isAnimating
        && animatedWindow_LyricsWin.state === "fullscreenState" && lyricsWorkspace.coverOccludesBelow
    readonly property bool coverMoving: coverOccludesMain && lyricsWorkspace.coverMoving
    readonly property alias lyricsOverlayZ: animatedWindow_LyricsWin.z
    readonly property alias compactWidth: musicPlayControls.compactWidth
    readonly property alias dockPressed: dockDrag.pressed
    readonly property bool dockPointerCaptured: dockDrag.pressed || dockPointerBlocker.pressed
    readonly property bool interacting: musicPlayControls.interacting
    property bool recommendationQueueOpen: false
    signal recommendationQueueClicked()
    signal dockDragStarted(real sceneX)
    signal dockDragMoved(real sceneX)
    signal dockDragEnded()

    // 灵动岛开关信号（转发自内部播放控制组件的 islandClicked）
    signal islandClicked
    // 桌面歌词悬浮窗开关信号（转发自内部播放控制组件的 floatingLyricsClicked）
    signal floatingLyricsClicked

    // 标题栏的可点击范围跟随歌词浮层显示状态，避免内部控件切换焦点时反复变化。
    Binding {
        target: BasicConfig
        property: "__GUITOP__TUNNEL__WIDTH__"
        value: root.lyricsOverlayVisible ? 300 : 260
    }

    function openLyricsWindow() {
        if (animatedWindow_LyricsWin.isAnimating || lyricsEntryTransition.blockingInput
                || animatedWindow_LyricsWin.state === "fullscreenState") return
        // 先启动转场遮罩层，再显示全屏歌词窗口，确保首帧即完全遮盖无闪现。
        lyricsEntryTransition.play()
        animatedWindow_LyricsWin.open(musicIconItem)
    }

    function closeLyricsWindow() {
        if (animatedWindow_LyricsWin.isAnimating || lyricsEntryTransition.blockingInput
                || !animatedWindow_LyricsWin.visible
                || animatedWindow_LyricsWin.state !== "fullscreenState") return
        lyricsEntryTransition.stop()
        animatedWindow_LyricsWin.isAnimating = true
        animatedWindow_LyricsWin.state = "iconState"
    }

    function toggleLyricsWindow() {
        if (animatedWindow_LyricsWin.isAnimating || lyricsEntryTransition.blockingInput) return
        if (animatedWindow_LyricsWin.visible && animatedWindow_LyricsWin.state === "fullscreenState")
            closeLyricsWindow()
        else
            openLyricsWindow()
    }

    // 控件优先接收事件，播放栏剩余区域拦住背景手势。
    Oran7BottomDockPointerArea {
        id: dockPointerBlocker
        anchors.fill: parent
    }

    //播放控制内容区域
    Oran7MusicPlayControls{
        id:musicPlayControls
        enhancedProgressTrack: true
        showPinButton: true
        pinned: root.pinned
        onPinClicked: {
            if (root.preferences) root.preferences.selectMusicBottomPinned(!root.pinned)
            else root.sessionPinned = !root.sessionPinned
        }
        anchors.fill: parent
        expanded: root.expanded
        expandedWidth: root.expandedWidth
        islandOpen: root.islandOpen
        showRecommendationQueue: root.visibleOpacity > 0
        recommendationQueueOpen: root.recommendationQueueOpen
        onRecommendationQueueClicked: root.recommendationQueueClicked()
        albumCoverInteractionBlocked: animatedWindow_LyricsWin.isAnimating || lyricsEntryTransition.blockingInput
        onAlbumCoverClicked: root.toggleLyricsWindow()
        onLyricsButtonClicked: root.openLyricsWindow()
        onIslandClicked: root.islandClicked()
        onFloatingLyricsClicked: root.floatingLyricsClicked()
    }

    // 曲目信息区可拖动，封面和进度条继续接收各自的操作。
    Oran7BottomDockPointerArea {
        id: dockDrag
        anchors.left: parent.left
        anchors.leftMargin: 76
        anchors.verticalCenter: parent.verticalCenter
        width: musicPlayControls.metadataWidth
        height: 44
        canDragDock: true
        enabled: root.expanded && !root.interacting
        onDockDragStarted: sceneX => root.dockDragStarted(sceneX)
        onDockDragMoved: sceneX => root.dockDragMoved(sceneX)
        onDockDragEnded: root.dockDragEnded()
    }

    // 提供给 animatedWindow_LyricsWin.open() 的定位参考项
    Item {
        id: musicIconItem
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        width: 48
        height: 48
    }

    //全屏歌词窗口
    Oran7AnimatedWindow{
        id: animatedWindow_LyricsWin
        buttonColor: "#20FFFFFF"
        // 独立的实色底板覆盖原生窗口新尺寸，背景采样暂缺时仍保持完整覆盖。
        fullscreenColor: "#201e29"
        maxTiltAngle: 0
        animDuration: 400
        showCloseButton: false  // 使用自定义关闭按钮，不显示内置的
        instantOpen: true
        stableContentGeometry: true

        // 与播放栏宿主处于同一层级，由主界面安排两者的叠放顺序。
        parent: root.lyricsOverlayHost ?? (root.Window.window ? root.Window.window.contentItem : null)

        // 固定尺寸采样纹理在打开时持续跟随视差，不在动画末尾突然追赶鼠标。
        // 关闭与原生窗口拉伸期间仍复用画面；视频继续共用原解码。
        Oran7LyricsBackdrop {
            anchors.fill: parent
            visible: lyricsWorkspace.currentIndex === 0 || lyricsWorkspace.pageTransitioning || animatedWindow_LyricsWin.isAnimating
            backgroundSource: BasicConfig.backgroundVideoSource
            renderingActive: animatedWindow_LyricsWin.visible && lyricsWorkspace.currentIndex === 0
            transitionActive: (animatedWindow_LyricsWin.isAnimating && animatedWindow_LyricsWin.state !== "fullscreenState")
                || animatedWindow_LyricsWin.contentGeometryPending
            themeColor: Qt.alpha(Oran7Theme.Oran7MusicLyricsWindow.backgroundColor ?? "#ffffff",
                                 Oran7Theme.Oran7MusicLyricsWindow.backgroundOpacity ?? 0.02)
            blurEnabled: Oran7Theme.Oran7MusicLyricsWindow.blurEffectEnabled === true
            saturation:Oran7Theme.Oran7MusicLyricsWindow.saturation
            brightness:Oran7Theme.Oran7MusicLyricsWindow.brightness
            contrast:Oran7Theme.Oran7MusicLyricsWindow.contrast
            // 全屏歌词背景铺满窗口，不绘制外沿描边。
            borderWidth: 0
        }
        // 舞台与低分辨率背景是同级项，歌词、按钮保持原分辨率。
        Oran7LyricsWorkspace {
            id: lyricsWorkspace
            anchors.fill: parent
            windowMinimizeButton: root.lyricsWindowMinimizeButton
            blurSource: BasicConfig.backgroundVideoSource
            songTitle: BasicConfig.currentMediaName
            artist: BasicConfig.currentMediaArtistAuthor
            songIdentity: BasicConfig.currentMediaFilePath
            coverSource: BasicConfig.currentMediaCoverFilePath || "qrc:/image/transparent.png"
            currentTrack: Client.playback.currentTrack
            playbackPlaying: musicPlayControls.vinylSpinning
            playbackOpening: BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex
                             && Client.playback.active && !Client.playback.playing
            preferredCoverModel: Client.musicQueue.model
            sourceModels: {
                const tracks = Client.tracks
                if (Client.musicQueue.owner === "recommendation")
                    return [tracks.recommendations, tracks.integrated, tracks.liked, tracks.local, tracks.search]
                if (Client.musicQueue.owner === "qqmusic")
                    return [tracks.qqLiked, tracks.qqSearch, tracks.integrated, tracks.local]
                if (Client.musicQueue.owner === "search")
                    return [tracks.search, tracks.liked, tracks.integrated, tracks.local]
                return [tracks.integrated, tracks.local, tracks.liked, tracks.search, tracks.qqLiked, tracks.qqSearch]
            }
            accentColor: Oran7Theme.Oran7MainGUI.themeColor
            lyricColor: Oran7Theme.Oran7MusicLyricsWindow.textColorBase ?? Oran7Theme.Oran7MusicLyricsWindow["textColorBase-6"]
            secondaryLyricColor: Oran7Theme.Oran7MusicLyricsWindow["textColorBase-4"]
            ambientBlurEnabled: Oran7Theme.Oran7MusicLyricsWindow.blurEffectEnabled === true
            vinylEnabled: Oran7Theme.Oran7MusicLyricsWindow.vinylEnabled !== false
            vinylStyle: Oran7Theme.Oran7MusicLyricsWindow.vinylStyle ?? "acrylic"
            vinylOpacity: Oran7Theme.Oran7MusicLyricsWindow.vinylOpacity ?? 0.55
            lyricDepthBlurEnabled: Oran7Theme.Oran7MusicLyricsWindow.lyricDepthBlurEnabled !== false
            activeFontSize: Math.round(Math.max(16, Math.min(44, width / 38,
                Oran7Theme.Oran7MusicLyricsWindow["textSizeBase-3"] * 1.05)))
            restingFontSize: Math.round(activeFontSize * 0.76)
            bottomClearance: Math.max(100, root.height + 40)
            presentationActive: animatedWindow_LyricsWin.visible && !animatedWindow_LyricsWin.isAnimating
            onCloseRequested: root.closeLyricsWindow()
            onTrackActivated: (model, index) => Client.musicQueue.activate(model, index)
            onTogglePlaybackRequested: Client.musicQueue.toggleCurrent()
            onAmbientBlurToggled: enabled => Oran7Theme.saveComponentToken("Oran7MusicLyricsWindow", "blurEffectEnabled", enabled)
            onVinylEnabledToggled: enabled => Oran7Theme.saveComponentToken("Oran7MusicLyricsWindow", "vinylEnabled", enabled)
            onVinylStyleSelected: style => Oran7Theme.saveComponentToken("Oran7MusicLyricsWindow", "vinylStyle", style)
            onVinylOpacityEdited: opacity => Oran7Theme.saveComponentToken("Oran7MusicLyricsWindow", "vinylOpacity", opacity)
            onLyricDepthBlurToggled: enabled => Oran7Theme.saveComponentToken("Oran7MusicLyricsWindow", "lyricDepthBlurEnabled", enabled)
        }

        // 终末地工业风全屏入场转场层（打开时覆盖揭幕，结束后自动卸载）
        Oran7LyricsEndfieldTransition {
            id: lyricsEntryTransition
            anchors.fill: parent
            z: 50
            shaderClient: Client
            prewarmReady: root.prewarmReady
        }
    }
}
