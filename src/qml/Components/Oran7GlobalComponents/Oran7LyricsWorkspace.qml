import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import Oran7UI.Impl

// 歌词和封面墙是独立页面；已创建的页面持续保留，不因切页重置滚动或地图位置。
Item {
    id: root
    objectName: "lyricsWorkspace"
    property string songTitle: ""
    property string artist: ""
    property string songIdentity: ""
    property url coverSource: ""
    property var currentTrack: ({})
    property bool playbackPlaying: false
    property bool playbackOpening: false
    property bool ambientBlurEnabled: false
    property bool vinylEnabled: true
    property string vinylStyle: "acrylic"
    property real vinylOpacity: 0.55
    property bool lyricDepthBlurEnabled: true
    property var sourceModels: []
    property color accentColor: "#c3b5ec"
    property color lyricColor: "#fff8ef"
    property color secondaryLyricColor: "#c7c1d3"
    property int activeFontSize: 48
    property int restingFontSize: 36
    property real bottomClearance: 110
    property bool presentationActive: true
    property Item blurSource: null
    property Item windowMinimizeButton: null
    property int currentIndex: 0
    property bool coverPageCreated: false
    property int pendingPageIndex: -1
    readonly property bool warmingLyrics: pageWarmup.warming && pageWarmup.target === lyricsPage
    readonly property bool warmingCovers: pageWarmup.warming && pageWarmup.target === coverPage
    readonly property bool coverOccludesBelow: currentIndex === 1 && coverPageProgress >= 1 && !pageTransitioning
    readonly property bool coverMoving: currentIndex === 1 && coverPage.item !== null && coverPage.item.navigating
    readonly property bool pageTransitioning: pageFade.running || pageWarmup.warming || pendingPageIndex >= 0
    property real coverPageProgress: currentIndex === 1 ? 1 : 0
    Behavior on coverPageProgress {
        NumberAnimation { id: pageFade; duration: 260; easing.type: Easing.InOutCubic }
    }
    readonly property font uiFont: typeof Oran7UiPreferences !== "undefined"
        ? Oran7UiPreferences.font : Qt.application.font
    property var coverModel: null
    property var preferredCoverModel: null
    property var coverSourcePreference: null
    property string resolvedCoverTrack: ""
    readonly property string coverTrackIdentity: String(currentTrack?.provider || "") + "|"
        + String(currentTrack?.path || currentTrack?.songId || "")
    function resolveCoverModel() {
        const preferred = preferredCoverModel && sourceModels.indexOf(preferredCoverModel) >= 0
                          ? preferredCoverModel : null
        const preference = preferred || (sourceModels.length ? sourceModels[0] : null)
        const path = String(currentTrack?.path || "")
        if (coverModel && sourceModels.indexOf(coverModel) >= 0
                && (!preferred || coverModel === preferred)
                && preference === coverSourcePreference
                && (resolvedCoverTrack === coverTrackIdentity || !path
                    || typeof coverModel.indexOfSource !== "function" || coverModel.indexOfSource(path) >= 0)) {
            resolvedCoverTrack = coverTrackIdentity
            return
        }
        // 优先跟随真正被激活的列表（我喜欢的音乐、整合音乐、搜索结果等），
        // 不能只按曲目路径反查：同一首歌可能同时出现在搜索和收藏列表里。
        if (preferred) {
            coverModel = preferred
            coverSourcePreference = preference
            resolvedCoverTrack = coverTrackIdentity
            return
        }
        let first = null, fallback = null, matching = null
        for (const model of sourceModels) {
            if (!model) continue
            if (!first) first = model
            if (model.count <= 0) continue
            if (!fallback) fallback = model
            if (path && typeof model.indexOfSource === "function" && model.indexOfSource(path) >= 0) {
                matching = model; break
            }
        }
        coverModel = matching || fallback || first
        coverSourcePreference = preference
        resolvedCoverTrack = coverTrackIdentity
    }
    onSourceModelsChanged: coverModelTimer.restart()
    onPreferredCoverModelChanged: coverModelTimer.restart()
    onCoverTrackIdentityChanged: coverModelTimer.restart()
    Component.onCompleted: resolveCoverModel()
    Timer { id: coverModelTimer; interval: 0; onTriggered: root.resolveCoverModel() }
    signal closeRequested()
    signal trackActivated(var model, int index)
    signal togglePlaybackRequested
    signal ambientBlurToggled(bool enabled)
    signal vinylEnabledToggled(bool enabled)
    signal vinylStyleSelected(string style)
    signal vinylOpacityEdited(real opacity)
    signal lyricDepthBlurToggled(bool enabled)
    function selectPage(index) {
        if (!presentationActive || index < 0 || index > 1) return
        if (index === currentIndex || pageFade.running) {
            pendingPageIndex = -1
            pageWarmup.cancel()
            currentIndex = index
            return
        }
        if (pendingPageIndex === index) return
        if (index === 1) coverPageCreated = true
        pendingPageIndex = index
        preparePendingPage()
    }
    function preparePendingPage() {
        if (!presentationActive || pendingPageIndex < 0) return
        const target = pendingPageIndex === 0 ? lyricsPage : coverPage.status === Loader.Ready ? coverPage : null
        if (target && (!pageWarmup.warming || pageWarmup.target !== target)) pageWarmup.prepare(target)
    }
    Oran7PageWarmup {
        id: pageWarmup
        onReady: page => {
            if (root.pendingPageIndex < 0 || !root.presentationActive) return
            const index = root.pendingPageIndex
            root.pendingPageIndex = -1
            root.currentIndex = index
        }
    }
    onPresentationActiveChanged: {
        if (!presentationActive) {
            pendingPageIndex = -1
            pageWarmup.cancel()
            styleMenu.closeMenu()
        }
    }
    onCurrentIndexChanged: {
        if (currentIndex === 1) {
            coverPageCreated = true
            styleMenu.closeMenu()
            // 先同步做好聚焦封面居中与其余封面隐藏准备，避免切页首帧闪现整墙后再消失。
            if (coverPage.item && typeof coverPage.item.prepareEntrance === "function")
                coverPage.item.prepareEntrance()
            Qt.callLater(function() {
                if (root.currentIndex === 1 && root.presentationActive
                        && coverPage.item && typeof coverPage.item.playEntranceWave === "function")
                    coverPage.item.playEntranceWave()
            })
        } else if (coverPage.item && typeof coverPage.item.stopEntranceWave === "function") {
            coverPage.item.stopEntranceWave()
        }
    }
    // ESC 关闭歌词窗的策略已禁用；只保留关闭按钮和外部显式 closeLyricsWindow。
    Keys.onEscapePressed: event => { event.accepted = true }

    Item {
        id: pages
        anchors.fill: parent
        Oran7LyricsStage {
            id: lyricsPage
            objectName: "lyricsWorkspaceLyricsPage"
            anchors.fill: parent
            opacity: root.warmingLyrics ? 1 : 1 - root.coverPageProgress
            visible: root.warmingLyrics || opacity > 0 || root.currentIndex === 0
            enabled: root.currentIndex === 0 && root.presentationActive
            showHeader: false
            songTitle: root.songTitle
            artist: root.artist
            albumName: String(root.currentTrack?.album || "")
            songIdentity: root.songIdentity
            coverSource: root.coverSource
            blurSource: root.blurSource
            playbackPlaying: root.playbackPlaying
            vinylEnabled: root.vinylEnabled
            vinylStyle: root.vinylStyle
            vinylOpacity: root.vinylOpacity
            lyricDepthBlurEnabled: root.lyricDepthBlurEnabled
            accentColor: root.accentColor
            lyricColor: root.lyricColor
            secondaryLyricColor: root.secondaryLyricColor
            activeFontSize: root.activeFontSize
            restingFontSize: root.restingFontSize
            bottomClearance: root.bottomClearance
            presentationActive: root.presentationActive && (root.currentIndex === 0 || root.warmingLyrics)
            onTogglePlaybackRequested: root.togglePlaybackRequested()
        }
        Loader {
            id: coverPage
            objectName: "lyricsWorkspaceCoverPage"
            anchors.fill: parent
            opacity: root.warmingCovers ? 1 : root.coverPageProgress
            visible: root.warmingCovers || opacity > 0 || root.currentIndex === 1
            enabled: root.currentIndex === 1 && root.presentationActive
            active: root.coverPageCreated
            asynchronous: true
            onStatusChanged: if (status === Loader.Ready) root.preparePendingPage()
            sourceComponent: Oran7CoverWall {
                sourceModel: root.coverModel
                currentTrack: root.currentTrack
                playbackPlaying: root.playbackPlaying
                playbackOpening: root.playbackOpening
                playingAccentColor: Oran7Theme.Oran7CoverWall?.playingAccentColor ?? "#9ed4ff"
                maskColor: (Oran7Theme.Oran7CoverWall && Oran7Theme.Oran7CoverWall.maskColor !== undefined)
                           ? Oran7Theme.Oran7CoverWall.maskColor : "#090c12"
                maskOpacity: (Oran7Theme.Oran7CoverWall && Oran7Theme.Oran7CoverWall.maskOpacity !== undefined)
                             ? Oran7Theme.Oran7CoverWall.maskOpacity : 1.0
                active: root.presentationActive && (root.currentIndex === 1 || root.warmingCovers)
                onTrackActivated: (model, index) => root.trackActivated(model, index)
                onTogglePlaybackRequested: root.togglePlaybackRequested()
            }
        }
    }

    Item {
        id: header
        x: 24; y: 16
        width: Math.max(0, parent.width - 48)
        height: 44
        z: 2
        readonly property real captionRightInset: {
            if (!root.windowMinimizeButton) return 0
            // 标题文字继续避让原生窗口按钮，返回按钮独立放在左侧。
            for (let item = root.windowMinimizeButton; item; item = item.parent) { item.x; item.y }
            for (let item = root; item; item = item.parent) { item.x; item.y }
            return Math.max(0, header.width - root.windowMinimizeButton.mapToItem(header, 0, 0).x + 12)
        }
        Item {
            id: navigation
            objectName: "lyricsWorkspaceNavigation"
            anchors.left: closeButton.right
            anchors.leftMargin: 12
            width: Math.min(250, Math.max(210, header.width * 0.35))
            height: parent.height
            Oran7RecommendationSurface {
                anchors.fill: parent
                radius: height / 2
                blurSource: root.blurSource
                sourceTrackingPosition: Qt.point(header.x + navigation.x, header.y + navigation.y)
            }
            Rectangle {
                x: 5 + root.currentIndex * (navigation.width - 10) / 2
                y: 5
                width: (navigation.width - 10) / 2
                height: navigation.height - 10
                radius: height / 2
                color: Qt.alpha(root.accentColor, 0.22)
                border.color: Qt.alpha(root.accentColor, 0.45)
                Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
            }
            Row {
                x: 5; y: 5
                height: parent.height - 10
                Repeater {
                    model: [qsTranslate("Oran7Ui", "歌词"), qsTranslate("Oran7Ui", "封面阵列")]
                    ToolButton {
                        required property int index
                        required property string modelData
                        objectName: index === 0 ? "lyricsWorkspaceLyricsTab" : "lyricsWorkspaceCoverTab"
                        width: (navigation.width - 10) / 2
                        height: navigation.height - 10
                        enabled: root.presentationActive
                        hoverEnabled: true
                        text: modelData
                        onClicked: root.selectPage(index)
                        background: Rectangle {
                            radius: height / 2
                            color: parent.hovered ? "#12ffffff" : "transparent"
                        }
                        contentItem: Row {
                            spacing: 7
                            leftPadding: 10
                            Shape {
                                width: 16; height: 16
                                anchors.verticalCenter: parent.verticalCenter
                                preferredRendererType: Shape.CurveRenderer
                                ShapePath {
                                    fillColor: "transparent"
                                    strokeColor: root.currentIndex === index ? root.lyricColor : "#b3b5c3"
                                    strokeWidth: 1.4
                                    capStyle: ShapePath.RoundCap
                                    PathSvg {
                                        path: index === 0 ? "M2 4 H14 M2 8 H12 M2 12 H9"
                                            : "M1 1 H8 V8 H1 Z M11 1 H15 V6 H11 Z M11 9 H15 V15 H11 Z M1 11 H8 V15 H1 Z"
                                    }
                                }
                            }
                            Label {
                                text: modelData
                                anchors.verticalCenter: parent.verticalCenter
                                color: root.currentIndex === index ? root.lyricColor : "#b3b5c3"
                                font.family: root.uiFont.family
                                font.pixelSize: 13
                                font.bold: root.currentIndex === index
                            }
                        }
                    }
                }
            }
        }
        // 顶部栏仅保留左上角收起按钮与视图切换胶囊，不再重复显示歌名与歌手。
        ToolButton {
            id: closeButton
            objectName: "lyricsWorkspaceClose"
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 40; height: 40
            hoverEnabled: true
            enabled: root.presentationActive
            onClicked: root.closeRequested()
            Accessible.name: qsTranslate("Oran7Ui", "返回")
            background: Rectangle {
                radius: 10
                color: closeButton.down ? Qt.tint("#e01b1925", Qt.alpha(root.accentColor, 0.22))
                    : closeButton.hovered ? "#e02b2937" : "#d01b1925"
                border.width: 1
                border.color: Qt.alpha(root.lyricColor, closeButton.hovered ? 0.3 : 0.12)
                Behavior on color { ColorAnimation { duration: 160 } }
            }
            contentItem: Item {
                Shape {
                    anchors.centerIn: parent
                    width: 18; height: 12
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: root.lyricColor
                        strokeWidth: 1.6
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        joinStyle: ShapePath.RoundJoin
                        startX: 2; startY: 3
                        PathLine { x: 9; y: 10 }
                        PathLine { x: 16; y: 3 }
                    }
                }
            }
            ToolTip.visible: hovered
            ToolTip.text: Accessible.name
        }
    }

    // 右下角圆形毛玻璃样式控制按钮及悬浮设置菜单，与底部播放条水平对齐。
    Oran7LyricsStyleMenu {
        id: styleMenu
        anchors.right: parent.right
        anchors.rightMargin: 24
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 26
        z: 3
        visible: root.currentIndex === 0 && !root.pageTransitioning && root.presentationActive
        blurSource: root.blurSource
        accentColor: root.accentColor
        renderingActive: root.presentationActive && root.currentIndex === 0
        ambientBlurEnabled: root.ambientBlurEnabled
        vinylEnabled: root.vinylEnabled
        vinylStyle: root.vinylStyle
        vinylOpacity: root.vinylOpacity
        lyricDepthBlurEnabled: root.lyricDepthBlurEnabled
        onAmbientBlurRequested: enabled => root.ambientBlurToggled(enabled)
        onVinylEnabledRequested: enabled => root.vinylEnabledToggled(enabled)
        onVinylStyleRequested: style => root.vinylStyleSelected(style)
        onVinylOpacityRequested: opacity => root.vinylOpacityEdited(opacity)
        onLyricDepthBlurRequested: enabled => root.lyricDepthBlurToggled(enabled)
    }
}
