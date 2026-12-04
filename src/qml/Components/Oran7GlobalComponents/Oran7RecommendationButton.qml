import QtQuick
import QtQuick.Controls
import QtQuick.Shapes as Shapes

Button {
    id: control
    property var queue
    property int mode: 0
    property color ink: "#fef2e8"
    property color accent: "#ff9c6e"
    property color surface: "#202735"
    readonly property var modes: [0, 3, 4, 5, 6]
    readonly property var titles: [qsTranslate("Oran7Ui", "关闭推荐"), qsTranslate("Oran7Ui", "心动模式"),
        qsTranslate("Oran7Ui", "私人漫游"), qsTranslate("Oran7Ui", "熟悉模式"), qsTranslate("Oran7Ui", "探索模式")]
    readonly property var descriptions: [qsTranslate("Oran7Ui", "回到原列表，沿用播放顺序"),
        qsTranslate("Oran7Ui", "以当前网易云歌曲为种子，延续相近风格"),
        qsTranslate("Oran7Ui", "按个人口味持续推荐，无需先选择歌曲"),
        qsTranslate("Oran7Ui", "偏向熟悉的音乐，重温合口味的旋律"),
        qsTranslate("Oran7Ui", "探索更多音乐，不保证全部为未听歌曲")]
    objectName: "recommendationButton"
    readonly property bool popupOpen: menu.visible
    implicitWidth: 44
    implicitHeight: 44
    padding: 0
    hoverEnabled: true
    text: mode >= 3 ? titles[modes.indexOf(mode)] : qsTranslate("Oran7Ui", "网易云推荐")
    onClicked: menu.open()
    onVisibleChanged: if (!visible) menu.close()
    background: Rectangle {
        radius: 7
        color: Qt.alpha(control.accent, control.mode >= 3 || control.popupOpen
            ? 0.26 : control.hovered || control.visualFocus ? 0.13 : 0)
        Behavior on color { ColorAnimation { duration: 160 } }
    }
    contentItem: Item {
        readonly property color glyphColor: control.mode >= 3 || control.popupOpen || control.hovered
            ? control.accent : control.ink
        Rectangle {
            anchors.centerIn: parent
            width: 20; height: 20; radius: width / 2
            color: "transparent"
            border.width: 1.5
            border.color: parent.glyphColor
            antialiasing: true
        }
        Shapes.Shape {
            anchors.centerIn: parent
            width: 22; height: 22
            preferredRendererType: Shapes.Shape.CurveRenderer
            Shapes.ShapePath {
                fillColor: control.contentItem.glyphColor
                strokeColor: "transparent"
                startX: 16.5; startY: 5.5
                PathLine { x: 13.5; y: 13.5 }
                PathLine { x: 5.5; y: 16.5 }
                PathLine { x: 8.5; y: 8.5 }
                PathLine { x: 16.5; y: 5.5 }
            }
        }
    }
    ToolTip.visible: hovered && !menu.visible
    ToolTip.delay: 500
    ToolTip.text: queue && queue.recommendationError ? qsTranslate("Oran7Ui", queue.recommendationError) : control.text
    Popup {
        id: menu
        objectName: "recommendationPopup"
        parent: Overlay.overlay
        width: Math.min(326, parent ? parent.width - 32 : 326)
        height: Math.min(402, parent ? parent.height - 32 : 402)
        x: parent ? Math.max(16, Math.min(control.mapToItem(parent, 0, 0).x, parent.width - width - 16)) : 0
        y: parent ? Math.max(16, Math.min(control.mapToItem(parent, 0, 0).y - height - 8, parent.height - height - 16)) : 0
        padding: 10
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        transformOrigin: Item.Bottom
        background: Oran7RecommendationSurface {
            surfaceColor: control.surface
            sourceTrackingPosition: Qt.point(menu.x, menu.y)
        }
        contentItem: Column {
            spacing: 8
            Text { text: qsTranslate("Oran7Ui", "网易云推荐"); color: control.ink; font.bold: true; font.pixelSize: 14; height: 24 }
            ListView {
                width: parent.width; height: Math.max(0, menu.availableHeight - 78)
                clip: true; model: control.modes; spacing: 4
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: ItemDelegate {
                    id: option
                    required property int index
                    objectName: "recommendationOption" + control.modes[index]
                    width: ListView.view.width; height: 52
                    hoverEnabled: true
                    onClicked: {
                        if (control.queue && control.queue.selectRecommendation(control.modes[index])) menu.close()
                    }
                    background: Rectangle {
                        radius: 8
                        color: Qt.alpha(control.accent, control.mode === control.modes[option.index] ? 0.20 : option.hovered ? 0.10 : 0)
                        Behavior on color { ColorAnimation { duration: 130 } }
                    }
                    contentItem: Column {
                        spacing: 4
                        Text {
                            width: parent.width; text: control.titles[option.index]
                            color: control.mode === control.modes[option.index] ? control.accent : control.ink
                            font.pixelSize: 13; font.bold: true; elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width; text: control.descriptions[option.index]
                            color: Qt.alpha(control.ink, 0.68); font.pixelSize: 11; elide: Text.ElideRight
                        }
                    }
                }
            }
            Text {
                width: parent.width; height: 38; wrapMode: Text.Wrap
                text: !control.queue ? "" : control.queue.recommendationError
                    ? qsTranslate("Oran7Ui", control.queue.recommendationError)
                    : control.queue.recommendationBusy ? qsTranslate("Oran7Ui", "正在加载推荐…")
                    : qsTranslate("Oran7Ui", "点击模式开始推荐，可在推荐列表中选歌")
                color: Qt.alpha(control.ink, 0.7); font.pixelSize: 11
            }
        }
        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160 }
                NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: 210; easing.type: Easing.OutCubic }
            }
        }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 110 } }
    }
}
