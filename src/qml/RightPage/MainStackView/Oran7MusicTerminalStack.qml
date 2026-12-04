import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes as Shapes
import "../../Components/Oran7GlobalComponents"

Item {
    id: root
    property string __stack__: "MusicTerminalStack"
    property var qqAccountSession: null
    property var qqMusicService: null
    property var qqLikedModel: null
    property var qqSearchModel: null
    property real bottomOverlayInset: 0

    readonly property bool isActive: StackView.status === StackView.Active
    property int presentedProvider: 0
    readonly property bool presentationReady: providerTabs.currentIndex === presentedProvider
        && (presentedProvider === neteaseIndex ? neteasePage.presentationReady
            : qqPage.status === Loader.Ready && qqPage.item.presentationReady)
    readonly property int neteaseIndex: 0
    readonly property int qqIndex: 1
    readonly property font uiFont: typeof Oran7UiPreferences !== "undefined"
        ? Oran7UiPreferences.font : Qt.application.font
    readonly property real providerHeaderInset: providerTabs.width + providerTabs.anchors.rightMargin + 12
    Accessible.name: qsTranslate("Oran7Ui", "集成音乐终端")

    function openNeteaseLogin() {
        providerTabs.setCurrentIndex(neteaseIndex)
        neteasePage.openLogin()
    }

    function prepareProvider() {
        if (!visible) return
        const index = providerTabs.currentIndex
        if (providerWarmup.warming && providerWarmup.target !== (index === neteaseIndex ? neteasePage : qqPage))
            providerWarmup.cancel()
        if (index === presentedProvider) return
        if (index === qqIndex && qqPage.status !== Loader.Ready) return
        const page = index === neteaseIndex ? neteasePage : qqPage
        if (page.presentationReady === false || (index === qqIndex && qqPage.item.presentationReady === false)) {
            if (!providerWarmup.warming) providerWarmup.prepare(page)
        } else {
            presentedProvider = index
        }
    }
    onVisibleChanged: {
        if (visible) Qt.callLater(prepareProvider)
        else providerWarmup.cancel()
    }
    Oran7PageWarmup {
        id: providerWarmup
        onReady: page => {
            const index = page === neteasePage ? root.neteaseIndex : root.qqIndex
            if (providerTabs.currentIndex === index) root.presentedProvider = index
            else root.prepareProvider()
        }
    }

    TabBar {
        id: providerTabs
        objectName: "musicTerminalProviderTabs"
        readonly property real slant: Math.min(availableHeight * 0.27, width * 0.08)
        // 页签与搜索栏共用首行。
        anchors.top: parent.top
        anchors.topMargin: 7
        anchors.right: parent.right
        anchors.rightMargin: 24
        z: 2
        width: Math.min(280, Math.floor(root.width * 0.43))
        height: 38
        padding: 3
        // 两个固定页签共用坐标，切换主栈时不依赖 ListView 重新布局。
        spacing: 0
        contentWidth: availableWidth
        contentHeight: availableHeight
        contentItem: Item {
            Repeater { model: providerTabs.contentModel }
        }
        background: Item {
            Shapes.Shape {
                id: tabSurface
                anchors.fill: parent
                anchors.margins: providerTabs.padding
                preferredRendererType: Shapes.Shape.CurveRenderer

                // 连续底板覆盖斜边抗锯齿处的半透明像素。
                Shapes.ShapePath {
                    fillColor: "#ffffff"
                    strokeWidth: -1
                    startX: providerTabs.slant
                    startY: 0
                    PathLine { x: tabSurface.width; y: 0 }
                    PathLine { x: tabSurface.width - providerTabs.slant; y: tabSurface.height }
                    PathLine { x: 0; y: tabSurface.height }
                    PathLine { x: providerTabs.slant; y: 0 }
                }
            }
        }

        // 首次进入 QQ 才创建页面，之后保留实例和各自的列表状态。
        onCurrentIndexChanged: {
            if (currentIndex === root.qqIndex)
                qqPage.active = true
            root.prepareProvider()
        }

        Oran7ProviderTab {
            id: neteaseTab
            objectName: "musicTerminalNeteaseTab"
            text: qsTranslate("Oran7Ui", "网易云音乐")
            iconGlyph: Oran7NetEaseMusicGlyph {}
        }
        Oran7ProviderTab {
            objectName: "musicTerminalQQTab"
            x: neteaseTab.width - providerTabs.slant
            text: qsTranslate("Oran7Ui", "QQ 音乐")
            showRightEdge: true
            icon.source: "qrc:/image/oran7_qq_music.svg"
        }
    }

    Item {
        anchors.fill: parent

        Oran7NetEaseMusicStack {
            id: neteasePage
            anchors.fill: parent
            visible: root.presentedProvider === root.neteaseIndex
                || (providerWarmup.warming && providerWarmup.target === neteasePage)
            enabled: root.presentedProvider === root.neteaseIndex
            objectName: "musicTerminalNeteasePage"
            providerHeaderInset: root.providerHeaderInset
            bottomOverlayInset: root.bottomOverlayInset
            isActive: root.isActive && root.presentedProvider === root.neteaseIndex
        }
        Loader {
            id: qqPage
            anchors.fill: parent
            visible: root.presentedProvider === root.qqIndex
                || (providerWarmup.warming && providerWarmup.target === qqPage)
            enabled: root.presentedProvider === root.qqIndex
            readonly property bool presentationReady: status === Loader.Ready && item.presentationReady
            objectName: "musicTerminalQQLoader"
            active: false
            asynchronous: true
            onStatusChanged: if (status === Loader.Ready) root.prepareProvider()
            sourceComponent: Oran7QQMusicStack {
                objectName: "musicTerminalQQPage"
                providerHeaderInset: root.providerHeaderInset
                bottomOverlayInset: root.bottomOverlayInset
                isActive: root.isActive && root.presentedProvider === root.qqIndex
                accountSession: root.qqAccountSession
                musicService: root.qqMusicService
                likedModel: root.qqLikedModel
                searchModel: root.qqSearchModel
            }
        }
    }

    component Oran7ProviderTab: TabButton {
        id: tab
        property Component iconGlyph
        property bool showRightEdge: false
        readonly property color edgeColor: visualFocus ? "#4c4c58" : "#81818b"
        hoverEnabled: true
        containmentMask: slantedFrame
        padding: 0
        leftPadding: 9
        rightPadding: 13
        width: (providerTabs.availableWidth + providerTabs.slant) / 2
        height: providerTabs.availableHeight
        font.family: root.uiFont.family
        font.pixelSize: Math.max(12, Math.min(14, root.uiFont.pixelSize))
        font.bold: checked
        ToolTip.visible: hovered && providerName.truncated
        ToolTip.delay: 650
        ToolTip.text: tab.text

        contentItem: RowLayout {
            spacing: 6
            Item {
                implicitWidth: 16
                implicitHeight: 16
                Loader {
                    anchors.fill: parent
                    sourceComponent: tab.iconGlyph ?? imageGlyph
                    Component {
                        id: imageGlyph
                        Image {
                            source: tab.icon.source
                            sourceSize: Qt.size(16, 16)
                            fillMode: Image.PreserveAspectFit
                        }
                    }
                }
            }
            Text {
                id: providerName
                objectName: "musicTerminalProviderName"
                Layout.fillWidth: true
                text: tab.text
                font: tab.font
                color: tab.checked ? "#222229" : "#393940"
                elide: Text.ElideRight
            }
        }
        background: Shapes.Shape {
            id: slantedFrame
            readonly property real slant: providerTabs.slant
            readonly property real edgeWidth: 1.25
            preferredRendererType: Shapes.Shape.CurveRenderer
            containsMode: Shapes.Shape.FillContains

            Shapes.ShapePath {
                fillColor: tab.checked ? "#dedee4" : tab.hovered ? "#f0f0f3" : "#ffffff"
                strokeWidth: -1
                Behavior on fillColor { ColorAnimation { duration: 150 } }

                startX: slantedFrame.slant
                startY: 0
                PathLine { x: slantedFrame.width; y: 0 }
                PathLine { x: slantedFrame.width - slantedFrame.slant; y: slantedFrame.height }
                PathLine { x: 0; y: slantedFrame.height }
                PathLine { x: slantedFrame.slant; y: 0 }
            }
            Shapes.ShapePath {
                fillColor: "transparent"
                strokeColor: tab.edgeColor
                strokeWidth: slantedFrame.edgeWidth
                capStyle: Shapes.ShapePath.FlatCap
                startX: slantedFrame.slant + strokeWidth / 2
                startY: 0
                PathLine { x: slantedFrame.edgeWidth / 2; y: slantedFrame.height }
            }
            Shapes.ShapePath {
                fillColor: "transparent"
                strokeColor: tab.showRightEdge ? tab.edgeColor : "transparent"
                strokeWidth: slantedFrame.edgeWidth
                capStyle: Shapes.ShapePath.FlatCap
                startX: slantedFrame.width - strokeWidth / 2
                startY: 0
                PathLine {
                    x: slantedFrame.width - slantedFrame.slant - slantedFrame.edgeWidth / 2
                    y: slantedFrame.height
                }
            }
        }
    }
}
