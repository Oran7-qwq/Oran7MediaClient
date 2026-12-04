import QtQuick

MouseArea {
    id: root
    property bool canDragDock: false
    property bool draggingDock: false
    property real pressSceneX: 0
    signal dockDragStarted(real sceneX)
    signal dockDragMoved(real sceneX)
    signal dockDragEnded()

    // 从按下开始独占本次手势，底层的封面墙不能同时取得被动抓取。
    acceptedButtons: canDragDock ? Qt.LeftButton : Qt.AllButtons
    preventStealing: true
    hoverEnabled: canDragDock
    cursorShape: draggingDock ? Qt.ClosedHandCursor : canDragDock ? Qt.OpenHandCursor : Qt.ArrowCursor

    onPressed: mouse => {
        if (canDragDock) pressSceneX = mapToItem(null, mouse.x, mouse.y).x
    }
    onPositionChanged: mouse => {
        if (!canDragDock || !pressed) return
        const sceneX = mapToItem(null, mouse.x, mouse.y).x
        if (!draggingDock) {
            if (Math.abs(sceneX - pressSceneX) <= Qt.styleHints.startDragDistance) return
            draggingDock = true
            dockDragStarted(pressSceneX)
        }
        dockDragMoved(sceneX)
    }
    function finishDrag() {
        if (!draggingDock) return
        draggingDock = false
        dockDragEnded()
    }
    onReleased: finishDrag()
    onCanceled: finishDrag()
}
