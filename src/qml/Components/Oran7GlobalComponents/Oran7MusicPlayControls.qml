import QtQuick 2.15
import QtQuick.Controls
import QtQuick.Shapes as Shapes
import Qt5Compat.GraphicalEffects
import Client 1.0
import "../../Basic"
import "."
import Oran7NetEaseAuth 1.0

import Oran7UI.Impl

Rectangle{
    id:root

    property alias musicName: musicNameTextLabel.text
    property alias singerName: singerNameTextLabel.text
    property bool showRecommendationQueue: false
    property bool recommendationQueueOpen: false
    property bool showPinButton: false
    property bool pinned: false
    signal pinClicked()
    property bool expanded: true
    property bool enhancedProgressTrack: false
    property real expandedWidth: 840
    property bool islandOpen: false
    readonly property int compactWidth: 272
    readonly property real expansionProgress: expanded
        ? Math.max(0, Math.min(1, (width - compactWidth) / Math.max(1, expandedWidth - compactWidth))) : 0
    // 跟随底栏的实际宽度，反向时沿用当前进度。
    readonly property real controlsOpacity: Math.max(0, Math.min(1, (expansionProgress - 0.68) / 0.32))
    readonly property bool controlsEnabled: controlsOpacity >= 0.5
    readonly property int coverSize: 60
    readonly property real metadataWidth: Math.max(0, Math.min(196, width - 104,
        expandedWidth - 500 - (showPinButton ? 38 : 0),
        (expandedWidth - transportGroup.width) / 2 - musicNameTextLabel.x - 14))
    readonly property bool interacting: recommendationMode.popupOpen || volumeControl.interacting || musicProgressSlier.isPressed
    readonly property bool vinylSpinning: musicIconRectangle.musicPlaying
    signal recommendationQueueClicked()

    property real  visibleOpacity: 0.0
    onControlsEnabledChanged: if (!controlsEnabled) volumeControl?.closePopup()
    onVisibleChanged: if (!visible) volumeControl?.closePopup()

    color:"transparent"

    clip: true

    signal albumCoverClicked()
    property bool albumCoverInteractionBlocked: false
    signal lyricsButtonClicked()

    // 标签直接绑定快照；这里仅刷新收藏/整合状态与恢复时长。
    function refreshTrackStatus(usePlaybackDuration) {
        loveImage.refreshLoved()
        integrateImage.refreshIntegrated()
        var seconds = parseInt(BasicConfig.currentMediaTimesize, 10)
        musicProgressSlier.allSecondTime = usePlaybackDuration && BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex
            && Client.playback.durationMs > 0 ? Math.floor(Client.playback.durationMs / 1000)
            : (isNaN(seconds) ? 0 : seconds)
    }
    Component.onCompleted: refreshTrackStatus(true)
    signal islandClicked()
    signal floatingLyricsClicked()

    Item {
        id: musicIconRectangle
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        width: root.coverSize
        height: width
        readonly property bool musicPlaying: Client.playback.active
            && BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex
        scale: coverMouse.pressed ? 0.95 : 1
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

        DropShadow {
            anchors.fill: recordDisc
            source: recordDisc
            horizontalOffset: 0
            verticalOffset: 2
            radius: 8
            samples: 17
            color: "#a0000000"
            transparentBorder: true
        }
        Item {
            id: recordDisc
            anchors.fill: parent
            Image {
                id: recordTexture
                anchors.fill: parent
                visible: false
                source: "qrc:/image/oran7_vinyl_record.png"
                // 明确原图解码尺寸，使裁切坐标始终对应原图像素。
                sourceSize: Qt.size(840, 859)
                // 留足内缩量，排除原图白底与盘面交界的预混合亮边。
                sourceClipRect: Qt.rect(78, 88, 684, 684)
                fillMode: Image.PreserveAspectFit
                mipmap: true
            }
            Rectangle {
                id: recordMask
                anchors.fill: parent
                radius: width / 2
                color: "white"
                antialiasing: true
                visible: false
            }
            OpacityMask {
                anchors.fill: parent
                source: recordTexture
                maskSource: recordMask
                cached: false
            }
            Oran7RoundedImage {
                id: iconimage
                anchors.centerIn: parent
                width: parent.width * 0.70
                height: width
                radius: width / 2
                source: BasicConfig.currentMediaCoverFilePath || "qrc:/image/transparent.png"
            }
            RotationAnimation on rotation {
                from: 0
                to: 360
                duration: 12000
                loops: Animation.Infinite
                running: true
                paused: !musicIconRectangle.musicPlaying || !musicIconRectangle.visible
            }
        }
        MouseArea {
            id: coverMouse
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            // 保持接收事件，避免动画中的点击穿透到其它控件。
            property bool pressedWhileBlocked: false
            onPressed: pressedWhileBlocked = root.albumCoverInteractionBlocked
            onClicked: {
                // 动画中按下、动画结束后才松开，也不能补触发一次切换。
                if (!pressedWhileBlocked && !root.albumCoverInteractionBlocked)
                    root.albumCoverClicked()
            }
        }
    }

    component Oran7ControlLabel: Label {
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

    //musicNameTextLabel
    Oran7ControlLabel {
        id:musicNameTextLabel
        width: root.metadataWidth
        elide: Text.ElideRight
        text: BasicConfig.currentMediaName || qsTranslate("Oran7Ui", "Oran7MusicPlayer期待你的播放~")
        color:Oran7Theme.Oran7MusicPlayControls["textColorBase-6"]
        font.pixelSize: 16
        font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
        font.bold:true
        anchors.left: musicIconRectangle.right
        anchors.leftMargin: 12
        anchors.top: musicIconRectangle.top
        anchors.topMargin: 0
    }
    //singerNameTextLabel
    Oran7ControlLabel {
        id:singerNameTextLabel
        width: musicNameTextLabel.width
        elide: Text.ElideRight
        text: BasicConfig.currentMediaArtistAuthor || "Author-Oran7ヾ(≧ ▽ ≦)ゝ"
        color:Oran7Theme.Oran7MusicPlayControls["textColorBase-5"]
        font.pixelSize: 14
        font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
        font.bold:true
        font.italic: false
        anchors.left: musicIconRectangle.right
        anchors.leftMargin: 12
        anchors.top: musicNameTextLabel.bottom
        anchors.topMargin: 4
    }

    Connections {
        target: Client.playback
        function onCurrentTrackChanged() { root.refreshTrackStatus(false) }
    }
    // 播放栏普通图标按钮统一处理悬停、按压、焦点及提示。
    component Oran7ControlButton: AbstractButton {
        id: button
        property url source
        property bool active: false
        property color baseColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-6"]
        property color hoverColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-5"]
        property color pressedColor: hoverColor
        readonly property color ink: down ? pressedColor : active || hovered || visualFocus ? hoverColor : baseColor
        readonly property bool isPressed: down
        layer.enabled: true
        layer.effect: DropShadow {
            horizontalOffset: 0
            verticalOffset: 2
            radius: 6
            samples: 13
            color: "#99000000"
            transparentBorder: true
        }
        padding: 0
        hoverEnabled: true
        scale: 1
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        background: Rectangle {
            radius: 7
            color: Qt.alpha(Oran7Theme.Oran7MusicPlayControls["colorPrimaryBase-5"],
                button.down ? 0.22 : button.active ? 0.26 : button.hovered || button.visualFocus ? 0.13 : 0)
            Behavior on color { ColorAnimation { duration: 120 } }
        }
        contentItem: Image {
            source: button.source
            fillMode: Image.PreserveAspectFit
            mipmap: true
            antialiasing: true
            layer.enabled: true
            layer.effect: ColorOverlay { color: button.ink }
        }
        ToolTip.visible: hovered && text.length > 0
        ToolTip.delay: 500
        ToolTip.text: text
    }

    // 播放按钮、时间与进度条作为一个整体，在控制栏中居中。
    Item {
        id: transportGroup
        objectName: "musicTransportGroup"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        width: timeLabel.x + timeLabel.width + 7
        height: parent.height
        // 播放状态决定图标，按钮交互状态决定缩放，点击仅提交播放命令。
        Oran7ControlButton {
            id: playRectangle
            readonly property bool musicPlaying: Client.playback.active
                && BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex
            source: musicPlaying ? "qrc:/image/pause.png" : "qrc:/image/playBtn.png"
            width: 44
            height: 44
            visible: root.controlsOpacity > 0
            opacity: root.controlsOpacity
            enabled: root.controlsEnabled
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: -4
            anchors.left: lastImage.right
            scale: 1
            background: null
            contentItem: Oran7GradientMask {
                dynamicGradient: true
                gradientMaskEnabled: true
                gradientColorIndex: Oran7Theme.Oran7MusicPlayControls.progressVisibleBar_ColorIndex
                transitionDuration: Oran7Theme.Primary.durationMid * 4
                dynamicInterval: transitionDuration
                Image {
                    source: playRectangle.source
                    anchors.fill: parent
                    scale: playRectangle.musicPlaying ? 1 : 0.8
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                    antialiasing: true
                }
            }
            onClicked: Client.musicQueue.toggleCurrent()
        }
        //两侧四个部分
        // 整合（"我整合的音乐"合集）按钮 —— 位于「喜欢」左侧，本地/网易云免费/VIP 等异构数据源统一管理
        Oran7ControlButton {
            id: integrateImage
            baseColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-6"]
            source: integrateImage.isIntegrated ? "qrc:/image/ep_collection-tag.-no-middle-transparent.png" :
                                                  "qrc:/image/ep_collection-tag.png"
            anchors.verticalCenter: playRectangle.verticalCenter
            visible: root.controlsOpacity > 0
            opacity: root.controlsOpacity
            enabled: root.controlsEnabled
            width: 30
            height: 24
            anchors.left: parent.left
            anchors.leftMargin: 7
            // 是否已整合到"我整合的音乐"：按当前歌 songId/url/filepath 扫描全局整合模型
            property bool isIntegrated: false
            function refreshIntegrated() {
                var songId = Client.currentSongId();
                var fp = BasicConfig.currentMediaFilePath;
                isIntegrated = BasicConfig.isIntegrated(songId, fp, fp);
            }

            Component.onCompleted: refreshIntegrated()

            // 整合模型增删（任意入口整合/取消整合）时刷新状态
            Connections {
                target: BasicConfig.myIntegratedMusicListModel
                function onCountChanged() { integrateImage.refreshIntegrated(); }
            }

            // 切换整合：已整合 → 移出合集；未整合 → 加入合集
            function toggleIntegrated() {
                if (Client.playback.currentTrack.provider === "qqmusic") {
                    Client.toggleTrackIntegration(Client.currentTrackFields());
                    return;
                }
                var songId = Client.currentSongId();
                var fp = BasicConfig.currentMediaFilePath;
                if (BasicConfig.isIntegrated(songId, fp, fp)) {
                    BasicConfig.removeIntegratedMusic(songId, fp, fp);
                    return;
                }
                var isVip = Client.currentIsVip();
                // VIP 歌音源链接临时会过期，整合不持久保存（存空），播放时用 songId 重新解析
                var saveSrc = isVip ? "" : fp;
                BasicConfig.addIntegratedMusicItem(BasicConfig.currentMediaCoverFilePath,
                                                   BasicConfig.currentMediaName,
                                                   BasicConfig.currentMediaArtistAuthor,
                                                   BasicConfig.currentMediaAlbum,
                                                   BasicConfig.currentMediaTimesize,
                                                   saveSrc, saveSrc,
                                                   songId, isVip,
                                                   songId > 0 ? "netease" : "local");
            }

            onClicked: integrateImage.toggleIntegrated()

        }
        Oran7ControlButton {
            id: loveImage
            source: loveImage.isLoved ? "qrc:/image/love_NoMiddleTransparent.png" : "qrc:/image/love.png"
            anchors.verticalCenter: playRectangle.verticalCenter
            visible: root.controlsOpacity > 0
            opacity: root.controlsOpacity
            enabled: root.controlsEnabled
            width: 30
            height: 24
            anchors.left: integrateImage.right
            anchors.leftMargin: 6
            // 是否已收藏（网易云）：反映全局网易云喜欢集合，点击后取反；只同步网易云，不写本地 config
            property bool isLoved: _loved
            property bool _loved: false
            function checkLoved() {
                if (Client.playback.currentTrack.provider === "qqmusic")
                    return Client.qqMusicService.isLiked(Client.playback.currentTrack.path);
                var songId = Client.currentSongId();
                return songId > 0 && BasicConfig.isNeteaseLiked(songId);
            }

            function refreshLoved() { _loved = checkLoved(); }
            Connections {
                target: typeof Client.tracks.qqLiked !== "undefined" ? Client.tracks.qqLiked : null
                function onCountChanged() { loveImage.refreshLoved(); }
            }

            Component.onCompleted: refreshLoved()

            // 云端歌单集合变化（启动预拉取/刷新）时刷新喜欢状态
            Connections {
                target: BasicConfig.neteaseLikedListModel
                function onCountChanged() { loveImage.refreshLoved(); }
            }

            // 切换网易云喜欢：只同步到网易云服务器 + 更新全局网易云喜欢集合，不写本地"我喜欢的音乐"/config
            function toggleFavorite() {
                if (Client.playback.currentTrack.provider === "qqmusic") {
                    Client.toggleTrackLike(Client.currentTrackFields());
                    return;
                }
                Client.cloudMusic.toggleLike({songId: Client.currentSongId(),
                    cover: BasicConfig.currentMediaCoverFilePath, title: BasicConfig.currentMediaName,
                    artist: BasicConfig.currentMediaArtistAuthor, album: BasicConfig.currentMediaAlbum,
                    timesize: BasicConfig.currentMediaTimesize, isVip: Client.currentIsVip()});
                refreshLoved();
            }

            onClicked: loveImage.toggleFavorite()

        }
        Oran7ControlButton {
            id: lastImage
            source: "qrc:/image/last.png"
            visible: root.controlsOpacity > 0
            opacity: root.controlsOpacity
            enabled: root.controlsEnabled
            anchors.verticalCenter: playRectangle.verticalCenter
            anchors.left: loveImage.right
            anchors.leftMargin: 6
            width: 32
            height: 24
            onClicked: Client.playPrevious()

        }
        Oran7ControlButton {
            id: nextImage
            source: "qrc:/image/next.png"
            visible: root.controlsOpacity > 0
            opacity: root.controlsOpacity
            enabled: root.controlsEnabled
            anchors.left: playRectangle.right
            width: 32
            height: 24
            anchors.verticalCenter: playRectangle.verticalCenter
            onClicked: Client.playNext()

        }
        // 播放顺序只轮换 0/1/2，网易云推荐使用右侧独立入口。
        Oran7ControlButton {
            id: playstateImage
            baseColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-6"]
            source: [ "qrc:/image/playstate1.png",
                      "qrc:/image/ph_repeat-once-bold.png",
                      "qrc:/image/fa7-solid_random.png" ][Client.musicQueue.orderMode]
            visible: root.controlsOpacity > 0
            opacity: root.controlsOpacity
            enabled: root.controlsEnabled
            anchors.left: nextImage.right
            anchors.leftMargin: 6
            anchors.verticalCenter: playRectangle.verticalCenter
            width: 25
            height: 25

            onClicked: Client.setPlayMode((Client.musicQueue.orderMode + 1) % 3)

        }
        //音乐播放进度条Slider
        Oran7ProgressSlider{
            id:musicProgressSlier
            objectName: "musicPlaybackProgress"
            // 收起时右端停在胶囊圆角起点内侧，额外留出 6px。
            readonly property real compactTrackWidth: Math.max(0,
                Math.min(root.width, root.compactWidth) - musicNameTextLabel.x - root.height / 2 - 6)
            readonly property real compactX: musicNameTextLabel.x - transportGroup.x
            x: compactX * (1 - root.expansionProgress)
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 15
            // 收起时对齐曲名，展开时恢复按钮组与播放时间下方的轨道。
            width: Math.max(0, Math.min(root.width - transportGroup.x - x - 12,
                compactTrackWidth + (transportGroup.width - compactTrackWidth) * root.expansionProgress))
            height: root.enhancedProgressTrack && (hovered || isPressed) ? 7 : 5
            Behavior on height {
                enabled: root.enhancedProgressTrack
                NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
            }
            trackColor: root.enhancedProgressTrack ? "#e6e8ed"
                : (Oran7Theme.Oran7ProgressSlider.trackColor ?? "gray")
            trackOpacity: root.enhancedProgressTrack ? 0.45
                : (Oran7Theme.Oran7ProgressSlider.trackOpacity ?? 0.3)
            trackBorderColor: root.enhancedProgressTrack ? "#50000000" : "transparent"
            trackBorderWidth: root.enhancedProgressTrack ? 1 : 0
            color:"transparent"
            sliderColor_themeIndex:0
            visibleProgresTrack_GradientMaskEnabeld:true
            visibleProgresTrack_GradientMaskColorIndex:Oran7Theme.Oran7MusicPlayControls.progressVisibleBar_ColorIndex
            visibleProgressTrack_DynamicGradientMaskEnabled:Oran7Theme.Oran7MusicPlayControls.progressVisibleBar_dynamicGradientEnabled
            visibleProgressTrack_DrnamicGradientMask_transitionDuration:Oran7Theme.Primary.durationMid * 4
            visible: root.visible
            focusedPlayer: BasicConfig.globalPlayer_MusicPlayerIndex
            useNormalizedProgress: true

            Connections{
                target: Client
                function onPlayProgressUpdated(CurPos,CurTime_Second){
                    if(musicProgressSlier.isPressed===false && BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex)
                    {
                        musicProgressSlier.nowSecondTime=CurTime_Second
                        musicProgressSlier.ratio=CurPos/BasicConfig.max_Slider_Value
                    }
                }
                function onTotalDurationUpdated(AllTime){
                    if(BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex){
                        musicProgressSlier.allSecondTime = AllTime;
                    }
                }
                function onStopIconUpdated() {
                    // 播放结束：恢复"播放"按钮状态

                    musicProgressSlier.ratio = 1
                }
            }
        }

        Oran7ControlLabel {
            id: timeLabel
            anchors.left: playstateImage.right
            anchors.leftMargin: 15
            width: implicitWidth
            anchors.verticalCenter: playRectangle.verticalCenter
            visible: opacity > 0
            opacity: root.controlsOpacity
            elide: Text.ElideRight
            // text: BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex
            //     && Client.playback.active && Client.playback.buffering === true
            //     ? qsTranslate("Oran7Ui", "正在缓冲…")
            //     : musicProgressSlier.nowTimeText + "  /  " + musicProgressSlier.allTimeText
            text: musicProgressSlier.nowTimeText + " / " + musicProgressSlier.allTimeText
            color: Oran7Theme.Oran7MusicPlayControls["textColorBase-7"]
            font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
            font.pixelSize: 15
            font.bold: true
        }

    }

    Row {
        id: rightBottomRow
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: parent.right
        anchors.rightMargin: 16
        spacing: 6
        visible: root.controlsOpacity > 0
        opacity: root.controlsOpacity
        enabled: root.controlsEnabled

        Oran7ControlButton {
            id: pinButton
            objectName: "musicBottomPinButton"
            visible: root.showPinButton
            width: 32
            height: 32
            active: root.pinned
            baseColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-6"]
            text: root.pinned ? qsTranslate("Oran7Ui", "取消钉选") : qsTranslate("Oran7Ui", "保持展开")
            onClicked: root.pinClicked()
            contentItem: Item {
                Shapes.Shape {
                    width: 22
                    height: 22
                    anchors.centerIn: parent
                    rotation: root.pinned ? 0 : 35
                    Behavior on rotation { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                    preferredRendererType: Shapes.Shape.CurveRenderer
                    Shapes.ShapePath {
                        fillColor: "transparent"
                        strokeColor: pinButton.ink
                        strokeWidth: 1.6
                        capStyle: Shapes.ShapePath.RoundCap
                        joinStyle: Shapes.ShapePath.RoundJoin
                        startX: 7; startY: 3
                        PathLine { x: 15; y: 3 }
                        PathLine { x: 14; y: 11 }
                        PathLine { x: 17; y: 14 }
                        PathLine { x: 5; y: 14 }
                        PathLine { x: 8; y: 11 }
                        PathLine { x: 7; y: 3 }
                        PathMove { x: 11; y: 14 }
                        PathLine { x: 11; y: 20 }
                    }
                }
            }
        }

        Oran7PlayerVolumeComponent {
            id: volumeControl
            width: 32
            height: 32
            iconSize: 22
            icon_defaultColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-6"]
            icon_hoverdColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-5"]
            volumeSliderBkgrdColor:Oran7Theme.Oran7MusicPlaylistView.rowAccentColor
        }

        Oran7ControlButton {
            id: islandButton
            active: root.islandOpen
            baseColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-6"]
            objectName: "lyricsIslandButton"
            width: 32
            height: 32
            text: qsTranslate("Oran7Ui", "灵动岛")
            onClicked: root.islandClicked()

            contentItem: Item {
                Shapes.Shape {
                    width: 22
                    height: 22
                    anchors.centerIn: parent
                    preferredRendererType: Shapes.Shape.CurveRenderer
                    Shapes.ShapePath {
                        fillColor: "transparent"
                        strokeColor: islandButton.ink
                        strokeWidth: 1.5
                        capStyle: Shapes.ShapePath.RoundCap
                        startX: 6; startY: 5
                        PathLine { x: 16; y: 5 }
                        PathQuad { x: 21; y: 11; controlX: 21; controlY: 5 }
                        PathQuad { x: 16; y: 17; controlX: 21; controlY: 17 }
                        PathLine { x: 6; y: 17 }
                        PathQuad { x: 1; y: 11; controlX: 1; controlY: 17 }
                        PathQuad { x: 6; y: 5; controlX: 1; controlY: 5 }
                    }
                    Shapes.ShapePath {
                        fillColor: "transparent"
                        strokeColor: islandButton.ink
                        strokeWidth: 1.5
                        capStyle: Shapes.ShapePath.RoundCap
                        joinStyle: Shapes.ShapePath.RoundJoin
                        startX: 6; startY: 11
                        PathLine { x: 9; y: 11 }
                        PathLine { x: 11; y: 8 }
                        PathLine { x: 13; y: 14 }
                        PathLine { x: 15; y: 11 }
                        PathLine { x: 17; y: 11 }
                    }
                }
            }
        }

        Oran7RecommendationButton {
            id: recommendationMode
            width: 32
            height: 32
            queue: Client.musicQueue
            mode: Client.playback.mode
            ink: Oran7Theme.Oran7MusicPlayControls["iconColorBase-6"]
            accent: Oran7Theme.Oran7MusicPlayControls["colorPrimaryBase-5"]
        }

        Oran7ControlButton {
            id: queueButton
            active: root.recommendationQueueOpen
            baseColor: Oran7Theme.Oran7MusicPlayControls["iconColorBase-6"]
            objectName: "recommendationQueueButton"
            anchors.verticalCenter: parent.verticalCenter
            visible: root.showRecommendationQueue
            width: 32
            height: 32
            text: root.recommendationQueueOpen ? qsTranslate("Oran7Ui", "收起播放队列")
                                               : qsTranslate("Oran7Ui", "打开播放队列")
            onClicked: root.recommendationQueueClicked()

            contentItem: Item {
                Image {
                    id: queueIcon
                    anchors.centerIn: parent
                    width: 24
                    height: 24
                    fillMode: Image.PreserveAspectFit
                    source: "qrc:/image/playlist.png"
                    layer.enabled: true
                    layer.effect: ColorOverlay {
                        color: queueButton.ink
                    }
                }
            }
        }
    }
}
