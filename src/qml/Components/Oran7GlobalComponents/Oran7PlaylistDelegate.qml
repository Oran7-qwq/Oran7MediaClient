import QtQuick
import QtQuick.Shapes as Shapes
import QtQuick.Controls
import QtQuick.Dialogs
import Qt5Compat.GraphicalEffects
import "../../Basic"
import Client 1.0

import Oran7UI.Impl

Rectangle {
    required property var view
    required property var listView
    required property var reorderController
    required property var model
    required property int index
    property real listPositionY: y
    readonly property bool decorationReady: decorationLoader.status === Loader.Ready

    id: playlistItem
    objectName: "playlistRow"

    readonly property bool matchesQuery: view.matchesSearch(model.music_name, model.music_artist, model.music_album)
    property bool pooled: false
    height: matchesQuery ? view.elementRectangleHeight : 0
    visible: matchesQuery
    width: view.rowWidth
    color: "transparent"
    radius: view.simplifiedPresentation ? 8 : 0
    readonly property bool highlighted: view.isMultiSelected ? model.isSelected === true : itemIsSelected
    readonly property bool hovered: !view.isMultiSelected && itemIsHovered
    // 轮廓和图标共用同一悬停进度；中途移出直接从当前值回退。
    property real hoverProgress: 0
    onHoveredChanged: updateHover()
    function updateHover() {
        if (pooled) return
        hoverAnimation.stop()
        if (listView.hoverSuspended) hoverProgress = hovered ? 1 : 0
        else if (hoverProgress !== (hovered ? 1 : 0)) {
            hoverAnimation.to = hovered ? 1 : 0
            hoverAnimation.duration = hovered ? 180 : 260
            hoverAnimation.restart()
        }
    }
    NumberAnimation {
        id: hoverAnimation
        target: playlistItem
        property: "hoverProgress"
        to: 0
        duration: 180
        easing.type: Easing.OutCubic
    }
    Connections {
        target: listView
        enabled: !playlistItem.pooled
        function onHoverSuspendedChanged() {
            playlistItem.updateHover()
            playlistItem.updateHighlight()
        }
    }
    // 底层使用 OutQuart 先铺开，顶层使用 InOutQuart 延后跟进，中段速度变化更明显。
    // 顶层首尾速度归零，增强加速感的同时保留平滑落位；指数可在 3～4 间微调。
    // 遮罩盖回强调色，仅留下窄斜边；两层错位形成先展开再收窄的拖尾，退场反向。
    readonly property bool highlightOpen: highlighted || hovered
    property real highlightProgress: 0
    readonly property int highlightEasingPower: 4
    readonly property real highlightBaseProgress: 1 - Math.pow(1 - highlightProgress, highlightEasingPower)
    readonly property real highlightAccentTime: Math.max(0, Math.min(1, (highlightProgress - 0.10) / 0.90))
    readonly property real highlightAccentProgress: highlightAccentTime < 0.5
        ? Math.pow(2 * highlightAccentTime, highlightEasingPower) / 2
        : 1 - Math.pow(2 * (1 - highlightAccentTime), highlightEasingPower) / 2
    readonly property real highlightEdgeWidth: 4
    onHighlightOpenChanged: updateHighlight()
    function updateHighlight() {
        if (pooled) return
        highlightAnimation.stop()
        if (listView.hoverSuspended) {
            // 滚动不逐行播放进退场；实际命中行和选中行保持完整高亮。
            highlightProgress = highlightOpen ? 1 : 0
            return
        }
        if (highlightProgress === (highlightOpen ? 1 : 0)) return
        highlightAnimation.to = highlightOpen ? 1 : 0
        // 中途反向只运行剩余路程，避免反复悬停时每次都用完整时长慢慢挪动。
        highlightAnimation.duration = Math.max(1, Math.round((highlightOpen ? 420 : 320)
            * Math.abs(highlightAnimation.to - highlightProgress)))
        highlightAnimation.restart()
    }
    NumberAnimation {
        id: highlightAnimation
        target: playlistItem
        property: "highlightProgress"
        to: 0
        duration: 420
        easing.type: Easing.Linear
    }
    function blendColor(from, to, amount) {
        return Qt.rgba(from.r + (to.r - from.r) * amount,
                       from.g + (to.g - from.g) * amount,
                       from.b + (to.b - from.b) * amount,
                       from.a + (to.a - from.a) * amount)
    }
    // 静态底图不再随 hover 每帧更新渐变、路径和离屏纹理。
    readonly property color surfaceColor: highlighted ? view.playlistSurfaceSelected : view.playlistSurface
    readonly property real actionsWidth: view.rowActionsWidth
    readonly property real durationX: width - 72
    readonly property real actionsX: view.rowActionsX
    readonly property real utilityPanelX: view.rowUtilityPanelX
    // 背景明暗细节来自原版对比色，修改文字颜色不会顺带给卡片染色。
    readonly property color backgroundInk: view.playlistBackgroundInk
    // 图标沿用原纹理的透明度染色；明亮色带上加深、暗色带上提亮。
    readonly property bool actionAccentIsLight: view.playlistAccent.r * 0.2126
        + view.playlistAccent.g * 0.7152 + view.playlistAccent.b * 0.0722 > 0.58
    readonly property color actionHoverColor: blendColor(view.playlistAccent,
        actionAccentIsLight ? Qt.rgba(0, 0, 0, 1) : Qt.rgba(1, 1, 1, 1),
        actionAccentIsLight ? 0.68 : 0.88)
    readonly property bool showAlbum: width >= 660
    readonly property real albumX: view.rowAlbumX
    readonly property real titleEnd: view.rowTitleEnd
    readonly property real titleGuideEnd: view.rowTitleGuideEnd
    readonly property string rowNumber: (itemIndex + 1 < 10 ? "0" : "") + (itemIndex + 1)
    // 控制器借用真实手柄几何，避免布局调整后命中区域仍停留在旧列坐标。
    readonly property alias dragHandleItem: dragIcon
    readonly property alias playHandleItem: playIconBtnMouseArea
    readonly property bool playIconHovered: !pooled && listView.playHoveredIndex === index
    readonly property bool dragIconHovered: !pooled && listView.dragHoveredIndex === index

    // 轻量行先接入模型，复杂装饰由 QML 孵化器分帧创建。
    function completeDecoration() {
        if (decorationLoader.status !== Loader.Loading) return
        decorationLoader.asynchronous = false
        decorationLoader.asynchronous = true
    }
    Loader {
        id: decorationLoader
        objectName: "playlistDecorationLoader"
        anchors.fill: parent
        asynchronous: true
        sourceComponent: view.simplifiedPresentation ? simpleBackground : decoratedBackground
    }
    Component {
        id: simpleBackground
        Rectangle {
            objectName: "playlistSimpleBackground"
            anchors.fill: parent
            radius: playlistItem.radius
            antialiasing: true
            readonly property color tint: Qt.tint(playlistItem.surfaceColor,
                Qt.alpha(view.playlistAccent, playlistItem.hoverProgress * 0.05))
            color: Qt.alpha(tint, tint.a * view.playlistBackgroundOpacity)
            border.width: 1
            border.color: playlistItem.blendColor(view.playlistDetail, view.playlistAccent,
                playlistItem.highlighted ? 0.70 : playlistItem.hoverProgress * 0.45)
            // 保留原版封面、波形和主题强调色，背景只留下克制的高亮与轮廓。
            Rectangle {
                objectName: "playlistSimpleAccent"
                x: 5; y: 8
                width: 3; height: parent.height - 16
                radius: 1.5
                color: view.playlistAccent
                opacity: playlistItem.highlighted ? 1 : 0.25 + playlistItem.hoverProgress * 0.4
            }
            Rectangle {
                x: playlistItem.utilityPanelX
                y: 6
                width: Math.max(0, parent.width - x - 6)
                height: parent.height - 12
                radius: 4
                color: view.playlistAccent
                opacity: playlistItem.highlightProgress * 0.14
            }
        }
    }
    Component {
        id: decoratedBackground
        Item {
            anchors.fill: parent
            Item {
                id: backgroundLayers
                objectName: "playlistBackgroundLayers"
                anchors.fill: parent
                opacity: view.playlistBackgroundOpacity
                layer.enabled: opacity > 0 && opacity < 1 && rowBlur.visible && rowBlur.active
                layer.textureSize: view.backgroundLayerSize(height)
            }

            Loader {
                id: rowBlur
                objectName: "playlistRowBlur"
                parent: backgroundLayers
                z: -1
                anchors.fill: parent
                active: view.playlistBlurTexture !== null && playlistItem.matchesQuery
                visible: active && !playlistItem.pooled
                    && playlistItem.listPositionY + playlistItem.height > listView.contentY
                    && playlistItem.listPositionY < listView.contentY + listView.viewportHeight
                sourceComponent: Oran7PlaylistBlurSlice {
                    source: view.playlistBlurTexture
                    sourcePosition: Qt.point(view.playlistBlurOrigin.x + listView.x + playlistItem.x - listView.contentX,
                                             view.playlistBlurOrigin.y + listView.y + playlistItem.listPositionY - listView.contentY)
                }
            }

            Oran7PlaylistBlurSlice {
                id: staticBackdrop
                objectName: "playlistStaticBackdrop"
                parent: backgroundLayers
                anchors.fill: parent
                opacity: rowBlur.item ? view.playlistBlurTintOpacity : 1
                source: playlistItem.highlighted ? view.selectedRowBackdrop : view.normalRowBackdrop
            }
            Item {
                id: highlightViewport
                objectName: "playlistHighlightViewport"
                // 选中与悬停反馈在背景合成之后绘制，磨砂开关和背景透明度都不会盖住它。
                x: playlistItem.utilityPanelX - 27
                width: Math.max(0, playlistItem.width - x)
                height: parent.height
                clip: true
                visible: playlistItem.highlightProgress > 0
                // 下层使用浅强调色，上层使用浓强调色；颜色各自成面，保持清晰的遮挡关系。
                // 两层只平移缓存纹理；文字、操作按钮与整行静态底图保持固定。
                Item {
                    objectName: "playlistHighlightBase"
                    width: parent.width; height: parent.height
                    x: (width + 2) * (1 - playlistItem.highlightBaseProgress)
                    layer.enabled: true
                    layer.smooth: true
                    Shapes.Shape {
                        anchors.fill: parent
                        // CurveRenderer 对斜边进行解析抗锯齿，缓存纹理平移使用线性采样。
                        preferredRendererType: Shapes.Shape.CurveRenderer
                        Shapes.ShapePath {
                            strokeColor: "transparent"
                            fillColor: Qt.tint(Qt.rgba(playlistItem.surfaceColor.r, playlistItem.surfaceColor.g,
                                playlistItem.surfaceColor.b, 1), Qt.alpha(view.playlistAccent,
                                view.playlistColorMode === "Light" ? (playlistItem.highlighted ? 0.50 : 0.30)
                                                                  : (playlistItem.highlighted ? 0.36 : 0.22)))
                            startX: 30; startY: 0
                            PathLine { x: highlightViewport.width; y: 0 }
                            PathLine { x: highlightViewport.width; y: highlightViewport.height }
                            PathLine { x: 12; y: highlightViewport.height }
                            PathLine { x: 30; y: 0 }
                        }
                    }
                }
                Item {
                    objectName: "playlistHighlightAccent"
                    width: parent.width; height: parent.height
                    x: (width + 2) * (1 - playlistItem.highlightAccentProgress) + playlistItem.highlightEdgeWidth
                    layer.enabled: true
                    layer.smooth: true
                    Shapes.Shape {
                        anchors.fill: parent
                        preferredRendererType: Shapes.Shape.CurveRenderer
                        Shapes.ShapePath {
                            strokeColor: "transparent"
                            // 上层保留完整强调色，下层的浅色只在错位拖尾与稳定窄边处露出。
                            fillColor: view.playlistAccent
                            startX: 30; startY: 0
                            PathLine { x: highlightViewport.width - playlistItem.highlightEdgeWidth; y: 0 }
                            PathLine { x: highlightViewport.width - playlistItem.highlightEdgeWidth; y: highlightViewport.height }
                            PathLine { x: 12; y: highlightViewport.height }
                            PathLine { x: 30; y: 0 }
                        }
                    }
                }
            }
            Shapes.Shape {
                anchors.fill: parent
                opacity: playlistItem.hoverProgress * 0.32
                visible: opacity > 0.001
                Shapes.ShapePath {
                    fillColor: Qt.alpha(view.playlistAccent, 0.08)
                    strokeColor: view.playlistAccent
                    strokeWidth: 1
                    startX: 1; startY: 1
                    PathLine { x: playlistItem.width - 1; y: 1 }
                    PathLine { x: playlistItem.width - 1; y: playlistItem.height - 1 }
                    PathLine { x: 1; y: playlistItem.height - 1 }
                    PathLine { x: 1; y: 1 }
                }
            }
            Rectangle {
                width: playlistItem.itemIsPlaying || playlistItem.highlighted ? 3 : 1
                height: parent.height - 12; y: 6
                color: playlistItem.itemIsPlaying || playlistItem.highlighted ? view.playlistAccent
                    : playlistItem.blendColor(view.playlistDetail, view.playlistAccent, playlistItem.hoverProgress * 0.70)
            }
            Rectangle {
                x: 50; y: parent.height - 4
                width: playlistItem.itemIsPlaying ? 48 : 18; height: 2
                color: playlistItem.itemIsPlaying ? view.playlistAccent : Qt.alpha(view.playlistAccent, 0.60)
            }
            Rectangle {
                x: 74; y: parent.height - 4; width: 3; height: 2
                color: Qt.alpha(view.playlistAccent, 0.60)
                visible: !playlistItem.itemIsPlaying
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 7
                anchors.bottom: parent.bottom; anchors.bottomMargin: -3
                text: playlistItem.rowNumber
                font.pixelSize: parent.height - 9; font.bold: true
                color: playlistItem.backgroundInk; opacity: 0.065 + playlistItem.hoverProgress * 0.025
            }

        }
    }

    property int itemIndex: model.index
    property string itemIcon: model.icon
    property string itemTitle: model.music_name
    property string itemArtist: model.music_artist
    property string itemAlbum: model.music_album
    property string itemDuration: model.timesize
    property string itemFilepath: model.filepath
    property bool itemIsVip: model.isVip === true
    property var itemSongId: model.songId ? model.songId : 0
    // 成员关系由 C++ 模型同步，无需逐行遍历其他列表。
    property bool itemIsLoved: model.isLiked === true
    property bool itemIsIntegrated: view.showIntegrateButton && model.isIntegrated === true
    property string itemUrl: model.url ? model.url : ""
    readonly property bool needsAnimateIn: model.needsAnimateIn === true

    property bool itemIsSelected: model.index === listView.itemSelected_index //bind
    property bool itemIsHovered: model.index === listView.itemHovered_index //bind
    property bool itemIsPlaying: model.index === listView.playingIndex //bind

    // --- item opacity Animation ---
    property bool animationEnabled: true
    property bool isAnimating: false
    property bool entryAnimationReady: false
    required property bool entryRevealed
    readonly property bool entryRequestReady: entryAnimationReady && entryRevealed && !pooled && needsAnimateIn
    // 模型字段表示待处理请求，不能直接把整行绑定为透明。
    // 委托建立后仍可能收到新增内容的淡入请求。
    opacity: 1
    onEntryRequestReadyChanged: if (entryRequestReady) Qt.callLater(processEntryRequest)
    onAnimationEnabledChanged: {
        if (entryAnimationReady && !animationEnabled) {
            fadeInAnimation.stop()
            finishAnimateIn()
        }
    }
    Component.onCompleted: {
        playlistItem.entryAnimationReady = true;
        playlistItem.updateHighlight();
    }
    ListView.onPooled: enterPool()
    function enterPool() {
        pooled = true;
        if (decorationLoader.status === Loader.Loading) decorationLoader.active = false;
        hoverAnimation.stop();
        highlightAnimation.stop();
        fadeInAnimation.stop();
        finishAnimateIn();
    }
    ListView.onReused: leavePool()
    function leavePool() {
        // 模型角色已更新，按新曲目恢复高亮；入场仍由新行的请求控制。
        hoverProgress = hovered ? 1 : 0;
        highlightProgress = highlightOpen ? 1 : 0;
        pooled = false;
        decorationLoader.active = true;
    }
    function processEntryRequest() {
        // 离开模型角色求值栈后再消费请求，避免 dataChanged 同步重入该绑定。
        if (entryRequestReady) animateIn();
    }
    function animateIn() {
        if (!playlistItem.entryAnimationReady || !playlistItem.entryRevealed || playlistItem.pooled) return;
        // 开始处理时就消费标记，不在动画结束后按可能已变化的行号回写模型。
        // 委托属性保持只读绑定，后续追加请求仍能正常通知它。
        if (playlistItem.needsAnimateIn && view.listModel && index >= 0 && index < view.listModel.count)
            view.listModel.setAnimationPending(index, false);
        if (!playlistItem.animationEnabled) {
            fadeInAnimation.stop();
            finishAnimateIn();
        } else if (!playlistItem.isAnimating) {
            playlistItem.isAnimating = true;
            playlistItem.opacity = 0;
            fadeInAnimation.start();
        }
    }
    function finishAnimateIn() {
        playlistItem.isAnimating = false;
        playlistItem.opacity = 1;
    }
    NumberAnimation {
        id: fadeInAnimation
        target: playlistItem
        property: "opacity"
        from: 0.2
        to: 1
        duration: 500
        easing.type: Easing.OutCubic
        onStopped: playlistItem.finishAnimateIn()
    }
    //----------------------------------  Ui  ----------------------------------//

    // --- 多选复选框 ---
    Oran7ESelectRect {
        id: checkBox
        width: 20
        anchors.left: parent.left
        anchors.leftMargin: listView.indexLeftMargin
        anchors.verticalCenter: parent.verticalCenter
        z: 2
        labelTextEnable: false
        checkedColor: view.playlistAccent
        border.color: view.playlistAccent
        visible: view.isMultiSelected

        checked: model.isSelected === true
        onClicked: {
            view.listModel.setSelected(model.index, !(model.isSelected === true));
        }
        HoverHandler{
            id: selectHoverHandler
            enabled: view.isMultiSelected
            acceptedDevices: PointerDevice.Mouse
            onHoveredChanged: {
                reorderController.setButtonCursor(selectHoverHandler)
            }
        }
    }

    // 序号/播放图标
    Rectangle {
        id: indexRect
        // 播放按钮优先接收点击，整行的双击区域仍覆盖其余部分。
        z: 1
        width: listView.indexWidth
        height: width
        anchors.left: parent.left
        anchors.leftMargin: listView.indexLeftMargin
        anchors.verticalCenter: parent.verticalCenter
        color: "transparent"
        Label {
            id: indexLabel
            opacity: 1 - playlistItem.hoverProgress
            visible: !view.isMultiSelected && !playlistItem.itemIsSelected && opacity > 0.001
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 5
            text: model.index < 9 ? "0" + (model.index + 1) : (model.index + 1)
            font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
            font.bold: true
            font.pixelSize: Oran7Theme.Oran7MusicPlaylistView.listViewFontPixelSize
            //Behavior on font.pixelSize{NumberAnimation{duration: Oran7Theme.Primary.durationMid}}
            color:view.playlistText
        }

        Oran7PlaylistImage {
            id: playIcon
            tinted: true
            tint: playlistItem.playIconHovered
                ? Qt.lighter(view.playlistAccent, 1.15) : view.playlistAccent
            Behavior on tint { enabled: !listView.hoverSuspended; ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
            opacity: playlistItem.hoverProgress
            visible: !view.isMultiSelected && opacity > 0.001
            source: playlistItem.itemIsPlaying ? "qrc:/image/ClearPause.png" : "qrc:/image/ClearPlay.png"
            scale: 0.7
            anchors.fill: parent
            anchors.leftMargin: 5
            z: playlistItem.z + 1

        }
        Oran7WaveBarChart {
            id: waveBarChart
            anchors.top: playIcon.top
            anchors.topMargin: 0
            anchors.horizontalCenter: playIcon.horizontalCenter

            opacity: 1 - playlistItem.hoverProgress
            visible: !view.isMultiSelected && playlistItem.itemIsSelected && opacity > 0.001

            animationEnabled: !playlistItem.pooled && playlistItem.itemIsPlaying
            waveColor: view.playlistAccent
        }
        // 点击区域保持独立于图标显隐：行未 hover 时图标透明，但仍应能点序号区域播放。
        MouseArea {
            id: playIconBtnMouseArea
            objectName: "playlistPlayButtonArea"
            anchors.fill: parent
            enabled: !view.isMultiSelected
            property string pressedTrackId: ""
            onPressed: pressedTrackId = model.trackId
            onClicked: {
                if (pressedTrackId === model.trackId)
                    view.playTrackById(pressedTrackId, false);
            }
            HoverHandler {
                id: playCursorHover
                objectName: "playlistPlayCursorHover"
                acceptedDevices: PointerDevice.Mouse
                blocking: false
                enabled: playIconBtnMouseArea.enabled && !playlistItem.pooled
                onHoveredChanged: {
                    listView.queueHandleHover(playlistItem, true, hovered)
                    reorderController.setButtonCursor(playCursorHover)
                }
            }
        }
    }
    // 阴影只采样固定的圆角轮廓，不因封面下载、hover 或选中动画重复生成。
    Rectangle {
        id: coverShadowShape
        width: coverImage.width
        height: coverImage.height
        radius: coverImage.radius
        color: "black"
        visible: false
    }
    DropShadow {
        anchors.fill: coverImage
        source: coverShadowShape
        horizontalOffset: 0
        verticalOffset: 3
        radius: 7
        samples: 15
        spread: 0
        color: "#78000000"
        transparentBorder: true
        cached: true
    }
    // 专辑封面
    Oran7PlaylistImage {
        id:coverImage
        objectName: "playlistCover"
        width: Math.min(40, playlistItem.height - 16)
        height: width
        anchors.left: parent.left
        anchors.leftMargin: 50
        anchors.verticalCenter: parent.verticalCenter
        radius: 7
        crop: true
        source:playlistItem.itemIcon
    }

    // 标题、作者与专辑各自限宽，窄窗口隐藏专辑但保留操作和时长。
    Column {
        id: titleColumn
        x: coverImage.x + coverImage.width + 14
        width: Math.max(0, playlistItem.titleEnd - x)
        anchors.verticalCenter: parent.verticalCenter
        spacing: 3
        Label {
            id: titleLabel
            objectName: "playlistSongTitle"
            width: parent.width
            text: playlistItem.itemTitle
            elide: Text.ElideRight
            color: view.playlistText
            font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
            font.pixelSize: view.playlistFontSize
            font.weight: Font.DemiBold
        }
        Row {
            width: parent.width; spacing: 6
            Label {
                id: vipLabel
                visible: playlistItem.itemIsVip
                text: "VIP"
                color: view.playlistAccent
                font.pixelSize: Math.max(10, view.playlistFontSize - 5)
                font.bold: true
            }
            Label {
                id: artistLabel
                width: Math.max(0, parent.width - (vipLabel.visible ? vipLabel.width + 6 : 0))
                text: playlistItem.itemArtist
                elide: Text.ElideRight
                color: view.playlistSecondaryText
                font.family: titleLabel.font.family
                font.pixelSize: Math.max(11, view.playlistFontSize - 3)
            }
        }
    }
    Column {
        x: playlistItem.albumX
        width: Math.max(0, playlistItem.actionsX - x - 20)
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        visible: playlistItem.showAlbum
        Label {
            text: qsTranslate("Oran7Ui", "专辑")
            color: view.playlistSecondaryText
            opacity: 0.65
            font.pixelSize: Math.max(10, view.playlistFontSize - 6)
            font.family: titleLabel.font.family
        }
        Label {
            id: albumLabel
            width: parent.width
            text: playlistItem.itemAlbum
            elide: Text.ElideRight
            color: view.playlistSecondaryText
            font.pixelSize: Math.max(11, view.playlistFontSize - 2)
            font.family: titleLabel.font.family
        }
    }
    Rectangle {
        x: playlistItem.durationX - 12
        anchors.verticalCenter: parent.verticalCenter
        width: 1; height: 22
        color: view.playlistDetail
    }
    Label {
        id: durationLabel
        x: playlistItem.durationX
        anchors.verticalCenter: parent.verticalCenter
        width: 56
        text: formatDuration(playlistItem.itemDuration)
        color: view.playlistText
        font.family: titleLabel.font.family
        font.pixelSize: Math.max(11, view.playlistFontSize - 2)
        font.weight: Font.DemiBold
        visible: !view.isMultiSelected && view.showDuration
    }
    // 拖拽图标与排序控制器共用手柄命中范围。
    Oran7PlaylistImage {
        id: dragIcon
        anchors.left: parent.left
        anchors.leftMargin: playlistItem.durationX
        anchors.verticalCenter: parent.verticalCenter
        sourceSize.width: 40
        sourceSize.height: 40
        width: 40
        height: 40
        source: "qrc:/image/drag.png"
        visible: view.isMultiSelected && view.allowDragReorder

        readonly property bool dragging: view.dragActive && view.dragSourceIndex === playlistItem.itemIndex

        tinted: true
        tint: dragIcon.dragging || playlistItem.dragIconHovered ? view.playlistAccent : view.playlistText
        Behavior on tint { enabled: !listView.hoverSuspended; ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }
        HoverHandler {
            id: dragCursorHover
            objectName: "playlistDragCursorHover"
            acceptedDevices: PointerDevice.Mouse
            blocking: false
            margin: 6
            enabled: dragIcon.visible && !view.searchActive && !playlistItem.pooled
            onHoveredChanged: {
                // 拖拽手柄不是点击按钮，悬停保持箭头；按下后才切换抓手。
                listView.queueHandleHover(playlistItem, false, hovered)
                reorderController.setButtonCursor(dragCursorHover, Qt.ArrowCursor)
            }
        }
    }
    MouseArea {
        id: mouseArea
        objectName: "playlistRowMouseArea"
        anchors.fill: parent
        hoverEnabled: false
        enabled: !view.isMultiSelected
        propagateComposedEvents: true

        // onClicked: {
        //     if (!view.isMultiSelected) {
        //         view.itemClicked(model.index);
        //     }
        // }

        // onPositionChanged: (mouse) =>{
        //     var posInParent = mapToItem(view, mouse.x, mouse.y)

        //     // console.log("父控件坐标:", posInParent.x, posInParent.y)
        //     // console.log("全局坐标:", mapToGlobal(mouse.x, mouse.y))
        //     // //相对坐标
        //     // var relativeX = mouse.x/* + dragImage.x*/
        //     // var relativeY = mouse.y/* + dragImage.y*/
        //     // console.log("相对坐标:", relativeX, relativeY)
        // }

        onDoubleClicked: {
            if (!view.isMultiSelected) {
                view.playTrackById(model.trackId, true);
            }
        }

        // onEntered: {
        //     if (!view.isMultiSelected) {
        //         listView.itemHovered_index = playlistItem.itemIndex;
        //     }
        // }
    }

    // 整合按钮（"我整合的音乐"合集；未整合/已整合两态图标，点击交给页面处理）
    Oran7PlaylistImage {
        id: integrateImage
        anchors.left: parent.left
        anchors.leftMargin: playlistItem.actionsX
        anchors.verticalCenter: parent.verticalCenter
        width: 30
        height: 30
source: playlistItem.itemIsIntegrated ? "qrc:/image/ep_collection-tag.-no-middle-transparent.png" :
                "qrc:/image/ep_collection-tag.png"
        visible: view.showIntegrateButton

        scale: integrateMouseArea.pressed ? 0.95 : 1.0

        tinted: true
        // 悬停仅变色，使用与强调色背景有明暗对比的图标色。
        tint: !listView.hoverSuspended && integrateHoverHandler.hovered ? playlistItem.actionHoverColor : view.playlistText
        Behavior on tint { enabled: !listView.hoverSuspended; ColorAnimation { duration: 160; easing.type: Easing.OutCubic } }

        MouseArea {
            id: integrateMouseArea
            objectName: "playlistIntegrateButtonArea"
            anchors.fill: parent
            hoverEnabled: false
            onClicked: {
                view.itemIntegrated(playlistItem.itemIndex)
            }
        }
        // hover 高亮处理
        HoverHandler {
            id: integrateHoverHandler
            enabled: !view.isMultiSelected && !listView.hoverSuspended
            acceptedDevices: PointerDevice.Mouse
            onHoveredChanged: {
                reorderController.setButtonCursor(integrateHoverHandler)
            }
        }
    }

    // 喜欢（收藏）按钮
    Oran7PlaylistImage {
        id: loveImage
        anchors.left: parent.left
        anchors.leftMargin: playlistItem.actionsX + (view.showIntegrateButton ? 36 : 0)
        anchors.verticalCenter: parent.verticalCenter
        width: 26
        height: 26
        source: playlistItem.itemIsLoved ? "qrc:/image/love_NoMiddleTransparent.png" : "qrc:/image/love.png"
        visible: view.showLoveButton

        scale: loveMouseArea.pressed ? 0.95 : 1.0

        tinted: true
        tint: !listView.hoverSuspended && loveHoverHandler.hovered ? playlistItem.actionHoverColor : view.playlistText
        Behavior on tint { enabled: !listView.hoverSuspended; ColorAnimation { duration: 160; easing.type: Easing.OutCubic } }

        MouseArea {
            id: loveMouseArea
            objectName: "playlistLikeButtonArea"
            anchors.fill: parent
            hoverEnabled: false
            onClicked: {
                view.itemLoved(playlistItem.itemIndex)
            }
        }
        // hover 高亮处理
        HoverHandler {
            id: loveHoverHandler
            enabled: !view.isMultiSelected && !listView.hoverSuspended
            acceptedDevices: PointerDevice.Mouse
            onHoveredChanged: {
                reorderController.setButtonCursor(loveHoverHandler)
            }
        }
    }

    function formatDuration(seconds) {
        var total = Math.max(0, parseInt(seconds) || 0);
        var minutes = Math.floor(total / 60);
        var secs = total % 60;
        return (minutes < 10 ? "0" : "") + minutes + ":" + (secs < 10 ? "0" : "") + secs;
    }
}

