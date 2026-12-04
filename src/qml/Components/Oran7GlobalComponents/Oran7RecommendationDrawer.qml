import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Client 1.0
import "../../Basic"

Item {
    id: root
    objectName: "recommendationDrawer"

    property bool available: false
    property Item overlayHost: null
    property real overlayZ: z
    property real bottomOverlayInset: 0
    property bool opened: false
    readonly property real revealProgress: width > 0 ? 1 - panel.x / width : 0
    readonly property bool transitioning: slideAnimation.running || playlistFade.running
    property bool followingPlayback: true
    property bool focusPending: false
    readonly property var queue: Client.musicQueue
    readonly property color ink: "#f2f0f5"
    property Item blurSource: BasicConfig.backgroundVideoSource
    readonly property font uiFont: typeof Oran7UiPreferences !== "undefined"
        ? Oran7UiPreferences.font : Qt.application.font

    clip: true
    visible: opened || transitioning

    function toggle() {
        if (available)
            opened = !opened
    }
    function closeFromOutside() {
        opened = false
    }

    // 顶层透明观察区只被动跟踪点击，外部控件仍接收原始事件。
    Item {
        parent: root.Window.window ? root.Window.window.contentItem : null
        anchors.fill: parent
        z: 100000
        visible: root.opened && root.visible
        PointHandler {
            id: outsidePointer
            acceptedButtons: Qt.AllButtons
            target: null
            property point pressedAt: Qt.point(0, 0)
            property point lastPosition: Qt.point(0, 0)
            onPointChanged: if (active) lastPosition = point.scenePosition
            onActiveChanged: {
                if (active) {
                    pressedAt = point.scenePosition
                    lastPosition = pressedAt
                } else if (root.opened) {
                    const distance = Qt.styleHints.startDragDistance
                    const dx = lastPosition.x - pressedAt.x
                    const dy = lastPosition.y - pressedAt.y
                    const local = surface.mapFromItem(null, pressedAt.x, pressedAt.y)
                    if (dx * dx + dy * dy <= distance * distance && !surface.contains(local))
                        Qt.callLater(root.closeFromOutside)
                }
            }
        }
    }

    onAvailableChanged: if (!available) opened = false
    onOpenedChanged: {
        followingPlayback = true
        focusPending = opened
        if (opened) Qt.callLater(focusCurrentTrack)
    }

    function focusCurrentTrack() {
        if (!opened || !focusPending || !followingPlayback)
            return
        playlist.syncIndicesToCurrentMedia()
        if (playlist.scrollToCurrentIndex()) focusPending = false
    }
    function requestPlaybackFocus() {
        if (opened && followingPlayback) {
            focusPending = true
            Qt.callLater(focusCurrentTrack)
        }
    }

    Connections {
        target: BasicConfig
        function onOpenMusicRecommendations() {
            if (root.available)
                root.opened = true
        }
    }
    Connections {
        target: Client.playback
        function onCurrentTrackChanged() {
            root.requestPlaybackFocus()
        }
    }

    Connections {
        target: playlist.listModel
        function onModelReset() { root.requestPlaybackFocus() }
    }

    // 保留原布局占位，把可见内容提升到歌词窗口所在的共同宿主，z 才能跨页面生效。
    Item {
        id: overlayViewport
        parent: root.overlayHost ?? root
        readonly property point overlayPosition: {
            if (!root.overlayHost) return Qt.point(0, 0)
            // mapToItem 不自动订阅祖先位移，侧栏展开、窗口布局变化时同步坐标。
            for (let item = root; item; item = item.parent) { item.x; item.y }
            for (let item = root.overlayHost; item; item = item.parent) { item.x; item.y }
            return root.mapToItem(root.overlayHost, 0, 0)
        }
        x: overlayPosition.x
        y: overlayPosition.y
        width: root.width
        height: root.height
        z: root.overlayZ
        visible: root.visible
        clip: true
    }

    Rectangle {
        id: panel
        objectName: "recommendationDrawerPanel"
        parent: overlayViewport
        x: root.opened ? 0 : root.width
        width: root.width
        height: root.height
        color: "transparent"
        enabled: root.opened && !slideAnimation.running
        // 横移交给场景图，不在 GUI 每帧刷新布局。
        Behavior on x {
            XAnimator { id: slideAnimation; duration: 320; easing.type: Easing.OutCubic }
        }

        Oran7RecommendationSurface {
            id: surface
            objectName: "recommendationDrawerSurface"
            anchors.fill: parent
            anchors.margins: 12
            blurSource: root.blurSource
            sourceTrackingPosition: Qt.point(root.x, root.y)
            stationaryBackdropAnchor: root
            stationaryBackdropOffset: Qt.point(surface.x, surface.y)
        }

        // 面板空白处也拦截点击和滚轮，避免操作到被覆盖的列表。
        MouseArea {
            parent: surface
            z: 0
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: function(wheel) { wheel.accepted = true }
        }

        ColumnLayout {
            parent: surface
            z: 1
            anchors.fill: parent
            anchors.margins: 14
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: qsTranslate("Oran7Ui", "推荐列表")
                color: root.ink
                font.family: root.uiFont.family
                font.pixelSize: 19
                font.bold: true
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.queue.recommendationError
                    ? qsTranslate("Oran7Ui", root.queue.recommendationError)
                    : root.queue.recommendationBusy ? qsTranslate("Oran7Ui", "正在加载推荐…")
                    : playlist.listModel.count === 0
                        ? qsTranslate("Oran7Ui", "从底部网易云推荐菜单开始播放") : ""
                color: Qt.alpha(root.ink, 0.72)
                font.family: root.uiFont.family
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }

            Oran7RecommendationListView {
                id: playlist
                objectName: "recommendationDrawerPlaylist"
                bottomOverlayInset: root.bottomOverlayInset
                Layout.fillWidth: true
                Layout.fillHeight: true
                listModel: Client.tracks.recommendations
                opacity: root.opened ? 1 : 0
                Behavior on opacity {
                    OpacityAnimator {
                        id: playlistFade
                        duration: root.opened ? 240 : 180
                        easing.type: Easing.InOutCubic
                    }
                }
                onViewportInteracted: {
                    root.followingPlayback = false
                    root.focusPending = false
                }
                onViewportRestored: Qt.callLater(root.focusCurrentTrack)

                onItemClicked: function(index) { root.queue.activate(listModel, index) }
                onItemDoubleClicked: function(index) { root.queue.activate(listModel, index) }
                onItemLoved: function(index) { Client.cloudMusic.toggleLike(listModel.get(index)) }
                onItemIntegrated: function(index) { Client.toggleTrackIntegration(listModel.get(index)) }
            }
        }
    }
}
