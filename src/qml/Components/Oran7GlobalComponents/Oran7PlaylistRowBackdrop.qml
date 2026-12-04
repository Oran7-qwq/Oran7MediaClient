import QtQuick
import QtQuick.Shapes as Shapes

// 同一列表的静态装饰只绘制普通、选中两份；动态高亮仍由各行负责。
Item {
    id: root
    required property var view
    property bool highlighted: false
    readonly property color surfaceColor: highlighted ? view.playlistSurfaceSelected : view.playlistSurface
    readonly property color backgroundInk: view.playlistBackgroundInk
    readonly property real utilityPanelX: view.rowUtilityPanelX
    readonly property real titleGuideEnd: view.rowTitleGuideEnd
    Shapes.Shape {
        anchors.fill: parent
        Shapes.ShapePath {
            strokeWidth: 0
            strokeColor: "transparent"
            // 同一自定义色在封面侧、正文区和操作区形成柔和层次，避免整块平涂。
            fillGradient: Shapes.LinearGradient {
                x1: 0; y1: 0
                x2: root.width; y2: root.height
                GradientStop {
                    position: 0
                    color: Qt.tint(root.surfaceColor, Qt.alpha(root.backgroundInk, 0.06))
                }
                GradientStop {
                    position: 0.40
                    color: root.surfaceColor
                }
                GradientStop {
                    position: 0.76
                    color: Qt.tint(root.surfaceColor, Qt.alpha(root.backgroundInk, 0.04))
                }
                GradientStop {
                    position: 1
                    color: Qt.tint(root.surfaceColor, Qt.alpha(root.backgroundInk, 0.09))
                }
            }
            startX: 0; startY: 0
            PathLine { x: root.width; y: 0 }
            PathLine { x: root.width; y: root.height }
            PathLine { x: 0; y: root.height }
            PathLine { x: 0; y: 0 }
        }
        // 右下分段轮廓与预览一致；仅作装饰，不改变内容和点击区域。
        Shapes.ShapePath {
            fillColor: "transparent"
            strokeColor: view.playlistDetail
            strokeWidth: 1
            startX: root.width - 170; startY: root.height - 1
            PathLine { x: root.width - 162; y: root.height - 7 }
            PathLine { x: root.width - 16; y: root.height - 7 }
            PathLine { x: root.width - 10; y: root.height - 1 }
        }
    }
    Shapes.Shape {
        // 封面底座与文字区错开，窄行高下也能看清结构。
        width: 102; height: parent.height
        Shapes.ShapePath {
            strokeColor: "transparent"
            fillColor: Qt.alpha(root.backgroundInk, 0.10)
            startX: 0; startY: 0
            PathLine { x: 102; y: 0 }
            PathLine { x: 90; y: root.height }
            PathLine { x: 0; y: root.height }
            PathLine { x: 0; y: 0 }
        }
    }
    Shapes.Shape {
        anchors.fill: parent
        // 操作区以反向斜切收边，中央正文区保持干净。
        Shapes.ShapePath {
            strokeColor: "transparent"
            fillColor: Qt.alpha(root.backgroundInk, 0.065)
            startX: root.utilityPanelX + 15; startY: 0
            PathLine { x: root.width; y: 0 }
            PathLine { x: root.width; y: root.height }
            PathLine { x: root.utilityPanelX - 3; y: root.height }
            PathLine { x: root.utilityPanelX + 15; y: 0 }
        }
        // 两条窄斜片形成结构过渡，避免大面积实心色块。
        Shapes.ShapePath {
            strokeColor: "transparent"
            fillColor: Qt.alpha(root.backgroundInk, 0.045)
            startX: root.utilityPanelX - 9; startY: 0
            PathLine { x: root.utilityPanelX - 3; y: 0 }
            PathLine { x: root.utilityPanelX - 21; y: root.height }
            PathLine { x: root.utilityPanelX - 27; y: root.height }
            PathLine { x: root.utilityPanelX - 9; y: 0 }
        }
    }
    Shapes.Shape {
        anchors.fill: parent
        // 断续轮廓与台阶线只沿上下边缘走线，正文不铺网格。
        Shapes.ShapePath {
            fillColor: "transparent"
            strokeColor: Qt.alpha(root.backgroundInk, 0.20)
            strokeWidth: 1
            startX: 110; startY: 2
            PathLine { x: 130; y: 2 }
            PathLine { x: 135; y: 5 }
            PathLine { x: root.titleGuideEnd - 18; y: 5 }
        }
        Shapes.ShapePath {
            fillColor: "transparent"
            strokeColor: Qt.alpha(root.backgroundInk, 0.14)
            strokeWidth: 1
            startX: 109; startY: root.height - 2
            PathLine { x: root.titleGuideEnd - 27; y: root.height - 2 }
            PathLine { x: root.titleGuideEnd - 21; y: root.height - 6 }
            PathLine { x: root.titleGuideEnd; y: root.height - 6 }
        }
        // 操作区顶部的折角色片，延续终末地式的分层工业面板。
        Shapes.ShapePath {
            strokeColor: "transparent"
            fillColor: Qt.alpha(view.playlistAccent, 0.15)
            startX: root.utilityPanelX + 17; startY: 1
            PathLine { x: root.utilityPanelX + 42; y: 1 }
            PathLine { x: root.utilityPanelX + 29; y: 12 }
            PathLine { x: root.utilityPanelX + 13; y: 12 }
            PathLine { x: root.utilityPanelX + 17; y: 1 }
        }
        // 右侧淡色折面留在时长后方，强化轮廓而不增加信息密度。
        Shapes.ShapePath {
            strokeColor: "transparent"
            fillColor: Qt.alpha(root.backgroundInk, 0.04)
            startX: root.width - 78; startY: 1
            PathLine { x: root.width - 60; y: 1 }
            PathLine { x: root.width - 36; y: root.height - 9 }
            PathLine { x: root.width - 54; y: root.height - 9 }
            PathLine { x: root.width - 78; y: 1 }
        }
    }
    Row {
        // 索引底边的装饰码条，不代表音质、音量或播放进度。
        x: 10; y: parent.height - 9
        height: 5; spacing: 3
        Repeater {
            model: 5
            Rectangle {
                required property int index
                width: index === 1 ? 3 : 1
                height: index % 2 === 0 ? 5 : 3
                anchors.bottom: parent.bottom
                color: Qt.alpha(root.backgroundInk, 0.26)
            }
        }
    }
    Item {
        // 小块点阵置于操作区上边缘，避开按钮、时长和歌曲文字。
        x: root.width - 104; y: 4
        width: 19; height: 7
        visible: root.width >= 500
        Repeater {
            model: 12
            Rectangle {
                required property int index
                x: (index % 4) * 5; y: Math.floor(index / 4) * 3
                width: 1; height: 1
                color: Qt.alpha(root.backgroundInk, 0.32)
            }
        }
    }
    Row {
        // 刻线只放在操作区底边，不进入歌名、作者和按钮的阅读区域。
        x: root.utilityPanelX + 22
        y: parent.height - 6
        height: 3
        spacing: 4
        Repeater {
            model: 8
            Rectangle {
                required property int index
                width: index % 4 === 0 ? 6 : 2
                height: index % 4 === 0 ? 3 : 1
                anchors.bottom: parent.bottom
                color: Qt.alpha(view.playlistAccent, 0.65)
            }
        }
    }
    // 新增强调色层沿边缘铺开，原有灰阶分区和装饰全部保留。
    Shapes.Shape {
        anchors.fill: parent
        // 折角旁补充一组实心短斜片，避开下方的操作按钮。
        Shapes.ShapePath {
            strokeColor: "transparent"
            fillColor: Qt.alpha(view.playlistAccent, 0.48)
            startX: root.utilityPanelX + 51; startY: 3
            PathLine { x: root.utilityPanelX + 55; y: 3 }
            PathLine { x: root.utilityPanelX + 51; y: 8 }
            PathLine { x: root.utilityPanelX + 47; y: 8 }
            PathLine { x: root.utilityPanelX + 51; y: 3 }
        }
        Shapes.ShapePath {
            strokeColor: "transparent"
            fillColor: Qt.alpha(view.playlistAccent, 0.30)
            startX: root.utilityPanelX + 59; startY: 3
            PathLine { x: root.utilityPanelX + 63; y: 3 }
            PathLine { x: root.utilityPanelX + 59; y: 8 }
            PathLine { x: root.utilityPanelX + 55; y: 8 }
            PathLine { x: root.utilityPanelX + 59; y: 3 }
        }
    }
    Row {
        x: 10; y: 3; spacing: 4
        Rectangle { width: 12; height: 2; color: Qt.alpha(view.playlistAccent, 0.65) }
        Rectangle { width: 4; height: 2; color: Qt.alpha(view.playlistAccent, 0.35) }
    }
    Rectangle {
        x: 112; y: parent.height - 4
        width: Math.max(0, root.titleGuideEnd - 148); height: 1
        color: Qt.alpha(view.playlistAccent, 0.38)
    }
    Rectangle {
        x: root.titleGuideEnd - 30; y: parent.height - 4
        width: 6; height: 1
        color: Qt.alpha(view.playlistAccent, 0.60)
    }
    Rectangle {
        x: root.titleGuideEnd - 12; y: parent.height - 9
        width: 3; height: 3; rotation: 45
        color: Qt.alpha(view.playlistAccent, 0.50)
    }
    Rectangle {
        x: parent.width - 5; y: 16
        width: 2; height: Math.max(0, parent.height - 34)
        color: Qt.alpha(view.playlistAccent, 0.35)
    }
    Rectangle {
        x: parent.width - 13; y: parent.height - 5
        width: 8; height: 2
        color: Qt.alpha(view.playlistAccent, 0.55)
    }
}
