import QtQuick
import QtQuick.Controls
import QtQuick.Window

// 封面、明暗遮罩与悬停阴影一次绘制，不为每张海报建立模糊或遮罩纹理。
Item {
    id: root
    objectName: "coverWallCard"
    property var track: ({})
    property bool playing: false
    property bool selected: false
    property bool showMetadata: true
    property bool emptySlot: false
    property bool playbackLayoutReady: true
    property bool playbackOpening: false
    readonly property bool showTrack: !emptySlot
    property bool moving: false
    property bool hoverEffectsEnabled: true
    property real hoverPadding: 6
    property real restingShade: 0.28
    property real hoveredShade: 0.07
    readonly property bool hovered: hover.hovered && hoverEffectsEnabled && visible && enabled && !moving && showTrack
    readonly property bool expandsArtwork: hovered || (playing && hoverEffectsEnabled && visible && showTrack)
    readonly property bool lightensMask: selected ? playing && hoverEffectsEnabled : hovered
    readonly property bool holdsAppearance: selected && visible && showTrack
        && (!playbackLayoutReady || playbackOpening)
    property real hoverProgress: 0
    // 入场缩放淡入进度（0=隐藏小方块 -> 1=完整显示），保留卡片原有的暗色遮罩。
    property real entranceReveal: 1.0
    property real interactionMaskOpacity: 1
    // 同一轮聚焦、尺寸和播放通知合并后再选动画目标。
    onExpandsArtworkChanged: Qt.callLater(root.updateAppearance)
    onLightensMaskChanged: Qt.callLater(root.updateAppearance)
    onHoldsAppearanceChanged: Qt.callLater(root.updateAppearance)
    Component.onCompleted: updateAppearance()
    function updateAppearance() {
        // 聚焦排版和打开音源期间衔接已有外观，避免把悬停误当成一次暂停。
        if (holdsAppearance) return
        hoverProgress = expandsArtwork ? 1 : 0
        interactionMaskOpacity = lightensMask ? 0.1 : 1
    }
    readonly property bool hoverElevated: hovered || hoverProgress > 0
    z: selected && playing && showTrack && visible ? 5 : hovered ? 4 : hoverElevated ? 3 : selected ? 1 : 0
    Behavior on hoverProgress {
        enabled: root.visible
        NumberAnimation {
            duration: 400
            easing.type: Easing.OutCubic
        }
    }
    Behavior on interactionMaskOpacity {
        enabled: root.visible && root.showTrack
        NumberAnimation {
            duration: root.selected ? 240 : 400
            easing.type: root.selected ? Easing.InOutCubic : Easing.OutCubic
        }
    }
    readonly property string desiredArtworkPath: String(track?.cover || track?.icon || "")
    property string artworkPath: desiredArtworkPath
    readonly property bool artworkLoading: cover.status === Image.Loading
    readonly property bool artworkDecoded: !emptySlot && artworkPath.length > 0 && artworkPath === desiredArtworkPath
        && cover.status === Image.Ready
    property bool artworkPresentationAllowed: true
    // 版式和播放状态切换不重置已展示的图片及其透明度。
    readonly property bool artworkReady: artworkDecoded && artworkPresentationAllowed
    property real artworkOpacity: 0
    onArtworkReadyChanged: {
        artworkFade.stop()
        artworkOpacity = 0
        if (artworkReady) {
            if (visible) artworkFade.start()
            else artworkOpacity = 1
        }
    }
    onVisibleChanged: if (!visible && artworkFade.running) artworkFade.complete()
    NumberAnimation {
        id: artworkFade
        target: root
        property: "artworkOpacity"
        from: 0; to: 1
        duration: 160
        easing.type: Easing.OutCubic
    }
    readonly property bool paintMaskWithArtwork: radius === 0 && artworkReady && GraphicsInfo.api !== GraphicsInfo.Software
    property color playingAccentColor: "#9ed4ff"
    readonly property bool accentVisible: showTrack && playbackLayoutReady && (selected || playing)
    property color maskColor: "#090c12"
    property real maskOpacity: 1.0
    property real radius: 0
    property string tileKey: ""
    property real artworkSize: 384
    readonly property color placeholderColor: "#282b3b"
    readonly property color placeholderBorder: "#443e4658"
    property int titlePixelSize: 14
    readonly property string trackKey: String(track?.trackId || track?.path || track?.url || track?.filepath || track?.songId || "")
    readonly property string title: String(track?.title || track?.music_name || "")
    readonly property string artist: String(track?.artist || track?.music_artist || "")
    readonly property font uiFont: typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font
    signal playRequested

    // 视觉框单独扩张，不改占位几何、网格坐标或图片解码尺寸。
    Item {
        id: visual
        objectName: "coverWallVisual"
        x: -root.hoverPadding * root.hoverProgress
        y: -root.hoverPadding * root.hoverProgress
        width: root.width + root.hoverPadding * 2 * root.hoverProgress
        height: root.height + root.hoverPadding * 2 * root.hoverProgress
        scale: 0.42 + 0.58 * root.entranceReveal
        opacity: root.entranceReveal
        Rectangle {
            anchors.fill: parent
            visible: !artwork.fillsBackdrop
            radius: root.radius
            color: root.placeholderColor
            border.width: 1
            border.color: root.placeholderBorder
            Row {
                anchors.centerIn: parent
                visible: root.showTrack && !root.artworkReady && root.width >= 45 && root.height >= 45
                spacing: 5
                Rectangle { width: 5; height: 14; anchors.verticalCenter: parent.verticalCenter; color: "#747784" }
                Rectangle { width: 5; height: 28; anchors.verticalCenter: parent.verticalCenter; color: "#747784" }
                Rectangle { width: 5; height: 20; anchors.verticalCenter: parent.verticalCenter; color: "#747784" }
            }
        }
        Image {
            id: cover
            objectName: "coverWallImage"
            visible: false
            readonly property string path: root.artworkPath
            source: {
                const url = !path || path.indexOf("://") >= 0 || path.indexOf("qrc:") === 0 || path.indexOf("data:") === 0
                    ? path : "file:///" + path.replace(/\\/g, "/")
                if (/^file:.*\.png(?:[?#]|$)/i.test(url) && typeof Oran7CoverPng !== "undefined")
                    return Oran7CoverPng.sourceFor(url, decodeSide, Screen.devicePixelRatio)
                return url
            }
            asynchronous: true
            cache: true
            // 与动画中的宽高解耦，切页和放大只更新采样几何，不重新下载/解码图片。
            // 桶按物理像素取整，普通槽位留出悬停边距和重排余量。
            readonly property int decodeSide: Math.max(384, Math.min(512, Math.ceil(root.artworkSize * Screen.devicePixelRatio / 64) * 64))
            sourceSize: Qt.size(decodeSide, decodeSide)
        }
        ShaderEffect {
            id: artwork
            objectName: "coverWallImageEffect"
            x: -shadowExtent
            y: -shadowExtent
            width: visual.width + shadowExtent * 2
            height: visual.height + shadowExtent * 2
            visible: root.artworkReady
            property Item source: cover
            property real artworkOpacity: root.artworkOpacity
            property vector2d targetSize: Qt.vector2d(Math.max(1, visual.width), Math.max(1, visual.height))
            property real cornerRadius: Math.max(0, Math.min(root.radius, visual.width / 2, visual.height / 2))
            property real metadataShade: root.showMetadata ? 1 : 0
            property real dimming: root.restingShade + (root.hoveredShade - root.restingShade) * root.hoverProgress
            property real shadowExtent: root.selected ? 22 : root.hoverElevated ? 24 : 0
            property real shadowStrength: root.selected ? 0.38 : root.hoverProgress * 0.65
            readonly property bool fillsBackdrop: root.paintMaskWithArtwork && shadowExtent === 0
            property color backdrop: fillsBackdrop ? root.placeholderColor : "transparent"
            property color backdropBorder: fillsBackdrop ? root.placeholderBorder : "transparent"
            property color topTint: root.paintMaskWithArtwork && root.maskOpacity > 0.001
                ? Qt.rgba(root.maskColor.r, root.maskColor.g, root.maskColor.b, root.maskOpacity * root.interactionMaskOpacity)
                : "transparent"
            property vector2d cropScale: {
                const ratio = (visual.width / Math.max(1, visual.height)) / (Math.max(1, cover.implicitWidth) / Math.max(1, cover.implicitHeight));
                return ratio < 1 ? Qt.vector2d(ratio, 1) : Qt.vector2d(1, 1 / ratio);
            }
            fragmentShader: "qrc:/shaders/coverWall.frag.qsb"
        }
        // 圆角和图片就绪前沿用 QML 渐变；常用的矩形封面在采样时合成遮罩。
        Rectangle {
            id: mask
            objectName: "coverWallMask"
            anchors.fill: parent
            radius: root.radius
            opacity: root.interactionMaskOpacity
            visible: root.showTrack && !root.paintMaskWithArtwork && root.maskOpacity > 0.001
            antialiasing: root.radius > 0
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: Qt.rgba(root.maskColor.r, root.maskColor.g, root.maskColor.b, root.maskOpacity)
                }
                GradientStop {
                    position: 0.58
                    color: Qt.rgba(root.maskColor.r, root.maskColor.g, root.maskColor.b, 0)
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: root.radius
            color: "transparent"
            border.width: root.accentVisible ? 2 : 1
            border.color: root.accentVisible ? root.playingAccentColor : Qt.rgba(1, 1, 1, 0.15 + root.hoverProgress * 0.33)
            antialiasing: root.radius > 0
        }
        Item {
            id: metadata
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 10
            height: titleText.height + artistText.height + 3
            visible: root.showMetadata && root.showTrack && root.width >= 100 && root.height >= 70
            // 隐藏的标签保持上次文本，只有重新进入可视区域时才做字形排版。
            Binding {
                when: metadata.visible
                restoreMode: Binding.RestoreNone
                titleText.text: root.title || qsTranslate("Oran7Ui", "未知歌曲")
                artistText.text: root.artist
            }
            Text {
                id: titleText
                anchors.top: parent.top
                width: parent.width
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: "#fff8ef"
                font.family: root.uiFont.family
                font.pixelSize: root.titlePixelSize
                font.bold: true
            }
            Text {
                id: artistText
                anchors.bottom: parent.bottom
                width: parent.width
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: "#d1d3dc"
                font.family: root.uiFont.family
                font.pixelSize: 11
            }
        }
        Rectangle {
            x: 9
            y: 9
            width: 7
            height: 7
            radius: 3.5
            color: root.playingAccentColor
            visible: root.playing && root.showTrack
        }
        HoverHandler {
            id: hover
            cursorShape: Qt.OpenHandCursor
        }
        TapHandler {
            enabled: root.showTrack
            gesturePolicy: TapHandler.DragThreshold
            property string pressedKey: ""
            onPressedChanged: if (pressed)
                pressedKey = root.trackKey
            onTapped: if (pressedKey === root.trackKey) root.playRequested()
        }
    }
    ToolTip.visible: root.hovered && root.title.length > 0
    ToolTip.delay: 800
    ToolTip.text: root.hovered ? root.title + (root.artist ? " · " + root.artist : "") : ""
}
