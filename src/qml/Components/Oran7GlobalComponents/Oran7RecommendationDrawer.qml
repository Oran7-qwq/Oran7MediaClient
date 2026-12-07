import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Client 1.0
import Oran7UI.Impl
import "../../Basic"

Item {
    id: root
    objectName: "recommendationDrawer"

    property bool available: false
    property real bottomOverlayInset: 0
    property bool opened: false
    readonly property real revealProgress: width > 0 ? 1 - panel.x / width : 0
    readonly property bool transitioning: slideAnimation.running || pagesFade.running
    readonly property var queue: Client.musicQueue
    readonly property color ink: "#f2f0f5"
    readonly property color accent: Oran7Theme.Oran7MainGUI.themeColor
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

    Connections {
        target: BasicConfig
        function onOpenMusicRecommendations() {
            if (root.available) {
                navigation.setCurrentIndex(1)
                root.opened = true
            }
        }
    }

    // 各页保留独立的滚动位置，定位和歌曲操作沿用现有列表接口。
    component Oran7DrawerQueueList: Oran7RecommendationListView {
        id: queueList
        property string emptyText: ""
        property bool followingPlayback: true
        property bool focusPending: false

        bottomOverlayInset: root.bottomOverlayInset
        onVisibleChanged: requestPlaybackFocus()
        onListModelChanged: {
            followingPlayback = true
            requestPlaybackFocus()
        }
        onViewportInteracted: {
            followingPlayback = false
            focusPending = false
        }
        onViewportRestored: Qt.callLater(focusCurrentTrack)

        function requestPlaybackFocus() {
            if (root.opened && visible && listModel && followingPlayback) {
                focusPending = true
                Qt.callLater(focusCurrentTrack)
            }
        }
        function focusCurrentTrack() {
            if (!root.opened || !visible || !focusPending || !followingPlayback)
                return
            syncIndicesToCurrentMedia()
            if (scrollToCurrentIndex()) focusPending = false
        }

        Connections {
            target: root
            function onOpenedChanged() {
                queueList.followingPlayback = true
                queueList.focusPending = false
                queueList.requestPlaybackFocus()
            }
        }
        Connections {
            target: Client.playback
            function onCurrentTrackChanged() { queueList.requestPlaybackFocus() }
        }
        Connections {
            target: queueList.listModel
            function onModelReset() { queueList.requestPlaybackFocus() }
        }

        onItemClicked: function(index) { root.queue.activate(listModel, index) }
        onItemDoubleClicked: function(index) { root.queue.activate(listModel, index) }
        onItemLoved: function(index) { Client.cloudMusic.toggleLike(listModel.get(index)) }
        onItemIntegrated: function(index) { Client.toggleTrackIntegration(listModel.get(index)) }

        Label {
            objectName: "drawerQueueEmptyState"
            anchors.centerIn: parent
            width: Math.max(0, parent.width - 24)
            visible: text.length > 0 && (!queueList.listModel || queueList.listModel.count === 0)
            text: queueList.emptyText
            color: Qt.alpha(root.ink, 0.72)
            font.family: root.uiFont.family
            font.pixelSize: 13
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }
    }

    Rectangle {
        id: panel
        objectName: "recommendationDrawerPanel"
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

            TabBar {
                id: navigation
                objectName: "recommendationDrawerNavigation"
                Layout.fillWidth: true
                implicitWidth: 0
                implicitHeight: 40
                padding: 4
                spacing: 0
                background: Rectangle {
                    radius: height / 2
                    color: "#66202735"
                    border.color: "#20ffffff"
                    Rectangle {
                        width: navigation.availableWidth / 3
                        height: navigation.availableHeight
                        x: navigation.leftPadding + Math.max(0, navigation.currentIndex) * width
                        y: navigation.topPadding
                        radius: height / 2
                        color: Qt.alpha(root.accent, 0.22)
                        border.color: Qt.alpha(root.accent, 0.45)
                        Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                    }
                }
                Repeater {
                    model: [qsTranslate("Oran7Ui", "播放队列"), qsTranslate("Oran7Ui", "推荐列表"),
                            qsTranslate("Oran7Ui", "历史记录")]
                    TabButton {
                        id: tab
                        required property int index
                        required property string modelData
                        objectName: "recommendationDrawerTab" + index
                        width: navigation.availableWidth / 3
                        height: navigation.availableHeight
                        hoverEnabled: true
                        text: modelData
                        background: Rectangle {
                            radius: height / 2
                            color: tab.hovered || tab.visualFocus ? "#12ffffff" : "transparent"
                        }
                        contentItem: Label {
                            text: tab.text
                            color: tab.checked ? root.ink : "#b3b5c3"
                            font.family: root.uiFont.family
                            font.pixelSize: 13
                            font.bold: tab.checked
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: navigation.currentIndex === 1 && text.length > 0
                text: root.queue.recommendationError
                    ? qsTranslate("Oran7Ui", root.queue.recommendationError)
                    : root.queue.recommendationBusy ? qsTranslate("Oran7Ui", "正在加载推荐…")
                    : Client.tracks.recommendations.count === 0
                        ? qsTranslate("Oran7Ui", "从底部网易云推荐菜单开始播放") : ""
                color: Qt.alpha(root.ink, 0.72)
                font.family: root.uiFont.family
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }

            StackLayout {
                objectName: "recommendationDrawerPages"
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: navigation.currentIndex
                opacity: root.opened ? 1 : 0
                Behavior on opacity {
                    OpacityAnimator {
                        id: pagesFade
                        duration: root.opened ? 240 : 180
                        easing.type: Easing.InOutCubic
                    }
                }
                Oran7DrawerQueueList {
                    objectName: "recommendationDrawerPlaybackQueue"
                    listModel: root.queue.model
                    emptyText: qsTranslate("Oran7Ui", "暂无播放队列")
                }
                Oran7DrawerQueueList {
                    objectName: "recommendationDrawerPlaylist"
                    listModel: Client.tracks.recommendations
                }
                Oran7DrawerQueueList {
                    objectName: "recommendationDrawerHistory"
                    emptyText: qsTranslate("Oran7Ui", "暂无播放历史")
                }
            }
        }
    }
}
