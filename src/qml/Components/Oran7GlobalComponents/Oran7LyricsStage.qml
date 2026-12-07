import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

// 歌词舞台：经典左黑胶唱机 + 右歌名信息与平滑歌词双栏布局；关闭黑胶后歌词优雅展开。
Item {
    id: root
    objectName: "lyricsStage"

    property string songTitle: ""
    property string artist: ""
    property string albumName: ""
    property string songIdentity: ""
    property url coverSource: ""
    property Item blurSource: null
    property bool playbackPlaying: false
    property bool vinylEnabled: true
    property string vinylStyle: "acrylic"
    property real vinylOpacity: 0.55
    property bool lyricDepthBlurEnabled: true
    property color accentColor: "#c3b5ec"
    property color lyricColor: "#ffffff"
    property color secondaryLyricColor: "#c7cedd"
    property int activeFontSize: Math.round(Math.max(18, Math.min(34, width / 38)))
    property int restingFontSize: Math.round(activeFontSize * 0.76)
    property real bottomClearance: 110
    property bool presentationActive: true
    property bool showHeader: true
    signal closeRequested()
    signal togglePlaybackRequested()

    readonly property font uiFont: typeof Oran7UiPreferences !== "undefined"
        ? Oran7UiPreferences.font : Qt.application.font
    readonly property real sideInset: Math.max(28, Math.min(56, width * 0.045))
    readonly property real spaciousness: Math.max(0, Math.min(1, (height - 480) / 160))
    readonly property real headerTop: 16 + 14 * spaciousness
    readonly property real headerHeight: 52 + 14 * spaciousness
    readonly property real contentTop: showHeader ? headerTop + headerHeight + 16 + 16 * spaciousness : 66
    readonly property real contentBottom: Math.min(bottomClearance, height * 0.22)
    readonly property bool showVinylPanel: vinylEnabled && width >= 720
    readonly property real splitX: Math.round(width * 0.48)
    readonly property real vinylDiameter: Math.max(220, Math.min(height * 0.50, width * 0.30, 356))
    readonly property real splitColumnX: splitX + 8
    readonly property real splitColumnWidth: Math.max(260, width - splitColumnX - sideInset)
    readonly property real leftColumnX: sideInset
    readonly property real leftColumnWidth: Math.min(Math.max(splitColumnWidth, 620), Math.max(260, width * 0.64 - sideInset))

    // 布局进度（1=左黑胶右歌词，0=无黑胶左歌词）与黑胶显隐进度（1=显示，0=隐藏），支持中断与反向平滑衔接。
    property bool _layoutInitialized: false
    property real layoutProgress: showVinylPanel ? 1.0 : 0.0
    property real vinylReveal: showVinylPanel ? 1.0 : 0.0

    readonly property real rightColumnX: leftColumnX + (splitColumnX - leftColumnX) * layoutProgress
    readonly property real rightColumnWidth: leftColumnWidth + (splitColumnWidth - leftColumnWidth) * layoutProgress

    Component.onCompleted: _layoutInitialized = true

    onShowVinylPanelChanged: {
        openVinylAnim.stop()
        closeVinylAnim.stop()
        if (!_layoutInitialized || !presentationActive) {
            layoutProgress = showVinylPanel ? 1.0 : 0.0
            vinylReveal = showVinylPanel ? 1.0 : 0.0
            return
        }
        if (showVinylPanel)
            openVinylAnim.start()
        else
            closeVinylAnim.start()
    }

    // 关闭黑胶：黑胶淡出的同时，歌词区平滑移至左侧，背景渐变同步切换为左暗右透（OutCubic, 500ms）
    ParallelAnimation {
        id: closeVinylAnim
        NumberAnimation {
            target: root
            property: "vinylReveal"
            to: 0.0
            duration: 500
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: root
            property: "layoutProgress"
            to: 0.0
            duration: 500
            easing.type: Easing.OutCubic
        }
    }

    // 打开黑胶：歌词区先平滑恢复到右侧原位（背景渐变同步切回），再淡入黑胶唱片（OutCubic, 500ms）
    SequentialAnimation {
        id: openVinylAnim
        NumberAnimation {
            target: root
            property: "layoutProgress"
            to: 1.0
            duration: 500
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: root
            property: "vinylReveal"
            to: 1.0
            duration: 500
            easing.type: Easing.OutCubic
        }
    }

    // 双栏模式（黑胶开启）渐变遮罩：左轻右深，保障右栏歌词清晰
    Rectangle {
        objectName: "lyricsStageScrim"
        anchors.fill: parent
        opacity: root.layoutProgress
        visible: opacity > 0.001
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.00; color: "#360b101d" }
            GradientStop { position: 0.44; color: "#6a0b101d" }
            GradientStop { position: 0.76; color: "#a60b101d" }
            GradientStop { position: 1.00; color: "#be0b101d" }
        }
    }

    // 纯歌词模式（黑胶关闭）渐变遮罩：左侧柔和暗底托起歌词，右侧保留轻度暗纱避免过亮割裂
    Rectangle {
        objectName: "lyricsStageLeftScrim"
        anchors.fill: parent
        opacity: 1.0 - root.layoutProgress
        visible: opacity > 0.001
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.00; color: "#9e0a0e1a" }
            GradientStop { position: 0.42; color: "#700a0e1a" }
            GradientStop { position: 0.72; color: "#400a0e1a" }
            GradientStop { position: 1.00; color: "#260a0e1a" }
        }
    }

    // 仅在独立展示（非 Workspace 宿主）时使用的内置顶栏
    Item {
        id: header
        visible: root.showHeader
        x: root.sideInset
        y: root.headerTop
        width: Math.max(0, root.width - root.sideInset * 2)
        height: root.headerHeight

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
                font.family: root.uiFont.family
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
                font.family: root.uiFont.family
                elide: Text.ElideRight
            }
            Label {
                width: parent.width
                text: root.artist
                visible: text.length > 0
                color: Qt.alpha(root.lyricColor, 0.56)
                font.pixelSize: 12
                font.family: root.uiFont.family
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

    // 左侧旋转黑胶唱机与顶部唱针摆臂（经典对称比例，顶部留足唱针空间）
    Oran7LyricsVinylDisc {
        id: vinylDisc
        visible: root.vinylReveal > 0.001 && root.width >= 720
        opacity: root.vinylReveal
        scale: 0.96 + 0.04 * root.vinylReveal
        width: root.vinylDiameter
        height: root.vinylDiameter
        x: Math.round(Math.max(36, (root.splitX - width) * 0.52))
        y: Math.round(Math.max(108, (root.height - root.contentBottom) * 0.55 - height * 0.5))
        coverSource: root.coverSource
        blurSource: root.blurSource
        playing: root.playbackPlaying
        presentationActive: root.presentationActive
        vinylStyle: root.vinylStyle
        vinylOpacity: root.vinylOpacity
        onTogglePlaybackRequested: root.togglePlaybackRequested()
    }

    // 右栏顶部曲目信息区（与下方歌词正文左对齐，视觉上稳重协调）
    Column {
        id: rightSongHeader
        objectName: "lyricsStageSongHeader"
        visible: !root.showHeader
        x: root.rightColumnX + 18
        y: Math.round(Math.max(76, root.height * 0.12))
        width: Math.max(0, root.rightColumnWidth - 18)
        spacing: 8

        Label {
            width: parent.width
            text: root.songTitle || qsTranslate("Oran7Ui", "纯音乐，请欣赏")
            color: root.lyricColor
            font.family: root.uiFont.family
            font.pixelSize: Math.max(22, Math.min(30, root.activeFontSize + 2))
            font.bold: true
            elide: Text.ElideRight
        }

        Flow {
            width: parent.width
            spacing: 18
            visible: root.albumName.length > 0 || root.artist.length > 0

            Label {
                visible: root.albumName.length > 0
                text: qsTranslate("Oran7Ui", "专辑：") + root.albumName
                color: Qt.alpha(root.lyricColor, 0.56)
                font.family: root.uiFont.family
                font.pixelSize: 13
                elide: Text.ElideRight
                width: Math.min(implicitWidth, rightSongHeader.width * 0.55)
            }

            Label {
                visible: root.artist.length > 0
                text: qsTranslate("Oran7Ui", "歌手：") + root.artist
                color: Qt.alpha(root.lyricColor, 0.56)
                font.family: root.uiFont.family
                font.pixelSize: 13
                elide: Text.ElideRight
                width: Math.min(implicitWidth, rightSongHeader.width * 0.55)
            }
        }
    }

    // 右栏歌词滚动列表（与曲目信息共享右栏宽裕空间，左侧 18px 留给当前行竖条指示器）
    Item {
        id: lyricArea
        objectName: "lyricsStageArea"
        x: root.rightColumnX
        y: root.showHeader ? root.contentTop : (rightSongHeader.y + rightSongHeader.height + 24)
        width: root.rightColumnWidth
        height: Math.max(0, root.height - y - root.contentBottom)

        Oran7LyricsView {
            id: stageLyrics
            objectName: "lyricsStageView"
            anchors.fill: parent
            stagePresentation: true
            presentationActive: root.presentationActive
            depthBlurEnabled: root.lyricDepthBlurEnabled
            mediaKey: root.songIdentity
            hightLight_LyricsColor: root.lyricColor
            deepLight_LyricsColor: root.secondaryLyricColor
            hightLight_LyricsFontSize: root.activeFontSize
            deepLight_LyricsFontSize: root.restingFontSize
        }
    }
}
