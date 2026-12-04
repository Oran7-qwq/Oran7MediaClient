import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

// 歌词舞台：背景气氛与内容分层，换歌不重建背景，不持有额外播放器或控制栏。
Item {
    id: root
    objectName: "lyricsStage"

    property string songTitle: ""
    property string artist: ""
    property string songIdentity: ""
    property color accentColor: "#c3b5ec"
    property color lyricColor: "#fff8ef"
    property color secondaryLyricColor: "#c7c1d3"
    property int activeFontSize: Math.round(Math.max(28, Math.min(48, width / 25)))
    property int restingFontSize: Math.round(activeFontSize * 0.74)
    property real bottomClearance: 110
    property bool presentationActive: true
    property bool showHeader: true
    signal closeRequested()

    readonly property real sideInset: Math.max(24, Math.min(100, width * 0.085))
    readonly property real spaciousness: Math.max(0, Math.min(1, (height - 480) / 160))
    readonly property real headerTop: 16 + 14 * spaciousness
    readonly property real headerHeight: 52 + 14 * spaciousness
    readonly property real contentTop: showHeader ? headerTop + headerHeight + 16 + 16 * spaciousness : 12
    readonly property real contentBottom: Math.min(bottomClearance, height * 0.26)

    // 共享磨砂背景仍由宿主采样；这里只叠加静态深紫灰的阅读遮罩。
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#d322202b" }
            GradientStop { position: 0.46; color: "#b71b1925" }
            GradientStop { position: 1; color: "#e5191922" }
        }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 0.7; color: Qt.alpha(root.accentColor, 0.055) }
            GradientStop { position: 1; color: "transparent" }
        }
    }

    Item {
        id: header
        visible: root.showHeader
        x: root.sideInset
        y: root.headerTop
        width: Math.max(0, root.width - root.sideInset * 2)
        height: root.headerHeight

        // 米白编号块呼应参考视频的页签，不占用歌词正文空间。
        Rectangle {
            id: sectionMark
            width: 74
            height: 30
            anchors.verticalCenter: parent.verticalCenter
            color: "#ece7dc"
            Rectangle {
                x: 4; y: 4; width: 25; height: 22
                color: "#302b38"
                Text {
                    anchors.centerIn: parent
                    text: "01"
                    font.pixelSize: 12
                    font.bold: true
                    color: "#f5efe4"
                }
            }
            Label {
                x: 35
                anchors.verticalCenter: parent.verticalCenter
                text: qsTranslate("Oran7Ui", "歌词")
                color: "#302b38"
                font.pixelSize: 13
                font.bold: true
                font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
            }
        }

        Column {
            anchors.left: sectionMark.right
            anchors.leftMargin: 20
            anchors.right: closeButton.left
            anchors.rightMargin: 18
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Label {
                objectName: "lyricsStageTitle"
                width: parent.width
                text: root.songTitle || qsTranslate("Oran7Ui", "纯音乐，请欣赏")
                color: root.lyricColor
                font.pixelSize: 20
                font.bold: true
                font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
                elide: Text.ElideRight
            }
            Label {
                width: parent.width
                text: root.artist
                visible: text.length > 0
                color: Qt.alpha(root.lyricColor, 0.56)
                font.pixelSize: 12
                font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
                elide: Text.ElideRight
            }
        }

        ToolButton {
            id: closeButton
            objectName: "lyricsStageClose"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: 40
            height: 40
            hoverEnabled: true
            Accessible.name: qsTranslate("Oran7Ui", "返回")
            onClicked: root.closeRequested()
            background: Rectangle {
                radius: 10
                color: closeButton.down ? Qt.alpha(root.accentColor, 0.22)
                                        : Qt.alpha(root.lyricColor, closeButton.hovered ? 0.12 : 0.04)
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

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width; height: 1
            color: Qt.alpha(root.lyricColor, 0.12)
            Rectangle { width: 74; height: 1; color: root.accentColor }
        }
    }

    Item {
        id: lyricArea
        objectName: "lyricsStageArea"
        x: root.sideInset
        y: root.contentTop
        width: Math.max(0, root.width - root.sideInset * 2)
        height: Math.max(0, root.height - y - root.contentBottom)

        Rectangle {
            x: 0; y: 0; width: 1; height: parent.height
            color: Qt.alpha(root.lyricColor, 0.06)
        }
        Rectangle {
            x: -1
            y: parent.height * stageLyrics.focusPosition - height / 2
            width: 3; height: 22; radius: 1.5
            color: root.accentColor
            opacity: stageLyrics.lineCount > 0 ? 0.85 : 0.25
            Behavior on opacity { NumberAnimation { duration: 250 } }
        }

        Oran7LyricsView {
            id: stageLyrics
            objectName: "lyricsStageView"
            anchors.left: parent.left
            anchors.leftMargin: Math.max(18, Math.min(32, (root.width - 460) / 10))
            anchors.right: parent.right
            anchors.rightMargin: Math.max(0, Math.min(32, (root.width - 540) / 4))
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            stagePresentation: true
            presentationActive: root.presentationActive
            mediaKey: root.songIdentity
            hightLight_LyricsColor: root.lyricColor
            deepLight_LyricsColor: root.secondaryLyricColor
            hightLight_LyricsFontSize: root.activeFontSize
            deepLight_LyricsFontSize: root.restingFontSize
        }
    }

    // 边角点阵与细线保持低对比，正文区域不铺额外卡片。
    Grid {
        anchors.right: parent.right
        anchors.rightMargin: root.sideInset
        y: root.height - root.contentBottom + 8
        columns: 7
        spacing: 5
        opacity: 0.18
        Repeater {
            model: 21
            Rectangle { width: 2; height: 2; color: root.accentColor }
        }
    }
}
