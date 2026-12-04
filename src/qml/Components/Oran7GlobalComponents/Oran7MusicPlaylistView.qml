import QtQuick
import QtQuick.Shapes as Shapes
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Window
import Qt5Compat.GraphicalEffects
import "../../Basic"
import "Oran7RenderActivity.js" as RenderActivity
import Client 1.0

import Oran7UI.Impl

Item {
    id: root
    property bool renderingActive: true
    readonly property bool renderingAllowed: RenderActivity.allowed(root)
    readonly property bool viewportPresentable: visible && renderingAllowed
        && Window.window?.visibility !== Window.Minimized
    readonly property bool textureResidencyRequested: visible
    property int textureIdleTimeout: 15000
    readonly property bool presentationReady: (!visible || !playlistFlickable.initialRevealPending)
        && listBackground.presentationReady
        && (simplifiedPresentation || rowTextureResidency.ready)
        && (!(playlistUsesRowBlur || backdropBlurRequested) || !blurSource
            || sharedBlur.releasing || sharedTextureResidency.ready)
    readonly property var frameWindow: root.Window.window
    readonly property bool interactiveResizing: frameWindow?.interactiveResizing === true
    onInteractiveResizingChanged: {
        if (!playlistFlickable) return
        if (interactiveResizing) {
            playlistFlickable.viewportRefreshPending = false
            playlistFlickable.hoverUpdatePending = false
        } else {
            playlistFlickable.scheduleViewportRefresh()
            playlistFlickable.queueHoverUpdate()
        }
    }
    readonly property var playlistFrameTrace: typeof Oran7PlaylistFrameTiming === "undefined"
        ? null : Oran7PlaylistFrameTiming

    // ===== 外部属性配置 =====
    property string pageName: ""
    property real bottomOverlayInset: 0
    property int leftMargin: 0
    property int rightMargin: 0
    property bool showAddButton: true
    property bool showSearch: true
    property bool showMultiSelect: true
    property bool allowDragReorder: true
    onAllowDragReorderChanged: playlistFlickable?.queueHoverUpdate()
    property bool animatePageEntry: true
    // 主栈和平台提交活动页时才请求入场，预热可独立完成委托的装载。
    property bool entryPageActive: true
    onEntryPageActiveChanged: {
        if (!playlistFlickable) return
        if (entryPageActive) playlistFlickable.requestEntry(0)
        else playlistFlickable.entryStartIndex = -1
    }
    // 推荐列表沿用歌单内容和主题，仅简化背景，不创建行级磨砂。
    property bool simplifiedPresentation: false
    // 推荐窗口刷新滚动队列时，按歌曲身份保留正在浏览的位置。
    property bool preserveViewportOnModelReset: false
    property var savedResetViewport: null
    signal viewportInteracted()
    signal viewportRestored()
    property bool showDuration: true
    // 是否显示「喜欢」列与每行的心形收藏按钮（搜索页开启）
    property bool showLoveButton: false
    // 是否显示「整合」列与每行的整合按钮，由各播放页决定。
    property bool showIntegrateButton: false
    // 空列表占位提示：与 pageListModels 逐页对齐，每页一个文案；空字符串表示该页不显示提示
    property var pageEmptyHintTexts: []
    // 当前页签的空列表占位文案（当前页模型为空且文案非空时，在列表中间显示渐变大字）
    readonly property string currentEmptyHintText: root.pageEmptyHintTexts && root.currentPageIndex < root.pageEmptyHintTexts.length
            ? (root.pageEmptyHintTexts[root.currentPageIndex] || "") : ""

    // ===== 模型数据 =====
    property var titleModel: null
    property var listModel: pageListModels && currentPageIndex >= 0 && currentPageIndex < pageListModels.length
        ? pageListModels[currentPageIndex] : null
    // 渲染模型单独交接，切页或整批重置时先释放旧委托与复用池。
    property var renderedModel: null

    // 多页面模型：数组与 titleModel 索引对齐，切换页签(focIndex)时 listModel 跟随
    // 未设置(默认 null)时保持旧行为，listModel 仍可由外部直接绑定
    property var pageListModels: null
    readonly property int currentPageIndex: playlistHeader.currentPageIndex
    onViewportPresentableChanged: {
        if (!playlistFlickable) return
        if (viewportPresentable) {
            playlistFlickable.scheduleViewportRefresh()
            playlistFlickable.scheduleEntryFrame()
            playlistFlickable.queueHoverUpdate()
        } else {
            if (!playlistFlickable.initialRevealPending) playlistFlickable.entryStartIndex = -1
            playlistFlickable.rowRevealPending = false
            playlistFlickable.hoverUpdatePending = false
            playlistFlickable.finishScrollTrace()
        }
    }
    onFrameWindowChanged: if (frameWindow) playlistFlickable?.queueHoverUpdate()

    // 把播放/选中索引同步到当前播放歌曲在本列表的位置：
    // 包含当前歌曲则聚焦正确行，否则重置 -1（避免残留旧状态）
    function syncIndicesToCurrentMedia() {
        var idx = root.indexForCurrentPlaying();
        playlistFlickable.itemSelected_index = idx;
        playlistFlickable.playingIndex = BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex
            && Client.playback.active ? idx : -1;
    }
    // 把当前选中/播放项滚动到列表可见区域：优先居中展示；若上方或下方元素不足
    // （靠近列表首尾）则自动贴合可见区域边缘，仅保证该项可见
    function scrollToCurrentIndex() {
        var idx = playlistFlickable.itemSelected_index >= 0 ? playlistFlickable.itemSelected_index : playlistFlickable.playingIndex;
        if (idx < 0 || !root.listModel || root.renderedModel !== root.listModel
                || idx >= root.listModel.count || playlistFlickable.height <= 0)
            return false;
        playlistFlickable.forceLayout();
        playlistFlickable.positionViewAtIndex(idx, ListView.Center);
        return true;
    }
    // 歌曲身份和状态统一驱动索引；空 URL 的 VIP 歌也通过 songId 正确同步。
    Connections {
        target: Client.playback
        function onCurrentTrackChanged() { root.syncIndicesToCurrentMedia(); }
        function onStateChanged() { root.syncIndicesToCurrentMedia(); }
    }
    Connections {
        target: BasicConfig
        function onPlayerFocusChanged() { root.syncIndicesToCurrentMedia(); }
    }
    // 子页签切换：等新 listModel 真正挂到 ListView 后再触发整批行入场。
    onListModelChanged: root.reloadModelRendering(true)
    Component.onCompleted: root.reloadModelRendering(true)
    function reloadModelRendering(animateEntry) {
        if (!playlistFlickable) return
        if (animateEntry) savedResetViewport = null
        else if (preserveViewportOnModelReset && renderedModel && !savedResetViewport)
            savedResetViewport = captureViewport()
        if (root.dragActive) playlistReorder.endDrag(false)
        playlistFlickable.cancelFlick()
        const arrivingAtEmptyPage = !renderedModel && !playlistFlickable.initialRevealPending
        playlistFlickable.initialRevealPending = true
        // 同轮的激活、切页和模型重置共用一个请求，已打开的列表单纯刷新时直接显示新数据。
        if (animateEntry || arrivingAtEmptyPage) playlistFlickable.requestEntry(0)
        root.renderedModel = null
        Qt.callLater(root.restoreModelRendering)
    }
    function restoreModelRendering() {
        // 合并连续切页与模型重置，只装载此刻聚焦的模型。
        // 空模型不重新挂回 ListView，避免把刚移除的最后一行留在复用池中。
        const next = root.listModel && root.listModel.count > 0 ? root.listModel : null
        if (next && !root.renderedModel && !playlistFlickable.initialRevealPending) {
            // 从已就绪的空页加入歌曲，重新等待这批可见行。
            playlistFlickable.initialRevealPending = true
            playlistFlickable.requestEntry(0)
        }
        if (next && root.renderedModel === next) return
        root.renderedModel = next
        root.resetModelViewport()
        if (next) playlistFlickable.scheduleRowReveal()
        else {
            // 空页也有完整的表头与占位，可以立即交给主栈。
            playlistFlickable.entryStartIndex = -1
            playlistFlickable.initialRevealPending = false
        }
    }
    function resetModelViewport() {
        playlistFlickable.cancelFlick()
        // 布局由 ListView 自行调度，清除前一列表的视口和命中状态。
        playlistFlickable.positionViewAtBeginning()
        playlistFlickable.itemHovered_index = -1
        playlistFlickable.playHoveredIndex = -1
        playlistFlickable.dragHoveredIndex = -1
        root.syncIndicesToCurrentMedia()
        if (!root.restoreResetViewport()) root.scrollToCurrentIndex()
        playlistFlickable.queueHoverUpdate()
        root.viewportRestored()
    }
    function captureViewport() {
        const anchors = []
        // 保存可见行及其相对视口的偏移；最旧记录淘汰后可退到下一条仍存在的记录。
        for (let i = 0; i < renderedModel.count; ++i) {
            const row = playlistFlickable.itemAtIndex(i)
            if (row && row.y + row.height > playlistFlickable.contentY
                    && row.y < playlistFlickable.contentY + playlistFlickable.height)
                anchors.push({ trackId: renderedModel.get(i).trackId,
                               offset: row.y - playlistFlickable.contentY })
        }
        return { anchors: anchors, contentY: playlistFlickable.contentY }
    }
    function restoreResetViewport() {
        const snapshot = savedResetViewport
        savedResetViewport = null
        if (!snapshot || !listModel || !listModel.count) return false
        playlistFlickable.forceLayout()
        let targetY = snapshot.contentY
        for (const anchor of snapshot.anchors) {
            const index = listModel.indexOfTrack(anchor.trackId)
            if (index < 0) continue
            playlistFlickable.positionViewAtIndex(index, ListView.Beginning)
            playlistFlickable.forceLayout()
            const row = playlistFlickable.itemAtIndex(index)
            if (row) targetY = row.y - anchor.offset
            break
        }
        playlistFlickable.contentY = Math.max(playlistReorder.minContentY(),
            Math.min(playlistReorder.maxContentY(), targetY))
        return true
    }
    Connections {
        target: root.listModel
        function onModelAboutToBeReset() { root.reloadModelRendering(false) }
        function onModelReset() { Qt.callLater(root.restoreModelRendering) }
        function onCountChanged() {
            if (!root.listModel || root.listModel.count === 0) {
                // 移除最后一项走 rowsRemoved 而非 modelReset，也必须释放旧委托及异步上下文。
                root.reloadModelRendering(true)
            } else if (root.renderedModel !== root.listModel) {
                // 从空列表加入新歌曲时，重新为当前模型建立显示，不能沿用旧行的渲染状态。
                Qt.callLater(root.restoreModelRendering)
            }
            Qt.callLater(root.syncIndicesToCurrentMedia)
        }
    }

    property alias curPlayingIndex: playlistFlickable.playingIndex
    property alias curSelectingIndex: playlistFlickable.itemSelected_index
    property alias curHoveredIndex: playlistFlickable.itemHovered_index
    property bool isMultiSelected: false
    onIsMultiSelectedChanged: {
        if (!root.isMultiSelected && root.listModel) {
            for (var i = 0; i < root.listModel.count; i++) {
                root.listModel.setSelected(i, false);
            }
            multiSelectMenu.checked = false;
        }
        playlistFlickable?.queueHoverUpdate()
    }

    property Item blurSource: BasicConfig.mainWindow?.__Oran7WindowBackGround__ ?? null
    property bool enableListBlurEffect: false
    property bool backdropBlurRequested: false

    // ----------  展示列表的元素间隔和元素高度 ----------
    property int listColumSpacing: 4
    property int elementRectangleHeight: Math.max(56, playlistFontSize * 2 + 24)

    // 所有行共用同一布局标尺，缓存背景与文字、按钮始终对齐。
    readonly property real rowWidth: Math.max(0, playlistFlickable.viewportWidth - (simplifiedPresentation ? 0 : 20))
    // 共用纹理在侧栏动画和原生拉伸中复用，松手时才分配最终尺寸。
    property size rowBackdropTextureSize
    Binding on rowBackdropTextureSize {
        when: !root.interactiveResizing
        restoreMode: Binding.RestoreNone
        value: Qt.size(Math.max(1, Math.ceil(Math.max(root.rowWidth, root.frameWindow?.width ?? 0)
                                               * root.Screen.devicePixelRatio)),
                       Math.ceil(root.elementRectangleHeight * root.Screen.devicePixelRatio))
    }
    readonly property real rowActionsWidth: (showLoveButton ? 36 : 0) + (showIntegrateButton ? 36 : 0)
    readonly property real rowActionsX: rowWidth - 72 - rowActionsWidth - 12
    readonly property real rowUtilityPanelX: Math.max(118, rowActionsX - 24)
    readonly property real rowAlbumX: Math.max(290, rowWidth * 0.53)
    readonly property real rowTitleEnd: rowWidth >= 660 ? rowAlbumX - 24 : rowActionsX - 16
    readonly property real rowTitleGuideEnd: Math.max(130, Math.min(rowTitleEnd - 10, rowWidth * 0.48))
    readonly property Item normalRowBackdrop: rowBackdrops.item?.normalTexture ?? null
    readonly property Item selectedRowBackdrop: rowBackdrops.item?.selectedTexture ?? null

    Oran7TextureResidency {
        id: rowTextureResidency
        objectName: "playlistRowTextureResidency"
        requested: !root.simplifiedPresentation && root.textureResidencyRequested
        contentReady: rowBackdrops.status === Loader.Ready
        idleTimeout: root.textureIdleTimeout
    }
    Loader {
        id: rowBackdrops
        objectName: "playlistSharedRowBackdrops"
        active: !root.simplifiedPresentation && rowTextureResidency.resident
        asynchronous: rowTextureResidency.wasEvicted
        visible: false
        sourceComponent: Item {
            property alias normalTexture: normalTexture
            property alias selectedTexture: selectedTexture
            Oran7PlaylistRowBackdrop {
                id: normalBackdrop
                view: root
                width: root.rowWidth
                height: root.elementRectangleHeight
            }
            Oran7PlaylistRowBackdrop {
                id: selectedBackdrop
                view: root
                highlighted: true
                width: root.rowWidth
                height: root.elementRectangleHeight
            }
            ShaderEffectSource {
                id: normalTexture
                objectName: "playlistNormalRowTexture"
                width: root.rowWidth
                height: root.elementRectangleHeight
                sourceItem: normalBackdrop
                textureSize: root.rowBackdropTextureSize
                hideSource: true
                visible: false
            }
            ShaderEffectSource {
                id: selectedTexture
                objectName: "playlistSelectedRowTexture"
                width: root.rowWidth
                height: root.elementRectangleHeight
                sourceItem: selectedBackdrop
                textureSize: root.rowBackdropTextureSize
                hideSource: true
                visible: false
            }
        }
    }

    // 列表独立主题分组，不依赖下拉设置界面、主窗混色或全局强调色色阶。
    readonly property color playlistBackgroundColor: Oran7Theme.Oran7MusicPlaylistView.rowBackgroundColor
    readonly property real playlistBackgroundOpacity: Oran7Theme.Oran7MusicPlaylistView.rowBackgroundOpacity ?? 1
    readonly property bool playlistRowBlurEnabled: Oran7Theme.Oran7MusicPlaylistView.rowBlurEnabled === true
    readonly property real playlistRowBlurAmount: Oran7Theme.Oran7MusicPlaylistView.rowBlurAmount ?? 0.65
    readonly property real playlistRowBlurSaturation: Oran7Theme.Oran7MusicPlaylistView.rowBlurSaturation ?? 0.30
    readonly property real playlistRowBlurContrast: Oran7Theme.Oran7MusicPlaylistView.rowBlurContrast ?? 0.30
    readonly property real playlistBlurTintOpacity: 0.65
    readonly property bool playlistUsesRowBlur: !simplifiedPresentation && playlistRowBlurEnabled && playlistBackgroundOpacity > 0
    readonly property Item backdropBlurTexture: sharedBlur.item?.texture ?? null
    readonly property Item playlistBlurTexture: playlistUsesRowBlur ? backdropBlurTexture : null
    readonly property point playlistBlurOrigin: playlistBlurTexture ? backdropPosition(container) : Qt.point(0, 0)

    function backdropPosition(item: Item): point {
        if (!blurSource)
            return Qt.point(0, 0)
        // mapToItem 不会订阅祖先的位置变化，侧栏展开时需要重新计算采样坐标。
        watchBackdropPosition(item)
        watchBackdropPosition(blurSource)
        return item.mapToItem(blurSource, 0, 0)
    }

    function watchBackdropPosition(item) {
        for (let ancestor = item; ancestor; ancestor = ancestor.parent) {
            ancestor.x
            ancestor.y
        }
    }

    // 缓存层按背景尺寸分配，侧栏动画只修改绘制区域。
    function backgroundLayerSize(height) {
        return playlistBlurTexture ? Qt.size(Math.ceil(playlistBlurTexture.width), Math.ceil(height))
                                   : Qt.size(0, 0)
    }
    // 背景可独立取色，文字对比度随实际底色变化，不跟随设置窗口的明暗模式。
    readonly property string playlistColorMode: (playlistBackgroundColor.r * 0.2126
            + playlistBackgroundColor.g * 0.7152 + playlistBackgroundColor.b * 0.0722) > 0.58 ? "Light" : "Dark"
    readonly property int playlistFontSize: Oran7Theme.Oran7MusicPlaylistView.listViewFontPixelSize
    readonly property color playlistBackgroundInk: Oran7Theme.Oran7MusicPlaylistView["rowText" + playlistColorMode]
    property color playlistSurface: playlistBackgroundColor
    property color playlistSurfaceHover: Qt.tint(playlistBackgroundColor,
        Qt.alpha(Oran7Theme.Oran7MusicPlaylistView["rowSurfaceHover" + playlistColorMode], 0.18))
    property color playlistSurfaceSelected: Qt.tint(playlistBackgroundColor,
        Qt.alpha(Oran7Theme.Oran7MusicPlaylistView["rowSurfaceSelected" + playlistColorMode], 0.32))
    // 空值保留原版主次配色；手动取色只覆盖文字，不污染原版预设。
    readonly property string playlistCustomTextColor: Oran7Theme.Oran7MusicPlaylistView.rowTextColor || ""
    property color playlistText: playlistCustomTextColor.length ? playlistCustomTextColor
        : Oran7Theme.Oran7MusicPlaylistView["rowText" + playlistColorMode]
    property color playlistSecondaryText: playlistCustomTextColor.length
        ? Qt.tint(playlistText, Qt.alpha(playlistBackgroundColor, 0.24))
        : Oran7Theme.Oran7MusicPlaylistView["rowSecondaryText" + playlistColorMode]
    property color playlistDetail: Oran7Theme.Oran7MusicPlaylistView["rowDetail" + playlistColorMode]
    property color playlistAccent: Oran7Theme.Oran7MusicPlaylistView.rowAccentColor

    // ----------  定义Colum的各个element统一换算比例的宽度 ----------
    property int indexTopLabelWidth: 30
    property int titleTopLabelWidth: (parent.width) * (0.5 - 0.02)  //微调
    property int albumTopLabelWidth: (parent.width) * 0.3
    property int timeSizeTopLabelWidth: (parent.width) * (0.1 - 0.02) //微调
    // ----------  定义Colum的各个element统一换算比例的Margin ----------
    property int indexTopLabelLeftMargin: 10
    property int titleTopLabelLeftMargin: 45
    property int albumTopLabelLeftMargin: root.titleTopLabelLeftMargin + root.titleTopLabelWidth
    property int timeSizeTopLabelLeftMargin: root.albumTopLabelLeftMargin + root.albumTopLabelWidth + 20

    //-----   Drag define  properties  ------
    property bool show_dragElement_floatTag: false
    property int dragSourceIndex: -1
    property int dragTargetIndex: -1
    property int hoveredGapIndex: -1
    property bool dragActive: false
    onDragActiveChanged: playlistFlickable?.queueHoverUpdate()
    property bool dragHasMoved: false


    // ===== 搜索过滤状态 =====
    property bool searchActive: false
    property string searchQuery: ""
    readonly property string searchNeedle: searchQuery.toLowerCase()
    property string _savedPlayingPath: ""
    property string _savedSelectedPath: ""

    // ===== 事件信号 =====
    signal itemClicked(int index)
    signal itemDoubleClicked(int index)
    signal itemAdded(var files)
    signal reorderCompleted(var newOrder)
    signal itemLoved(int index)
    signal itemIntegrated(int index)

    signal itemSelectAll
    signal itemClearSelectAll

    signal ask_dir_of_item_index(string file_path)
    signal reponse_dir_of_item_index(int index)
    onAsk_dir_of_item_index: function(file_path) {
        const songIndex = root.indexForSongId(Client.currentSongId());
        const index = songIndex >= 0 ? songIndex : root.indexForFilepath(file_path);
        if (index >= 0) root.reponse_dir_of_item_index(index);
    }

    signal focus_current_playlistItem

    signal addNewItemOfFiles(var filesArray)
    signal removeItemOfFiles(var filesArray)
    signal updateCurGlobalFocusMediaFile(var filepath)

    // ===== 功能函数 =====

    function playTrackById(trackId, doubleClick) {
        const index = root.listModel ? root.listModel.indexOfTrack(trackId) : -1;
        if (index < 0)
            return;
        if (doubleClick)
            root.itemDoubleClicked(index);
        else
            root.itemClicked(index);
    }

    //重新Focus playingItm 和 selectedItem
    function getfocusItem() {
        var playingPath = "";
        var selectedPath = "";

        if (playlistFlickable.playingIndex >= 0 &&
            playlistFlickable.playingIndex < root.listModel.count) {
            playingPath = root.listModel.get(playlistFlickable.playingIndex).filepath;
        }
        if (playlistFlickable.itemSelected_index >= 0 &&
            playlistFlickable.itemSelected_index < root.listModel.count) {
            selectedPath = root.listModel.get(playlistFlickable.itemSelected_index).filepath;
        }
        return {
            playingPath: playingPath,
            selectedPath: selectedPath
        };
    }

    function refocusItem(focusedItem) {
        if (!focusedItem) {
            return;
        }
        var playingPath = focusedItem.playingPath;
        var selectedPath = focusedItem.selectedPath;

        var newPlayingIndex = -1;
        var newSelectedIndex = -1;

        for (var k = 0; k < root.listModel.count; k++) {
            var fp = root.listModel.get(k).filepath;
            if (playingPath !== "" && fp === playingPath) {
                newPlayingIndex = k;
            }
            if (selectedPath !== "" && fp === selectedPath) {
                newSelectedIndex = k;
            }
        }

        playlistFlickable.playingIndex = newPlayingIndex;
        playlistFlickable.itemSelected_index = newSelectedIndex;
    }

    // 保留显式入场入口，沿用同一个可见区请求。
    function animateItemsFromIndex(startIndex) {
        if (viewportPresentable && enabled) playlistFlickable.requestEntry(startIndex)
    }

    // 搜索匹配：检查 music_name / music_artist / music_album 是否包含关键字（不区分大小写）
    function matchesSearch(name, artist, album) {
        if (!root.searchActive || !root.searchNeedle) return true;
        return name.toLowerCase().includes(root.searchNeedle) ||
               artist.toLowerCase().includes(root.searchNeedle) ||
               album.toLowerCase().includes(root.searchNeedle);
    }

    // 根据 filepath 反查 model index
    function indexForFilepath(filepath) {
        if (!root.listModel || !filepath) return -1;
        return root.listModel.indexOfSource(filepath);
    }

    // 切换到指定页签（搜索结果=0 / 网易云中我喜欢的音乐=1 等）
    function switchToPage(index) {
        if (playlistHeader && index >= 0 && root.titleModel && index < root.titleModel.length)
            playlistHeader.currentPageIndex = index;
    }

    // 根据网易云 songId 反查 model index（网络歌 filepath 是临时地址会变，songId 是稳定标识）
    function indexForSongId(songId) {
        if (!root.listModel || !songId || songId <= 0) return -1;
        return root.listModel.indexOfSongId(songId);
    }

    // 定位当前播放歌曲在列表的索引：优先按 songId（网络/云端歌稳定标识），
    // 其次按 filepath（本地歌；必须非空，避免空路径误匹配所有云端项）
    function indexForCurrentPlaying() {
        if (Client.playback.currentTrack.songId > 0) {
            var sidx = root.indexForSongId(Client.playback.currentTrack.songId);
            if (sidx >= 0)
                return sidx;
        }
        var fp = Client.playback.currentTrack.path;
        if (fp && fp.length > 0) {
            var fpidx = root.indexForFilepath(fp);
            if (fpidx >= 0)
                return fpidx;
        }
        return -1;
    }

    // 搜索关闭时恢复播放/选中索引
    onSearchActiveChanged: {
        playlistFlickable?.queueHoverUpdate()
        if (!root.searchActive){
            if (_savedPlayingPath !== "")
                playlistFlickable.playingIndex = indexForFilepath(_savedPlayingPath);
            if (_savedSelectedPath !== "")
                playlistFlickable.itemSelected_index = indexForFilepath(_savedSelectedPath);
            _savedPlayingPath = "";
            _savedSelectedPath = "";
            playlistFlickable.itemHovered_index = -1;
        }
    }

    // 列表行、表头和空状态共享一次背景采集和模糊，按窗口坐标采样。
    Oran7TextureResidency {
        id: sharedTextureResidency
        objectName: "playlistSharedTextureResidency"
        requested: !sharedBlur.releasing && root.textureResidencyRequested
            && (root.playlistUsesRowBlur || root.backdropBlurRequested) && root.blurSource !== null
        contentReady: sharedBlur.status === Loader.Ready
        idleTimeout: root.textureIdleTimeout
    }
    Loader {
        id: sharedBlur
        property bool releasing: false
        active: !releasing && sharedTextureResidency.resident && (root.playlistUsesRowBlur || root.backdropBlurRequested)
            && root.blurSource !== null && root.blurSource.width > 0 && root.blurSource.height > 0
        asynchronous: sharedTextureResidency.wasEvicted
        sourceComponent: Item {
            width: root.blurSource?.width ?? 0
            height: root.blurSource?.height ?? 0
            property alias texture: blurredTexture

            ShaderEffectSource {
                id: backdropTexture
                objectName: "playlistBlurSource"
                anchors.fill: parent
                sourceItem: root.blurSource
                live: root.viewportPresentable
                visible: false
            }
            MultiEffect {
                id: blurredBackdrop
                objectName: "playlistSharedBlur"
                anchors.fill: parent
                source: backdropTexture
                autoPaddingEnabled: false
                blurEnabled: true
                blurMax: 48
                blur: root.playlistRowBlurAmount
                saturation: root.playlistRowBlurSaturation
                contrast: root.playlistRowBlurContrast
            }
            ShaderEffectSource {
                id: blurredTexture
                anchors.fill: parent
                sourceItem: blurredBackdrop
                live: root.viewportPresentable
                hideSource: true
                visible: false
            }
        }
    }

    Connections {
        target: Qt.application
        // 先卸载纹理及各行采样器，避免 Qt 退出时访问已回收的 QML 属性。
        function onAboutToQuit() { sharedBlur.releasing = true }
    }

    // ===== 根容器 =====
    Oran7BlurCard {
        id: listBackground
        textureIdleTimeout: root.textureIdleTimeout
        borderRadius: 7
        visible: true
        themeColor: "#0EFFFFFF"
        blurSource: root.blurSource
        blurEnabled: root.enableListBlurEffect
        anchors.fill: parent
        anchors.leftMargin: root.leftMargin
        anchors.rightMargin: root.rightMargin
        Item {
            id: container
            clip: true

            anchors.fill: parent

            Oran7PlaylistHeader {
                id: playlistHeader
                objectName: "playlistHeader"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                z: 100
                view: root
                listView: playlistFlickable
                reorderController: playlistReorder
            }

            // 两种表头模式共用唯一背景，切换时装饰、圆角和位置均保持不变。
            Item {
                id: tableHeaderBackground
                anchors.fill: listTopRow
                opacity: root.playlistBackgroundOpacity
                layer.enabled: tableHeaderBlur.active && opacity < 1
                layer.textureSize: root.backgroundLayerSize(height)

                Loader {
                    id: tableHeaderBlur
                    anchors.fill: parent
                    z: -1
                    active: root.playlistBlurTexture !== null
                    sourceComponent: Oran7PlaylistBlurSlice {
                        source: root.playlistBlurTexture
                        radius: listTopRow.radius
                        sourcePosition: Qt.point(root.playlistBlurOrigin.x + tableHeaderBackground.x,
                                                 root.playlistBlurOrigin.y + tableHeaderBackground.y)
                    }
                }
            }

            Rectangle {
                visible: root.simplifiedPresentation
                parent: tableHeaderBackground
                anchors.fill: parent
                radius: listTopRow.radius
                color: Qt.alpha(root.playlistSurface, 0.90)
            }

            Rectangle {
                id: tableHeaderBackdrop
                objectName: "playlistTableHeaderBackdrop"
                parent: tableHeaderBackground
                visible: !root.simplifiedPresentation
                anchors.fill: parent
                radius: listTopRow.radius
                color: Qt.alpha(root.playlistSurface, 0.90)
                opacity: tableHeaderBlur.item ? root.playlistBlurTintOpacity : 1
                readonly property real panelX: Math.max(142, width - 104
                    - (root.showLoveButton ? 36 : 0) - (root.showIntegrateButton ? 36 : 0))
                // 表头更矮，横向偏移按有效高度缩放，分别与 item 的左右分区保持平行。
                readonly property real leftSlant: 12 * Math.max(0, height - 2) / root.elementRectangleHeight
                readonly property real rightSlant: 18 * Math.max(0, height - 2) / root.elementRectangleHeight
                Shapes.Shape {
                    anchors.fill: parent
                    Shapes.ShapePath {
                        strokeColor: "transparent"
                        fillColor: Qt.alpha(root.playlistBackgroundInk, 0.07)
                        startX: 4; startY: 1
                        PathLine { x: 99; y: 1 }
                        PathLine { x: 99 - tableHeaderBackdrop.leftSlant; y: tableHeaderBackdrop.height - 1 }
                        PathLine { x: 4; y: tableHeaderBackdrop.height - 1 }
                        PathLine { x: 1; y: tableHeaderBackdrop.height - 4 }
                        PathLine { x: 1; y: 4 }
                        PathLine { x: 4; y: 1 }
                    }
                    Shapes.ShapePath {
                        strokeColor: "transparent"
                        fillColor: Qt.alpha(root.playlistBackgroundInk, 0.055)
                        startX: tableHeaderBackdrop.panelX + tableHeaderBackdrop.rightSlant; startY: 1
                        PathLine { x: tableHeaderBackdrop.width - 4; y: 1 }
                        PathLine { x: tableHeaderBackdrop.width - 1; y: 4 }
                        PathLine { x: tableHeaderBackdrop.width - 1; y: tableHeaderBackdrop.height - 4 }
                        PathLine { x: tableHeaderBackdrop.width - 4; y: tableHeaderBackdrop.height - 1 }
                        PathLine { x: tableHeaderBackdrop.panelX; y: tableHeaderBackdrop.height - 1 }
                        PathLine { x: tableHeaderBackdrop.panelX + tableHeaderBackdrop.rightSlant; y: 1 }
                    }
                    Shapes.ShapePath {
                        strokeColor: "transparent"
                        fillColor: Qt.alpha(root.playlistAccent, 0.16)
                        startX: tableHeaderBackdrop.panelX - 1; startY: 1
                        PathLine { x: tableHeaderBackdrop.panelX + 4; y: 1 }
                        PathLine { x: tableHeaderBackdrop.panelX + 4 - tableHeaderBackdrop.rightSlant; y: tableHeaderBackdrop.height - 1 }
                        PathLine { x: tableHeaderBackdrop.panelX - 1 - tableHeaderBackdrop.rightSlant; y: tableHeaderBackdrop.height - 1 }
                        PathLine { x: tableHeaderBackdrop.panelX - 1; y: 1 }
                    }
                }
                Rectangle {
                    x: 104; y: 1; height: 1
                    width: Math.max(0, tableHeaderBackdrop.panelX - 128)
                    color: Qt.alpha(root.playlistBackgroundInk, 0.12)
                }
                Row {
                    x: 104; y: parent.height - 3
                    spacing: 4
                    Rectangle { width: 25; height: 1; color: Qt.alpha(root.playlistAccent, 0.75) }
                    Rectangle { width: 4; height: 1; color: Qt.alpha(root.playlistAccent, 0.45) }
                    Rectangle { width: 2; height: 1; color: Qt.alpha(root.playlistAccent, 0.45) }
                }
                Item {
                    x: parent.width - 118; y: 3
                    width: 16; height: 4
                    visible: tableHeaderBackdrop.width >= 500
                    Repeater {
                        model: 8
                        Rectangle {
                            required property int index
                            x: (index % 4) * 5; y: Math.floor(index / 4) * 3
                            width: 1; height: 1
                            color: Qt.alpha(root.playlistBackgroundInk, 0.24)
                        }
                    }
                }
            }

            // ===== 多选菜单 =====
            Oran7PlaylistSelection {
                id: multiSelectMenu
                objectName: "playlistSelection"
                view: root
                listView: playlistFlickable
                reorderController: playlistReorder
                headerRow: listTopRow
            }

            //-----------------------  分割线1 -----------------------//
            Rectangle {
                id: dive1
                width: parent.width - 20
                height: 1
                color: Qt.alpha(root.playlistText, 0.18)
                anchors.left: parent.left
                anchors.top: listTopRow.bottom
                anchors.leftMargin: root.simplifiedPresentation ? 10 : 0
                anchors.topMargin: 4
            }

            //-----------------------  Rectangle"#  , 标题 , 专辑 , '     ' ,  时长"  -----------------------//
            Oran7PlaylistColumns {
                id: listTopRow
                objectName: "playlistColumns"
                anchors.leftMargin: root.simplifiedPresentation ? 10 : 0
                anchors.rightMargin: root.simplifiedPresentation ? 10 : 20
                view: root
                header: playlistHeader
            }

            Oran7PlaylistReorderController {
                id: playlistReorder
                objectName: "playlistReorder"
                anchors.fill: parent
                z: 20
                view: root
                listView: playlistFlickable
                divider: dive1
            }

            //-----------------------滑动列表右下的手动添加导入本地文件"+"-----------------------//
            Rectangle {
                id: addNewFileRectangle
                property int initWidth: 50
                property bool hovered: false
                width: addNewFileRectangle.hovered ? initWidth*1.05 : initWidth
                Behavior on width{NumberAnimation{duration: Oran7Theme.Primary.durationMid;easing.type: Easing.OutCubic}}
                height: addNewFileRectangle.hovered ? initWidth*1.05 : initWidth
                Behavior on height{NumberAnimation{duration: Oran7Theme.Primary.durationMid;easing.type: Easing.OutCubic}}
                z: 1
                anchors.right: parent.right
                anchors.rightMargin: addNewFileRectangle.initWidth
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Math.max(addNewFileRectangle.initWidth, root.bottomOverlayInset + 8)
                color: "white"
                radius: addNewFileRectangle.initWidth / 2

                visible: root.showAddButton && (root.isMultiSelected ? false : true)

                layer.enabled: true
                layer.effect: DropShadow {
                    id: addNewFileRectangleDropShadow
                    anchors.fill: addNewFileRectangle
                    z: addNewFileRectangle.z
                    source: addNewFileRectangle
                    color: "#80000000"
                    radius: 15
                    samples: 30
                    horizontalOffset: 5
                    verticalOffset: 5
                }
                Item{
                    anchors.fill: parent
                    rotation: addNewFileRectangle.hovered ? 90 : 0
                    Behavior on rotation{NumberAnimation{duration: Oran7Theme.Primary.durationMid;easing.type: Easing.OutCubic}}
                    Oran7GradientPlusIcon {
                        anchors.centerIn: parent
                        width: addNewFileRectangle.initWidth * 0.55
                        height: width
                    }
                }

                // <<<<<<功能组件，打开文件对话框>>>>>>//
                Oran7FileDialog {
                    id: addNewFileRectangle_FileDialog
                    selectReset: true
                    fileMode: FileDialog.OpenFiles
                    onReady: {
                        root.addNewItemOfFiles(filesArray);
                    }
                }

                MouseArea {
                    id: addMusicMouseArea
                    anchors.centerIn: addNewFileRectangle
                    width: addNewFileRectangle.initWidth
                    height: width
                    onPressed: {
                        addNewFileRectangle.width = addNewFileRectangle.initWidth*0.95
                        addNewFileRectangle.height = addNewFileRectangle.initWidth*0.95
                    }
                    onReleased: {
                        addNewFileRectangle.width = addNewFileRectangle.initWidth
                        addNewFileRectangle.height = addNewFileRectangle.initWidth
                    }
                    onClicked: {
                        addNewFileRectangle_FileDialog.open();
                    }
                }
                HoverHandler{
                    id: addFileHoverHandler
                    enabled: true
                    acceptedDevices: PointerDevice.Mouse
                    onHoveredChanged: {
                        playlistReorder.setButtonCursor(addFileHoverHandler)
                        parent.hovered = hovered
                    }
                }
            }

            // ======== main of playlistFlickable ========
            ListView {
                id: playlistFlickable
                objectName: "playlistListView"
                model: root.renderedModel
                visible: root.renderedModel !== null

                boundsBehavior: Flickable.StopAtBounds
                // 由 Flickable 自己处理滚轮/触摸板，不额外抢占滚动事件。
                onMovementStarted: root.viewportInteracted()
                pixelAligned: true
                reuseItems: true

                property bool initialRevealPending: true
                property bool rowRevealPending: false
                property int entryStartIndex: -1
                readonly property bool entryReplayPending: entryStartIndex >= 0 && !initialRevealPending
                    && root.entryPageActive && root.enabled && root.renderedModel !== null
                onEntryReplayPendingChanged: if (entryReplayPending) scheduleEntryFrame()
                property bool viewportRefreshPending: false
                property bool hoverUpdatePending: false
                property bool scrollTraceActive: false
                readonly property real viewportWidth: Math.max(0, container.width - (root.simplifiedPresentation ? 20 : 0))
                readonly property real viewportHeight: Math.max(0, container.height - y)
                // Qt 6.7 会在 ListView 几何变化时清理复用池。拉伸中只在越过已布局范围时扩容。
                property real resizeWidth
                property real resizeHeight
                Binding on resizeWidth {
                    when: !root.interactiveResizing
                    restoreMode: Binding.RestoreNone
                    value: playlistFlickable.viewportWidth
                }
                Binding on resizeHeight {
                    when: !root.interactiveResizing
                    restoreMode: Binding.RestoreNone
                    value: playlistFlickable.viewportHeight
                }
                onViewportWidthChanged: {
                    if (root.interactiveResizing && viewportWidth > resizeWidth)
                        resizeWidth = viewportWidth + 128
                }
                onViewportHeightChanged: {
                    if (root.interactiveResizing && viewportHeight > resizeHeight)
                        resizeHeight = viewportHeight + 2 * (root.elementRectangleHeight + spacing)
                }
                readonly property bool scrollInProgress: moving || dragging || flicking || playlistScrollBar?.pressed === true
                onScrollInProgressChanged: {
                    if (!root.playlistFrameTrace) return
                    if (scrollInProgress && root.viewportPresentable && root.frameWindow) {
                        traceIdleTimer.stop()
                        if (!scrollTraceActive)
                            scrollTraceActive = root.playlistFrameTrace.begin(root.frameWindow)
                    } else if (scrollTraceActive) traceIdleTimer.restart()
                }
                function finishScrollTrace() {
                    traceIdleTimer.stop()
                    if (!scrollTraceActive) return
                    scrollTraceActive = false
                    root.playlistFrameTrace.end()
                }
                Component.onDestruction: if (scrollTraceActive) root.playlistFrameTrace?.end()
                Timer {
                    id: traceIdleTimer
                    interval: 160
                    onTriggered: playlistFlickable.finishScrollTrace()
                }
                function rowIntersectsViewport(row) {
                    return typeof row.revealReady === "boolean" && row.visible && row.height > 0
                        && row.y + row.height > contentY && row.y < contentY + viewportHeight
                }
                function scheduleViewportRefresh() {
                    if (!root.viewportPresentable) return
                    if (initialRevealPending) scheduleRowReveal()
                    else if (!root.interactiveResizing && !root.simplifiedPresentation && !viewportRefreshPending) {
                        viewportRefreshPending = true
                        Qt.callLater(refreshViewportRows)
                    }
                }
                function refreshViewportRows() {
                    if (!viewportRefreshPending) return
                    viewportRefreshPending = false
                    if (!root.viewportPresentable || root.interactiveResizing || initialRevealPending || !root.renderedModel
                            || width <= 0 || height <= 0) return
                    const started = root.playlistFrameTrace?.now()
                    // 窗口放大或页面返回时，先提交当前几何，再完成这一帧要露出的委托。
                    forceLayout()
                    for (const row of contentItem.children)
                        if (rowIntersectsViewport(row) && !row.revealReady)
                            row.completeForViewport()
                    root.playlistFrameTrace?.record("playlist_viewport_refresh", started)
                }
                Connections {
                    target: root.frameWindow
                    enabled: root.viewportPresentable
                        && (playlistFlickable.viewportRefreshPending || playlistFlickable.hoverUpdatePending
                            || playlistFlickable.rowRevealPending || playlistFlickable.entryReplayPending)
                    // 系统可能先提交新尺寸的帧，确保该帧同步场景图之前已补齐行。
                    function onAfterAnimating() {
                        root.playlistFrameTrace?.animationBoundary()
                        const started = root.playlistFrameTrace?.now()
                        playlistFlickable.refreshViewportRows()
                        playlistFlickable.revealReadyRows()
                        playlistFlickable.startPreparedEntry()
                        if (playlistFlickable.hoverUpdatePending) playlistFlickable.updateHoveredItem()
                        root.playlistFrameTrace?.record("playlist_frame_work", started)
                    }
                }
                // 首屏等待可见委托就绪，滚动中新就绪的行由各自的加载器显示。
                function scheduleRowReveal() {
                    if (!root.viewportPresentable || !initialRevealPending || !root.renderedModel
                            || rowRevealPending) return
                    rowRevealPending = true
                    if (root.frameWindow) root.frameWindow.update()
                    else Qt.callLater(revealReadyRows)
                }
                function revealReadyRows() {
                    if (!rowRevealPending) return
                    rowRevealPending = false
                    if (!root.viewportPresentable || !initialRevealPending || !root.renderedModel) return
                    const children = contentItem.children
                    const rows = children.filter(rowIntersectsViewport)
                    if (rows.length === 0) return
                    if (!scrollInProgress && rows.some(row => !row.revealReady)) return
                    const firstIndex = takeEntryRequest()
                    for (const child of children)
                        if (child.revealReady === true && !child.pooled)
                            child.reveal(firstIndex >= 0 && child.index >= firstIndex && rowIntersectsViewport(child))
                    initialRevealPending = false
                }

                // 滚动期间仅暂停过渡动画，仍按鼠标实际位置保留当前行高亮。
                readonly property bool hoverSuspended: moving || dragging || flicking || scrollQuietTimer.running
                    || viewportQuietTimer.running || entryReplayPending || root.interactiveResizing
                    || !root.viewportPresentable
                onMovingChanged: {
                    if (!moving) scrollQuietTimer.restart()
                    queueHoverUpdate()
                }
                Timer {
                    id: scrollQuietTimer
                    interval: 120
                }
                Timer {
                    id: viewportQuietTimer
                    interval: 120
                }

                spacing: root.listColumSpacing
                topMargin: root.listColumSpacing

                footer: Item {
                    width: playlistFlickable.width
                    height: Math.max(root.elementRectangleHeight + root.listColumSpacing * 2,
                                     root.bottomOverlayInset)
                }

                cacheBuffer: Math.max(height, root.elementRectangleHeight * 6)
                anchors.top: dive1.bottom
                anchors.topMargin: 2
                anchors.left: parent.left
                anchors.leftMargin: root.simplifiedPresentation ? 10 : 0
                width: root.interactiveResizing ? resizeWidth : viewportWidth
                height: root.interactiveResizing ? resizeHeight : viewportHeight
                clip: true

                property int playingIndex: -1 // '-1' of no item isPlaying ,what is paused statue
                property int itemSelected_index: -1
                property int itemHovered_index: -1
                property int playHoveredIndex: -1
                property int dragHoveredIndex: -1
                property Item playPointerRow: null
                property Item dragPointerRow: null
                function queueHandleHover(row, playHandle, hovered) {
                    if (playHandle) {
                        if (hovered || playPointerRow === row) playPointerRow = hovered ? row : null
                    } else {
                        if (hovered || dragPointerRow === row) dragPointerRow = hovered ? row : null
                    }
                    queueHoverUpdate()
                }
                function queueHoverUpdate() {
                    if (!root.viewportPresentable || root.interactiveResizing || !root.frameWindow || hoverUpdatePending) return
                    if (!playlistHoverHandler?.hovered && !playPointerRow && !dragPointerRow
                            && itemHovered_index < 0 && playHoveredIndex < 0 && dragHoveredIndex < 0) return
                    hoverUpdatePending = true
                    root.frameWindow.update()
                }
                // 统一命中视口中的鼠标；内容滚动也重新计算，不依赖逐行 HoverHandler 收到鼠标移动。
                function updateHoveredItem() {
                    hoverUpdatePending = false
                    if (!playlistHoverHandler) return
                    const started = root.playlistFrameTrace?.now()
                    let next = -1
                    let playIndex = -1
                    let dragIndex = -1
                    // 处理器独立挂在固定视口，坐标不随 contentItem 滚动。
                    var pointer = playlistHoverHandler.point.position
                    var point = mapFromItem(playlistPointerViewport, pointer.x, pointer.y)
                    if (playlistHoverHandler.hovered && !root.dragActive
                            && point.x >= 0 && point.x < width && point.y >= 0 && point.y < height) {
                        if (root.isMultiSelected) {
                            if (root.allowDragReorder && !root.searchActive)
                                dragIndex = playlistReorder.dragHandleIndexAt(point.x, point.y, false)
                        } else {
                            const candidate = indexAt(point.x + contentX, point.y + contentY)
                            const item = candidate >= 0 ? itemAtIndex(candidate) : null
                            if (item && item.visible) {
                                const local = item.mapFromItem(playlistFlickable, point.x, point.y)
                                if (item.contains(local)) {
                                    next = candidate
                                    const handle = item.playHandleItem
                                    if (handle && handle.contains(handle.mapFromItem(playlistFlickable, point)))
                                        playIndex = candidate
                                }
                            }
                        }
                    }
                    // 原生悬停处理器可先于视口收到手柄事件，只在停稳时补足这次命中。
                    if (!scrollInProgress && !root.dragActive) {
                        const playRow = playPointerRow
                        if (!root.isMultiSelected && playRow?.visible && !playRow.pooled
                                && (next < 0 || next === playRow.index)) {
                            next = playRow.index
                            playIndex = playRow.index
                        }
                        const dragRow = dragPointerRow
                        if (root.isMultiSelected && root.allowDragReorder && !root.searchActive
                                && dragIndex < 0 && dragRow?.visible && !dragRow.pooled)
                            dragIndex = dragRow.index
                    }
                    if (itemHovered_index !== next) itemHovered_index = next
                    if (playHoveredIndex !== playIndex) playHoveredIndex = playIndex
                    if (dragHoveredIndex !== dragIndex) dragHoveredIndex = dragIndex
                    root.playlistFrameTrace?.record("playlist_hover", started)
                }
                onContentXChanged: queueHoverUpdate()
                onCountChanged: queueHoverUpdate()
                onWidthChanged: {
                    viewportQuietTimer.restart()
                    queueHoverUpdate()
                }
                onHeightChanged: {
                    viewportQuietTimer.restart()
                    queueHoverUpdate()
                    scheduleViewportRefresh()
                }

                property int indexWidth: 30
                property int titleWidth: root.titleTopLabelWidth
                property int albumWidth: root.albumTopLabelWidth
                property int timeWidth: root.timeSizeTopLabelWidth

                property int indexLeftMargin: 10
                property int titleLeftMargin: 45
                property int albumLeftMargin: titleLeftMargin + titleWidth + 10
                property int timeLeftMargin: albumLeftMargin + albumWidth + 20

                ScrollBar.vertical: ScrollBar {
                    id: playlistScrollBar
                    parent: root.simplifiedPresentation || root.interactiveResizing ? container : playlistFlickable
                    anchors.top: playlistFlickable.top
                    height: playlistFlickable.viewportHeight
                    onPressedChanged: if (pressed) root.viewportInteracted()
                    anchors.right: parent.right
                    anchors.rightMargin: 0
                    width: 10
                }

                function requestEntry(startIndex) {
                    if (!root.entryPageActive || !root.animatePageEntry) return
                    const firstIndex = Math.max(0, startIndex ?? 0)
                    entryStartIndex = entryStartIndex < 0 ? firstIndex : Math.min(entryStartIndex, firstIndex)
                    if (initialRevealPending) scheduleRowReveal()
                }
                function scheduleEntryFrame() {
                    if (!root.viewportPresentable || !entryReplayPending) return
                    scheduleViewportRefresh()
                    if (root.frameWindow) root.frameWindow.update()
                    else Qt.callLater(startPreparedEntry)
                }
                function takeEntryRequest() {
                    const firstIndex = root.entryPageActive && root.enabled && root.animatePageEntry && !scrollInProgress
                        ? entryStartIndex : -1
                    entryStartIndex = -1
                    return firstIndex
                }
                function startPreparedEntry() {
                    if (!entryReplayPending) return
                    if (!root.viewportPresentable || root.renderedModel !== root.listModel) return
                    const rows = contentItem.children.filter(row => rowIntersectsViewport(row)
                        && row.index >= entryStartIndex)
                    // 等待异步行与装饰就绪，再由各行委托同时开始淡入。
                    if (rows.some(row => !row.revealReady)) {
                        if (root.frameWindow) root.frameWindow.update()
                        return
                    }
                    if (takeEntryRequest() >= 0)
                        for (const row of rows) row.reveal(true)
                }

                onContentYChanged: {
                    // Flickable 移动期间已经暂停 hover 动画，无需每帧重启定时器。
                    if (!moving && !dragging && !flicking) scrollQuietTimer.restart()
                    scheduleRowReveal()
                    queueHoverUpdate()
                }

                delegate: root.renderedModel ? playlistDelegate : null
                Component {
                    id: playlistDelegate
                    Oran7PlaylistRowLoader {
                        view: root
                        listView: playlistFlickable
                        reorderController: playlistReorder
                        animationEnabled: root.viewportPresentable && root.enabled && root.entryPageActive
                    }
                }
            }
            // 与 ListView 同级，避免 Flickable 把处理器自动挂入可滚动的 contentItem。
            Item {
                id: playlistPointerViewport
                anchors.top: playlistFlickable.top
                anchors.left: playlistFlickable.left
                width: playlistFlickable.viewportWidth
                height: playlistFlickable.viewportHeight
                z: playlistFlickable.z - 1
                HoverHandler {
                    id: playlistHoverHandler
                    blocking: false
                    acceptedDevices: PointerDevice.Mouse
                    onPointChanged: playlistFlickable.queueHoverUpdate()
                    onHoveredChanged: playlistFlickable.queueHoverUpdate()
                }
            }

            // ===== 空列表占位提示：当前页签模型为空时，在列表中间显示渐变大字（内容由 pageEmptyHintTexts 提供）=====
            Item {
                id: emptyHintArea
                visible: root.currentEmptyHintText.length > 0
                        && root.listModel && root.listModel.count === 0
                        && !root.isMultiSelected
                anchors.horizontalCenter: playlistPointerViewport.horizontalCenter
                anchors.verticalCenter: playlistPointerViewport.verticalCenter
                z: 5

                Oran7GradientMask {
                    anchors.centerIn: parent
                    width: emptyHintLabel.implicitWidth
                    height: emptyHintLabel.implicitHeight
                    gradientColorIndex: 0
                    dynamicGradient: true
                    gradientMaskEnabled: true
                    transitionDuration: 1000
                    dynamicInterval: 1000

                    Label {
                        id: emptyHintLabel
                        text: root.currentEmptyHintText
                        font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
                        font.bold: false
                        font.pixelSize: 20
                        color: "white"
                    }
                }
            }
        }
    }
}
