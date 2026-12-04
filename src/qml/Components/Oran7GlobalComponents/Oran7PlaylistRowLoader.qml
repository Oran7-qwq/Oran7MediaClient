import QtQuick

// ListView 只同步创建行尺寸与模型入口，实际控件由孵化器分帧装载。
Loader {
    id: rowLoader
    required property var model
    required property int index
    required property var view
    required property var listView
    required property var reorderController
    property bool animationEnabled: true
    property bool pooled: false
    property bool revealed: false
    readonly property bool revealReady: status === Loader.Ready && item && item.decorationReady
    onRevealReadyChanged: if (revealReady && !pooled) requestReveal()
    onVisibleChanged: if (visible && revealReady) requestReveal()
    function requestReveal() {
        if (listView.initialRevealPending) listView.scheduleRowReveal()
        else reveal(false)
    }
    function reveal(animate) {
        if (pooled || !revealReady) return
        revealed = true
        if (animate) item.animateIn()
    }
    function completeForViewport() {
        if (pooled || view.interactiveResizing) return
        if (status === Loader.Loading) {
            asynchronous = false
            asynchronous = true
        }
        if (item && !item.decorationReady) item.completeDecoration()
        if (revealReady) requestReveal()
    }
    readonly property bool matchesQuery: view.matchesSearch(model.music_name, model.music_artist, model.music_album)
    readonly property var dragHandleItem: item ? item.dragHandleItem : null
    readonly property var playHandleItem: item ? item.playHandleItem : null
    readonly property bool dragIconHovered: item ? item.dragIconHovered : false
    readonly property bool hovered: item ? item.hovered : false
    readonly property real hoverProgress: item ? item.hoverProgress : 0
    readonly property real highlightProgress: item ? item.highlightProgress : 0
    readonly property string itemTitle: model.music_name
    width: view.rowWidth
    height: matchesQuery ? view.elementRectangleHeight : 0
    visible: matchesQuery && !pooled
    opacity: revealed ? 1 : 0
    enabled: revealed
    asynchronous: true
    // 同一模型内保留池中已创建的行，避免滚动时反复销毁和孵化。
    active: true
    sourceComponent: Oran7PlaylistDelegate {
        view: rowLoader.view
        listView: rowLoader.listView
        reorderController: rowLoader.reorderController
        model: rowLoader.model
        index: rowLoader.index
        listPositionY: rowLoader.y
        entryRevealed: rowLoader.revealed
        animationEnabled: rowLoader.animationEnabled
    }
    ListView.onPooled: {
        pooled = true
        revealed = false
        // 已完成的行继续复用，未完成的孵化在模型上下文仍有效时取消。
        if (status === Loader.Loading) active = false
        else if (item) item.enterPool()
    }
    ListView.onReused: {
        pooled = false
        active = true
        if (item) item.leavePool()
        if (revealReady) requestReveal()
    }
    onLoaded: {
        if (pooled) item.enterPool()
        listView.queueHoverUpdate()
    }
}
