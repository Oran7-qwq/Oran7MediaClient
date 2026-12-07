import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtQml.WorkerScript
import "Oran7CoverWallLayout.mjs" as WallLayout

// 双向地图视口，环形复用附近的拼块；不复制歌单、不创建与歌曲总数等量的控件。
Item {
    id: root
    objectName: "coverWall"
    property var sourceModel: null
    property var currentTrack: ({})
    property bool playbackPlaying: false
    property bool playbackOpening: false
    onPlaybackPlayingChanged: if (followPlayingSelection) queueVisibilityUpdate()
    property color playingAccentColor: "#9ed4ff"
    property color maskColor: "#090c12"
    property real maskOpacity: 1.0
    property bool active: true
    property real scrollSensitivity: 0.8
    property real dragSensitivity: 0.85
    readonly property bool moving: dragPan.gestureInProgress || viewport.moving
    property bool precisionPanActive: false
    readonly property bool navigating: moving || precisionPanActive
    readonly property var layoutTrace: typeof Oran7CoverWallLayoutTiming === "undefined"
        ? null : Oran7CoverWallLayoutTiming
    onNavigatingChanged: {
        if (navigating) stopEntranceWave()
        if (navigating && active && visible) layoutTrace?.begin(artworkWindow)
        if (!navigating) {
            layoutTrace?.end()
            wakeArtworkRequests()
            if (autoSelectPending || deferredPlaybackLayout || (playbackPlaying && followPlayingSelection))
                queueVisibilityUpdate()
        }
    }
    property real cellSize: 77
    property real gap: 6
    readonly property real pitch: cellSize + gap
    readonly property real blockWidth: pitch * WallLayout.blockColumns
    readonly property real blockHeight: pitch * WallLayout.blockRows
    readonly property real selectedCoverSide: pitch * WallLayout.focusSpan - gap
    readonly property int cardCapacity: blockPool.count * WallLayout.cardSlotCount
    readonly property point cameraPosition: Qt.point(worldOriginX + viewport.contentX, worldOriginY + viewport.contentY)
    property point visibilityCamera: Qt.point(0, 0)
    property bool updatingViewportOffset: false
    property bool cameraPublicationPending: false
    onCameraPositionChanged: {
        if (updatingViewportOffset) return
        // 惯性期 Flickable 会分别更新横纵轴，同帧只用最终坐标裁剪。
        if (viewport?.moving) {
            if (!cameraPublicationPending) {
                cameraPublicationPending = true
                requestWallFrame()
            }
        } else publishCamera()
    }
    readonly property rect emptyCells: Qt.rect(0, 0, 0, 0)
    readonly property bool hasVisibleArea: pitch > 0 && width > 0 && height > 0
    // 静止卡片的四边落在整数网格上，只有相机跨过可能出入视口的格线才通知卡片。
    readonly property rect visibleCells: {
        if (!hasVisibleArea) return emptyCells
        const camera = visibilityCamera
        const left = Math.floor((camera.x + gap) / pitch)
        const top = Math.floor((camera.y + gap) / pitch)
        return Qt.rect(left, top, Math.ceil((camera.x + width) / pitch) - left,
            Math.ceil((camera.y + height) / pitch) - top)
    }
    property var renderModel: null
    property int sourceCount: 0
    property int anchorIndex: 0
    property int poolColumns: 1
    property int poolRows: 1
    property real worldOriginX: 0
    property real worldOriginY: 0
    property bool initialized: false
    property string selectedTile: ""
    property string playbackRelocationTile: ""
    property var deferredPlaybackLayout: null
    property var playbackArrival: null
    readonly property var selectedSlot: WallLayout.parseTileKey(selectedTile)
    property var layoutOverrides: ({})
    property var layoutFromRects: ({})
    property var layoutBlockBounds: ({})
    property real layoutProgress: 1
    readonly property bool layoutTransitioning: layoutAnimation.running
    readonly property bool layoutInterpolating: Object.keys(layoutFromRects).length > 0
    property bool layoutResizePending: false
    property var layoutWorker: null
    property int layoutRequestId: 0
    property int runningLayoutRequest: 0
    property var pendingLayoutRequest: null
    property bool sourceDirty: true
    property bool sourceStructureDirty: true
    property bool catalogDirty: true
    property var changedRowRanges: []
    property bool followPlayingSelection: true
    property bool autoSelectPending: true
    property var cardRegistry: []
    property var viewportCards: new Set()
    property var refillCards: new Set()
    property var visibleCoverOwners: new Map()
    property bool coverOwnersDirty: true
    property string reservedCoverKey: ""
    readonly property var emptyTrack: ({})
    property var coverCatalog: []
    readonly property var playbackCoverEntry: currentTrackIdentity ? coverCatalog.find(entry => isCurrent(entry.track)) : null
    property var coversByKey: new Map()
    property var pendingArtwork: new Set()
    property var leavingArtwork: new Set()
    property bool artworkPending: false
    property var decodedArtwork: new Set()
    property bool artworkPresentationPending: false
    readonly property var artworkWindow: root.Window.window
    onArtworkWindowChanged: requestWallFrame()
    onVisibleChanged: {
        if (!visible) layoutTrace?.end()
        requestWallFrame()
    }
    property bool visibilityUpdatePending: false
    // 高速平移只补视口和一格余量，原有外围拼块留作备用，停稳后再补齐外圈。
    readonly property rect poolRegion: {
        if (!initialized) return Qt.rect(0, 0, 0, 0)
        if (!navigating) return Qt.rect(viewport.firstColumn, viewport.firstRow, poolColumns, poolRows)
        const camera = visibilityCamera
        const firstColumn = Math.floor((camera.x - pitch) / blockWidth)
        const firstRow = Math.floor((camera.y - pitch) / blockHeight)
        const lastColumn = Math.ceil((camera.x + width + pitch) / blockWidth)
        const lastRow = Math.ceil((camera.y + height + pitch) / blockHeight)
        return Qt.rect(firstColumn, firstRow, lastColumn - firstColumn, lastRow - firstRow)
    }
    onPoolRegionChanged: requestPoolUpdate()
    function flushCameraUpdates() {
        requestPoolUpdate()
        queueVisibilityUpdate()
    }
    property int pooledFirstColumn: 2147483647
    property int pooledFirstRow: 2147483647
    property int pooledColumns: 0
    property int pooledRows: 0
    property bool destroying: false
    readonly property string currentTrackIdentity: trackIdentity(currentTrack)
    signal trackActivated(var model, int index)
    signal togglePlaybackRequested
    property var poolIndexByPosition: new Map()
    ListModel { id: blockPool }

    // 切入封面阵列时的入场动画：聚焦封面提前居中就位，其余封面在纯底色画布上从左上到右下由小方块放大淡入（保留暗色遮罩）。
    property real entranceWave: -1.0
    property bool entranceActive: false
    property bool entranceCenterPending: false
    function findVisiblePlayingCard() {
        let best = null
        let bestDist = Infinity
        const centerX = cameraPosition.x + width * 0.5
        const centerY = cameraPosition.y + height * 0.5
        for (const card of viewportCards) {
            if (!card || !card.inViewport || !card.artworkVisible || !card.currentCover) continue
            const rect = card.localRect
            const dx = card.blockHost.worldX + rect.x + rect.width * 0.5 - centerX
            const dy = card.blockHost.worldY + rect.y + rect.height * 0.5 - centerY
            const d = dx * dx + dy * dy
            if (card.tileKey === selectedTile || d < bestDist) {
                best = card
                bestDist = d
                if (card.tileKey === selectedTile) break
            }
        }
        return best
    }
    // 可视区域内没有当前播放歌曲时，在可视区域外部生成预排焦点拼块，再将相机移动居中过去。
    function relocateOffscreenPlaybackFocus() {
        if (!active || !initialized || !playbackCoverEntry || width <= 0 || height <= 0) return false
        const cam = cameraPosition
        const baseCol = Math.floor((cam.x + width) / blockWidth) + 1
        const baseRow = Math.floor((cam.y + height * 0.5) / blockHeight)
        let targetCol = baseCol
        let targetRow = baseRow
        let blockKey = targetCol + "," + targetRow
        let bounds = Qt.rect(targetCol * blockWidth, targetRow * blockHeight, blockWidth, blockHeight)
        for (let ahead = 0; ahead < 4; ++ahead) {
            const c = baseCol + ahead
            const k = c + "," + baseRow
            const b = Qt.rect(c * blockWidth, baseRow * blockHeight, blockWidth, blockHeight)
            if (!layoutBlockBounds[k] && !intersectsCamera(b, cam)) {
                targetCol = c
                targetRow = baseRow
                blockKey = k
                bounds = b
                break
            }
        }
        const layout = WallLayout.playbackBlockRects(targetCol, targetRow, false, false, pitch, gap)
        const focusRect = layout.rects[layout.tileKey]
        if (!focusRect) return false

        invalidateLayoutRequest()
        layoutAnimation.stop()
        layoutOverrides = ({})
        layoutFromRects = ({})
        layoutBlockBounds = ({})
        deferredPlaybackLayout = null
        playbackRelocationTile = ""

        playbackArrival = {
            key: blockKey,
            bounds: bounds,
            tileKey: layout.tileKey,
            slot: layout.slot,
            rects: layout.rects,
            splitSlots: layout.splitSlots
        }

        viewport.cancelFlick()
        const targetCamX = focusRect.x + focusRect.width * 0.5 - width * 0.5
        const targetCamY = focusRect.y + focusRect.height * 0.5 - height * 0.5
        const homeX = viewport.contentWidth / 2
        const homeY = viewport.contentHeight / 2
        setViewportOffset(homeX, homeY, targetCamX - homeX, targetCamY - homeY)
        reconcilePool()

        const incoming = cardAt(blockKey, layout.slot)
        if (incoming) {
            assignTrack(incoming, playbackCoverEntry.index, playbackCoverEntry.track, true, playbackCoverEntry.assignment)
            incoming.coverAssignedInView = true
        }
        autoSelectPending = false
        coverOwnersDirty = true
        selectedTile = layout.tileKey
        visibilityUpdatePending = true
        updateVisibleCovers()
        wakeArtworkRequests()
        return true
    }
    function ensurePlayingCoverForEntrance() {
        if (!active || width <= 0 || height <= 0) return false
        updatePool()
        if (sourceDirty || catalogDirty) updateSource()
        if (visibilityUpdatePending) updateVisibleCovers()

        if (followPlayingSelection && playbackCoverEntry) {
            const visiblePlaying = findVisiblePlayingCard()
            if (visiblePlaying) {
                autoSelectPending = false
                if (selectedTile !== visiblePlaying.tileKey) {
                    selectedTile = visiblePlaying.tileKey
                }
                return centerOnSelectedTile()
            }
            if (relocateOffscreenPlaybackFocus())
                return true
        }
        return centerOnSelectedTile()
    }
    function centerOnSelectedTile() {
        if (!selectedTile || width <= 0 || height <= 0) return false
        const rect = displayedRect(selectedTile)
        if (!rect || rect.width <= 0 || rect.height <= 0) return false
        viewport.cancelFlick()
        const targetCamX = rect.x + rect.width * 0.5 - width * 0.5
        const targetCamY = rect.y + rect.height * 0.5 - height * 0.5
        const homeX = viewport.contentWidth / 2
        const homeY = viewport.contentHeight / 2
        setViewportOffset(homeX, homeY, targetCamX - homeX, targetCamY - homeY)
        flushCameraUpdates()
        return true
    }
    function prepareEntrance() {
        if (entranceWaveSeq.running) entranceWaveSeq.stop()
        entranceWave = -0.08
        entranceActive = true
        entranceCenterPending = !ensurePlayingCoverForEntrance()
        for (const card of cardRegistry) {
            if (!card) continue
            card.entranceReveal = (!entranceCenterPending && card.selected) ? 1.0 : 0.0
        }
    }
    function playEntranceWave() {
        if (width <= 0 || height <= 0) {
            clearEntranceWave()
            return
        }
        if (!entranceActive) prepareEntrance()
        else if (entranceCenterPending) {
            entranceCenterPending = !ensurePlayingCoverForEntrance()
            for (const card of cardRegistry) {
                if (!card) continue
                card.entranceReveal = card.selected ? 1.0 : 0.0
            }
        }
        entranceWaveSeq.restart()
    }
    function stopEntranceWave() {
        if (entranceWaveSeq.running) entranceWaveSeq.stop()
        clearEntranceWave()
    }
    function clearEntranceWave() {
        entranceActive = false
        entranceCenterPending = false
        entranceWave = -1.0
        for (const card of cardRegistry) {
            if (card && card.entranceReveal !== 1.0) card.entranceReveal = 1.0
        }
    }
    function applyEntranceWave() {
        if (!entranceActive || width <= 0 || height <= 0) return
        const invW = 1.0 / width
        const invH = 1.0 / height
        const wave = entranceWave
        for (const card of viewportCards) {
            if (!card || !card.visible || card.emptySlot) continue
            if (card.selected) {
                if (card.entranceReveal !== 1.0) card.entranceReveal = 1.0
                continue
            }
            const rect = screenRect(card)
            const cx = Math.max(0, Math.min(1, (rect.x + rect.width * 0.5) * invW))
            const cy = Math.max(0, Math.min(1, (rect.y + rect.height * 0.5) * invH))
            const diag = cx * 0.56 + cy * 0.44
            const t = Math.max(0, Math.min(1, (wave - diag) / 0.28))
            const inv = 1 - t
            const reveal = 1 - inv * inv * inv
            if (card.entranceReveal !== reveal) card.entranceReveal = reveal
        }
    }
    onEntranceWaveChanged: applyEntranceWave()
    SequentialAnimation {
        id: entranceWaveSeq
        PauseAnimation { duration: 40 }
        NumberAnimation {
            target: root
            property: "entranceWave"
            from: -0.08
            to: 1.34
            duration: 860
            easing.type: Easing.InOutSine
        }
        onFinished: root.clearEntranceWave()
    }

    // 模型只追加新块或回收屏外块，缩小窗口时保留备用块及其图片缓存。
    function reconcilePool() {
        if (!active || !initialized) return
        const region = poolRegion
        const firstColumn = region.x, firstRow = region.y
        if (firstColumn === pooledFirstColumn && firstRow === pooledFirstRow
                && region.width === pooledColumns && region.height === pooledRows) return
        const started = layoutTrace?.now()
        const protectedKeys = new Set(), missing = []
        for (let row = firstRow; row < firstRow + region.height; ++row)
            for (let column = firstColumn; column < firstColumn + region.width; ++column) {
                const key = column + "," + row
                protectedKeys.add(key)
                if (!poolIndexByPosition.has(key)) missing.push({key: key, variant: WallLayout.blockVariant(column, row)})
            }
        pooledFirstColumn = firstColumn; pooledFirstRow = firstRow
        pooledColumns = region.width; pooledRows = region.height
        // 视口仍在已有拼块内时，不读取 ListModel，也不用扫描卡片找可回收项。
        if (!missing.length) {
            layoutTrace?.record("pool", started)
            return
        }
        const spare = []
        for (const card of viewportCards)
            if (card.inViewport) protectedKeys.add(card.blockHost.positionKey)
        for (const [key, slot] of poolIndexByPosition) {
            if (protectedKeys.has(key)) continue
            spare.push({key: key, slot: slot, variant: blockRepeater.itemAt(slot)?.variant})
        }
        // 同一版式的块优先复用，位置更新时可直接沿用其卡片的局部几何和分割槽位。
        for (const target of missing) {
            const index = spare.findIndex(block => block.variant === target.variant)
            if (index >= 0) target.previous = spare.splice(index, 1)[0]
        }
        let nextSpare = 0
        for (const target of missing) {
            const key = target.key
            const previous = target.previous || spare[nextSpare++]
            if (previous) {
                const slot = previous.slot
                poolIndexByPosition.delete(previous.key)
                poolIndexByPosition.set(key, slot)
                // 横纵坐标一起提交，对角平移时卡片只回收一次。
                blockPool.setProperty(slot, "positionKey", key)
            } else {
                poolIndexByPosition.set(key, blockPool.count)
                blockPool.append({positionKey: key})
            }
        }
        layoutTrace?.record("pool", started)
    }
    function requestPoolUpdate() {
        const region = poolRegion
        if (region.x !== pooledFirstColumn || region.y !== pooledFirstRow
                || region.width !== pooledColumns || region.height !== pooledRows) {
            if (active && !poolUpdateTimer.running) poolUpdateTimer.start()
        }
    }
    Timer { id: poolUpdateTimer; interval: 0; onTriggered: root.reconcilePool() }
    Timer {
        id: precisionPanIdle
        interval: 100
        onTriggered: root.precisionPanActive = false
    }

    function displayedRect(key, slot = WallLayout.parseTileKey(key)) {
        const prepared = playbackArrival?.rects[key]
        if (prepared) return prepared
        const target = layoutOverrides[key] || WallLayout.slotRect(slot.column, slot.row, slot.slot, pitch, gap)
        const from = layoutFromRects[key]
        return from ? WallLayout.interpolateRect(from, target, layoutProgress) : target
    }
    function screenRect(card) {
        const rect = card.localRect
        return Qt.rect(card.blockHost.worldX + rect.x - cameraPosition.x,
            card.blockHost.worldY + rect.y - cameraPosition.y, rect.width, rect.height)
    }
    function hasFocusSize(rect) {
        return !!rect && rect.width === selectedCoverSide && rect.height === selectedCoverSide
    }
    function applyLayout(next) {
        const relocating = playbackRelocationTile.length > 0
        if (selectedSlot && !hasFocusSize(next[selectedTile])) return
        // 后台结果可能在下一次手势中返回，停稳并确认槽位后再提交。
        if (relocating && navigating) { deferredPlaybackLayout = next; return }
        const started = layoutTrace?.now()
        const keys = new Set(Object.keys(layoutOverrides).concat(Object.keys(layoutFromRects), Object.keys(next),
            Object.keys(playbackArrival?.rects || {})))
        const current = Object.create(null), bounds = Object.create(null)
        for (const key of keys) {
            const slot = WallLayout.parseTileKey(key)
            const to = next[key] || WallLayout.slotRect(slot.column, slot.row, slot.slot, pitch, gap)
            const from = displayedRect(key, slot)
            const changed = from.x !== to.x || from.y !== to.y || from.width !== to.width || from.height !== to.height
            if (changed) current[key] = from
            const blockKey = slot.column + "," + slot.row
            const block = bounds[blockKey] || {left: slot.column * blockWidth, top: slot.row * blockHeight,
                right: (slot.column + 1) * blockWidth, bottom: (slot.row + 1) * blockHeight, interpolates: false, splitSlots: []}
            if (slot.slot >= WallLayout.slots.length && ((from.width > 0 && from.height > 0) || (to.width > 0 && to.height > 0)))
                block.splitSlots.push(slot.slot)
            block.left = Math.min(block.left, from.x, to.x)
            block.top = Math.min(block.top, from.y, to.y)
            block.right = Math.max(block.right, from.x + Math.max(0, from.width), to.x + Math.max(0, to.width))
            block.bottom = Math.max(block.bottom, from.y + Math.max(0, from.height), to.y + Math.max(0, to.height))
            block.interpolates = block.interpolates || changed
            bounds[blockKey] = block
        }
        layoutAnimation.stop()
        playbackArrival = null
        layoutBlockBounds = bounds
        layoutFromRects = current
        layoutOverrides = next
        if (Object.keys(current).length) {
            layoutProgress = 0
            layoutAnimation.duration = relocating ? 240 : 380
            layoutAnimation.easing.type = relocating ? Easing.InOutCubic : Easing.OutCubic
            layoutAnimation.start()
        }
        layoutTrace?.record("reflow_commit", started)
    }
    NumberAnimation {
        id: layoutAnimation
        target: root; property: "layoutProgress"
        from: 0; to: 1
        onFinished: root.layoutFromRects = ({})
    }
    Component {
        id: layoutWorkerComponent
        WorkerScript {
            source: "Oran7CoverWallLayoutWorker.mjs"
            onMessage: message => {
                root.runningLayoutRequest = 0
                if (root.active && message.id === root.layoutRequestId) {
                    if (root.playbackRelocationTile) root.deferredPlaybackLayout = message.rects
                    else root.applyLayout(message.rects)
                    root.queueVisibilityUpdate()
                }
                root.sendPendingLayout()
            }
        }
    }
    function invalidateLayoutRequest() {
        ++layoutRequestId
        pendingLayoutRequest = null
        deferredPlaybackLayout = null
    }
    function sendPendingLayout() {
        if (runningLayoutRequest || !pendingLayoutRequest) return
        runningLayoutRequest = pendingLayoutRequest.id
        layoutWorker.sendMessage(pendingLayoutRequest)
        pendingLayoutRequest = null
    }
    function reflowLayout() {
        invalidateLayoutRequest()
        if (playbackArrival?.tileKey === selectedTile) { layoutResizePending = false; return }
        const focus = WallLayout.parseTileKey(selectedTile)
        if (!initialized || !focus) { layoutResizePending = false; applyLayout({}); return }
        // 在原始地图坐标中覆盖整个可见区，跨拼块共同承担面积变化。
        let firstColumn = viewport.firstColumn
        let firstRow = viewport.firstRow
        let lastColumn = firstColumn + poolColumns
        let lastRow = firstRow + poolRows
        if (focus.column < firstColumn || focus.column >= lastColumn
                || focus.row < firstRow || focus.row >= lastRow) {
            const item = cardAt(focus.column + "," + focus.row, focus.slot)
            const rect = item ? screenRect(item) : null
            if (!rect || rect.x >= width || rect.y >= height || rect.x + rect.width <= 0 || rect.y + rect.height <= 0) return
            firstColumn = Math.min(firstColumn, focus.column)
            firstRow = Math.min(firstRow, focus.row)
            lastColumn = Math.max(lastColumn, focus.column + 1)
            lastRow = Math.max(lastRow, focus.row + 1)
        }
        const previousKeys = new Set(Object.keys(layoutOverrides).concat(Object.keys(layoutFromRects),
            Object.keys(playbackArrival?.rects || {})))
        const previous = previousKeys.size ? Object.create(null) : null
        for (const key of previousKeys) previous[key] = displayedRect(key)
        layoutResizePending = false
        const columns = lastColumn - firstColumn, rows = lastRow - firstRow
        // 播放封面跨区和大视口重排交给后台，连续请求只保留最新一轮。
        if (playbackRelocationTile || columns * rows > 12) {
            if (!layoutWorker) layoutWorker = layoutWorkerComponent.createObject(root)
            if (layoutWorker) {
                pendingLayoutRequest = {id: layoutRequestId, column: firstColumn, row: firstRow, columns: columns,
                    rows: rows, focus: focus, pitch: pitch, gap: gap, previous: previous}
                sendPendingLayout()
                return
            }
        }
        const started = layoutTrace?.now()
        const rects = WallLayout.packRegion(firstColumn, firstRow, columns, rows, focus, pitch, gap, previous)
        layoutTrace?.record("region_solver_gui", started)
        applyLayout(rects)
        queueVisibilityUpdate()
    }
    function scheduleLayoutResize() {
        invalidateLayoutRequest()
        layoutResizePending = true
        updatePool()
        resizeLayoutTimer.restart()
        queueVisibilityUpdate()
    }
    function trackIdentity(track) {
        if (!track) return ""
        const source = String(track.path || track.filepath || track.url || track.trackId || "")
        const id = source || (track.songId > 0 ? String(track.songId) : "")
        return id ? String(track.provider || "") + "|" + id : ""
    }
    function renderTrack(track, key) {
        const cover = String(track?.cover || track?.icon || "")
        return {trackId: String(track?.trackId || ""), path: String(track?.path || track?.filepath || track?.url || ""),
            title: String(track?.title || track?.music_name || ""), artist: String(track?.artist || track?.music_artist || ""),
            cover: cover, coverKey: key ?? WallLayout.coverIdentity(cover),
            provider: String(track?.provider || ""), songId: track?.songId || 0}
    }
    function assignTrack(card, index, next, visible = card.artworkVisible, ready = null) {
        const previousState = card.coverAssignment
        const previous = previousState?.track ?? emptyTrack
        // 回收槽位换成另一张封面时，直接发布曲库已准备好的状态。
        if (ready && previous.coverKey !== next.coverKey) {
            card.coverAssignment = ready
            return
        }
        let track = previous
        if (previous !== next) {
            // 同一封面沿用已解码的 URL，行号和曲目快照一起通知卡片绑定。
            const cover = card.artworkDecoded && next.coverKey && next.coverKey === previous.coverKey ? previous.cover : next.cover
            if (next.trackId !== previous.trackId || next.path !== previous.path || next.songId !== previous.songId
                    || next.provider !== previous.provider || next.title !== previous.title || next.artist !== previous.artist
                    || cover !== previous.cover)
                track = cover === next.cover ? next : Object.assign({}, next, {cover: cover})
        }
        if (index === previousState?.index && track === previous && visible === previousState.visible) return
        card.coverAssignment = ready && track === next ? ready : {index: index, track: track, visible: visible}
    }
    function clearTrackRow(card, hideArtwork = false) {
        const state = card.coverAssignment
        if (state && (state.index >= 0 || (hideArtwork && state.visible)))
            card.coverAssignment = {index: -1, track: state.track, visible: !hideArtwork && state.visible}
    }
    function updateSource() {
        if (!active) return
        const changed = renderModel !== sourceModel
        const nextCount = sourceModel ? sourceModel.count : 0
        if (!changed && nextCount === sourceCount && !sourceDirty && !catalogDirty) return
        coverOwnersDirty = true
        const started = layoutTrace?.now()
        const structural = changed || sourceStructureDirty || nextCount !== sourceCount
        const ranges = changedRowRanges
        changedRowRanges = []
        renderModel = sourceModel
        sourceCount = nextCount
        sourceDirty = false
        sourceStructureDirty = false
        if (changed && followPlayingSelection) autoSelectPending = true
        const snapshots = new Map(), normalizedCovers = new Map()
        const hasCoverSnapshot = typeof renderModel?.coverTrackAt === "function"
        function coverKey(cover) {
            if (!cover) return ""
            if (!normalizedCovers.has(cover)) normalizedCovers.set(cover, WallLayout.coverIdentity(cover))
            return normalizedCovers.get(cover)
        }
        function snapshot(index) {
            if (!snapshots.has(index)) {
                const track = hasCoverSnapshot ? renderModel.coverTrackAt(index) : renderModel.get(index)
                snapshots.set(index, renderTrack(track, coverKey(track?.cover || track?.icon)))
            }
            return snapshots.get(index)
        }
        const hasCoverAccessor = typeof renderModel?.coverAt === "function"
        function keyAt(index) {
            if (snapshots.has(index)) return snapshots.get(index).coverKey
            if (hasCoverAccessor) return coverKey(renderModel.coverAt(index))
            const track = renderModel.get(index)
            return coverKey(track?.cover || track?.icon)
        }
        let lookup = null
        function locate(track, hint) {
            const identity = root.trackIdentity(track)
            if (!identity || !renderModel) return -1
            if (hint >= 0 && hint < sourceCount && root.trackIdentity(snapshot(hint)) === identity) return hint
            if (typeof renderModel.indexOfSource === "function" && track.path) {
                const index = renderModel.indexOfSource(track.path)
                if (index >= 0 && root.trackIdentity(snapshot(index)) === identity) return index
            }
            // 隔离 fixture 及外部模型可能没有身份查询；每批只构建一次临时索引。
            if (!lookup) {
                lookup = Object.create(null)
                for (let index = 0; index < sourceCount; ++index) lookup[root.trackIdentity(renderModel.get(index))] = index
            }
            return lookup[identity] === undefined ? -1 : lookup[identity]
        }
        function touched(index) { return ranges.some(range => index >= range[0] && index <= range[1]) }
        if (structural) {
            // 行号变化或数据源切换时按身份重定位，保留现有卡片、选择和已解码的封面。
            for (const card of cardRegistry) {
                if (card.sourceIndex < 0) continue
                const index = locate(card.track, card.sourceIndex)
                if (index >= 0) assignTrack(card, index, snapshot(index))
                else clearTrackRow(card)
            }
            catalogDirty = true
        } else {
            for (const card of cardRegistry) {
                if (card.sourceIndex < 0 || !touched(card.sourceIndex)) continue
                const index = locate(card.track, card.sourceIndex)
                if (index >= 0) assignTrack(card, index, snapshot(index))
                else clearTrackRow(card)
            }
            for (const entry of coverCatalog) {
                if (!touched(entry.index)) continue
                const next = snapshot(entry.index)
                if (trackIdentity(next) !== trackIdentity(entry.track) || next.coverKey !== entry.key)
                    catalogDirty = true
                else {
                    entry.track = next
                    entry.assignment = {index: entry.index, track: next, visible: true}
                }
            }
            if (!catalogDirty && ranges.length) {
                for (const range of ranges) {
                    for (let index = Math.max(0, range[0]); index <= Math.min(sourceCount - 1, range[1]); ++index) {
                        const key = keyAt(index)
                        if (key && !coversByKey.has(key)) { catalogDirty = true; break }
                    }
                    if (catalogDirty) break
                }
            }
        }
        if (catalogDirty) {
            anchorIndex = 0
            if (renderModel && typeof renderModel.indexOfSource === "function" && currentTrack?.path) {
                const index = renderModel.indexOfSource(currentTrack.path)
                if (index >= 0) anchorIndex = index
            }
            const catalog = [], byKey = new Map()
            const limit = Math.max(32, cardCapacity)
            function appendCover(index, offset) {
                const key = keyAt(index)
                if (!key || byKey.has(key)) return
                const track = snapshot(index)
                const entry = {index: index, key: key, offset: offset, track: track,
                    assignment: {index: index, track: track, visible: true}}
                byKey.set(key, entry)
                catalog.push(entry)
            }
            if (typeof renderModel?.distinctCoverRows === "function") {
                // 在模型内跳过空封面及完全相同的地址。尺寸参数去重仍由同一套封面身份规则处理。
                let offset = 0
                let batchLimit = limit
                while (offset < sourceCount && catalog.length < limit) {
                    const first = (anchorIndex + offset) % sourceCount
                    const length = Math.min(sourceCount - first, sourceCount - offset)
                    const rows = renderModel.distinctCoverRows(first, first + length, batchLimit)
                    for (const index of rows) {
                        appendCover(index, offset + index - first)
                        if (catalog.length === limit) break
                    }
                    offset += rows.length === batchLimit ? rows[rows.length - 1] - first + 1 : length
                    // 尺寸变体较多时放宽批次，避免后半段退化为逐行查询。
                    batchLimit = Math.min(4096, batchLimit * 2)
                }
            } else {
                for (let offset = 0; offset < sourceCount && catalog.length < limit; ++offset)
                    appendCover((anchorIndex + offset) % sourceCount, offset)
            }
            coverCatalog = catalog
            coversByKey = byKey
            catalogDirty = false
        }
        layoutTrace?.record("catalog_refresh", started)
        queueVisibilityUpdate()
    }
    function invalidateSource(structural = true) {
        sourceDirty = true
        sourceStructureDirty = sourceStructureDirty || structural
        if (active && !sourceRefreshTimer.running) sourceRefreshTimer.start()
    }
    function updateRows(first, last) {
        const start = typeof first.row === "function" ? first.row() : first.row
        const end = typeof last.row === "function" ? last.row() : last.row
        if (!Number.isInteger(start) || !Number.isInteger(end)) { invalidateSource(); return }
        const lastRange = changedRowRanges[changedRowRanges.length - 1]
        if (lastRange && start <= lastRange[1] + 1 && end >= lastRange[0] - 1) {
            lastRange[0] = Math.min(start, lastRange[0])
            lastRange[1] = Math.max(end, lastRange[1])
        } else changedRowRanges.push([start, end])
        invalidateSource(false)
    }
    Timer { id: sourceRefreshTimer; interval: 0; onTriggered: root.updateSource() }
    function cardAt(blockKey, slot) {
        const index = poolIndexByPosition.get(blockKey)
        return index === undefined ? null : blockRepeater.itemAt(index)?.members[slot]
    }
    function registerCard(card) {
        cardRegistry.push(card)
        const block = card.blockHost
        block.members[card.slotIndex] = card
        if (card.z > block.cardPriority) block.cardPriority = card.z
        updateCardVisibility(card)
    }
    function unregisterCard(card) {
        if (destroying) return
        pendingArtwork.delete(card)
        decodedArtwork.delete(card)
        leavingArtwork.delete(card)
        viewportCards.delete(card)
        forgetCoverOwner(card)
        const index = cardRegistry.indexOf(card)
        if (index >= 0) cardRegistry.splice(index, 1)
        const block = card.blockHost
        if (block.members[card.slotIndex] === card) block.members[card.slotIndex] = null
        if (block.cardPriority > 0 && card.z >= block.cardPriority) refreshBlockStacking(block)
        queueVisibilityUpdate()
    }
    function forgetCoverOwner(card) {
        refillCards.delete(card)
        const key = card.coverIdentity
        if (visibleCoverOwners.get(key) === card) visibleCoverOwners.delete(key)
    }
    function updateCardVisibility(card) {
        if (card.inViewport) {
            if (viewportCards.has(card)) return
            viewportCards.add(card)
            refillCards.add(card)
            leavingArtwork.delete(card)
            if (card.artworkVisible) queueArtworkPresentation(card)
        } else {
            if (!viewportCards.delete(card)) return
            forgetCoverOwner(card)
            if (card.artworkLoading) leavingArtwork.add(card)
            pendingArtwork.delete(card)
            decodedArtwork.delete(card)
        }
        queueVisibilityUpdate()
    }
    function queueArtwork(card) {
        if (destroying) return
        const path = card.queuedArtworkPath
        if (!path || card.requestedArtworkPath === path) {
            pendingArtwork.delete(card)
            return
        }
        pendingArtwork.add(card)
        wakeArtworkRequests()
    }
    function hasArtworkCoverage(card) {
        const rect = card.localRect
        const x = card.blockHost.worldX + rect.x - visibilityCamera.x
        const y = card.blockHost.worldY + rect.y - visibilityCamera.y
        const visibleWidth = Math.max(0, Math.min(width, x + rect.width) - Math.max(0, x))
        const visibleHeight = Math.max(0, Math.min(height, y + rect.height) - Math.max(0, y))
        return visibleWidth * visibleHeight >= Math.min(width, rect.width) * Math.min(height, rect.height) * 0.2
    }
    function wakeArtworkRequests() {
        if (artworkPending || !pendingArtwork.size) return
        artworkPending = true
    }
    // 只剩贴边候选时等相机移动或停稳。另开一帧也达不到可见面积阈值。
    function startArtworkRequests() {
        if (!active || destroying) return
        const started = layoutTrace?.now()
        const moving = navigating
        const budget = moving ? 3 : 6
        let remaining = budget
        for (const card of pendingArtwork) {
            const path = card.desiredArtworkPath
            if (!card.inViewport || !card.artworkVisible || !path) {
                pendingArtwork.delete(card)
                continue
            }
            if (moving && !card.selected && !card.currentCover && !hasArtworkCoverage(card)) continue
            pendingArtwork.delete(card)
            card.requestedArtworkPath = path
            if (--remaining === 0) break
        }
        artworkPending = pendingArtwork.size > 0 && (!moving || remaining < budget)
        layoutTrace?.record("artwork_requests", started)
    }
    FrameAnimation {
        running: root.active && root.visible && root.artworkPending
        onTriggered: root.startArtworkRequests()
    }
    function requestWallFrame() {
        if (active && visible && (artworkPresentationPending || cameraPublicationPending || dragPan?.cameraPending))
            artworkWindow?.update()
    }
    function queueArtworkPresentation(card) {
        if (destroying) return
        if (!card.inViewport || !card.artworkDecoded || card.artworkPresentationAllowed) {
            decodedArtwork.delete(card)
            return
        }
        decodedArtwork.add(card)
        if (!artworkPresentationPending) {
            artworkPresentationPending = true
            requestWallFrame()
        }
    }
    // 同一场景图帧只提交最后一个鼠标坐标，再为这个视口接纳封面。
    Connections {
        target: root.artworkWindow
        enabled: root.active && root.visible
            && (dragPan.cameraPending || root.cameraPublicationPending
                || root.visibilityUpdatePending || root.artworkPresentationPending)
        function onAfterAnimating() {
            root.layoutTrace?.animationBoundary()
            const frameWorkStarted = root.layoutTrace?.now()
            const cameraChanged = dragPan.cameraPending || root.cameraPublicationPending
            if (dragPan.cameraPending) dragPan.commitCamera()
            else if (root.cameraPublicationPending) root.publishCamera()
            if (cameraChanged || root.visibilityUpdatePending) root.commitViewportLayout()
            if (!root.artworkPresentationPending) {
                root.layoutTrace?.record("wall_frame_work", frameWorkStarted)
                return
            }
            const started = root.layoutTrace?.now()
            let remaining = root.navigating ? 3 : 4
            for (const card of root.decodedArtwork) {
                root.decodedArtwork.delete(card)
                if (!card.inViewport || !card.artworkDecoded || card.artworkPresentationAllowed) continue
                card.presentedArtworkPath = card.desiredArtworkPath
                if (--remaining === 0) break
            }
            root.artworkPresentationPending = root.decodedArtwork.size > 0
            root.layoutTrace?.record("artwork_admit", started)
            root.requestWallFrame()
            root.layoutTrace?.record("wall_frame_work", frameWorkStarted)
        }
    }
    function refreshBlockStacking(block) {
        if (destroying || !block) return
        // 拼块是独立的层级范围，播放中的聚焦卡也需要抬高所属拼块。
        let priority = 0
        for (const card of block.members)
            if (card) priority = Math.max(priority, card.z)
        block.cardPriority = priority
    }
    function queueVisibilityUpdate() {
        if (!active || destroying || visibilityUpdatePending) return
        visibilityUpdatePending = true
        // 合并同一轮几何通知，在下一轮事件中补位，避免等到下一次动画计时器。
        Qt.callLater(root.updateVisibleCovers)
    }
    function activateCard(card) {
        const model = renderModel
        const index = card.sourceIndex
        if (!active || !card.artworkVisible || index < 0 || !model) return
        if (card.selected && card.currentCover) {
            togglePlaybackRequested()
            return
        }
        const alreadyPlaying = playbackPlaying && card.currentCover
        followPlayingSelection = true
        autoSelectPending = false
        selectedTile = card.tileKey
        // 当前曲目已经在播放时，只恢复它的焦点，避免队列入口切成暂停。
        if (!alreadyPlaying) trackActivated(model, index)
    }
    function intersectsCamera(rect, camera) {
        return rect.x < camera.x + width && rect.x + rect.width > camera.x
            && rect.y < camera.y + height && rect.y + rect.height > camera.y
    }
    function preparePlaybackArrival(before, after) {
        if (!active || !navigating || !playbackPlaying || !followPlayingSelection) return
        const dx = after.x - before.x, dy = after.y - before.y
        if ((!dx && !dy) || !hasVisibleArea) return
        // 一旦在移动中，就只从预排的拼块接回播放焦点。
        autoSelectPending = false
        if (!playbackCoverEntry || (runningLayoutRequest && runningLayoutRequest === layoutRequestId) || pendingLayoutRequest) return
        const jumped = Math.abs(dx) >= width || Math.abs(dy) >= height
        const previous = playbackArrival
        if (previous && (intersectsCamera(previous.bounds, after) || (!jumped && intersectsCamera(previous.bounds, before)))) return

        const horizontal = Math.abs(dx) >= Math.abs(dy)
        const primaryDelta = horizontal ? dx : dy, crossDelta = horizontal ? dy : dx
        const direction = Math.sign(primaryDelta)
        const edge = (horizontal ? after.x : after.y) + (direction > 0 ? (horizontal ? width : height) : 0)
        const extent = horizontal ? width : height
        const stride = horizontal ? blockWidth : blockHeight, crossStride = horizontal ? blockHeight : blockWidth
        const crossCenter = horizontal ? after.y + height / 2 : after.x + width / 2
        let entryEdge = edge
        const focus = selectedSlot ? displayedRect(selectedTile, selectedSlot) : null
        if (focus && intersectsCamera(focus, after)) {
            const start = horizontal ? focus.x : focus.y, size = horizontal ? focus.width : focus.height
            entryEdge = direction > 0 ? Math.max(edge, start + size + extent) : Math.min(edge, start - extent)
        }
        let leading = direction > 0 ? Math.ceil(entryEdge / stride) : Math.floor(entryEdge / stride) - 1
        if (jumped && entryEdge === edge) leading = Math.floor((edge - direction * extent / 2) / stride)
        for (let ahead = 0; ahead < 4; ++ahead) {
            const main = leading + direction * ahead
            const shift = (main + (direction < 0 ? 1 : 0)) * stride - edge
            const projectedCross = crossCenter + direction * Math.max(0, direction * shift) * crossDelta / primaryDelta
            const cross = Math.floor(projectedCross / crossStride)
            const column = horizontal ? main : cross, row = horizontal ? cross : main
            const key = column + "," + row
            const bounds = Qt.rect(column * blockWidth, row * blockHeight, blockWidth, blockHeight)
            // 原有跨块排版的范围也排除，避免两套几何在拼块接缝叠在一起。
            if (layoutBlockBounds[key] || intersectsCamera(bounds, before)) continue
            const flipCross = projectedCross - cross * crossStride > crossStride / 2
            const flipMain = jumped && intersectsCamera(bounds, after)
                ? edge - direction * extent / 2 - main * stride > stride / 2 : direction < 0
            if (previous?.key !== key) {
                const started = layoutTrace?.now()
                const layout = WallLayout.playbackBlockRects(column, row, horizontal ? flipMain : flipCross,
                    horizontal ? flipCross : flipMain, pitch, gap)
                layoutTrace?.record("playback_block", started)
                playbackArrival = {key: key, bounds: bounds, tileKey: layout.tileKey, slot: layout.slot,
                    rects: layout.rects, splitSlots: layout.splitSlots}
            }
            return
        }
    }
    function publishCamera() {
        cameraPublicationPending = false
        const next = cameraPosition
        const previous = visibilityCamera
        if (next.x === previous.x && next.y === previous.y) return
        const started = layoutTrace?.now()
        preparePlaybackArrival(previous, next)
        layoutTrace?.record("arrival_plan", started)
        const clipping = layoutTrace?.now()
        visibilityCamera = next
        layoutTrace?.record("clip_publish", clipping)
        wakeArtworkRequests()
    }
    function commitViewportLayout() {
        // 跨块时裁剪、拼块回收及首次补位都在本帧同步场景图前落位。
        if (poolUpdateTimer.running) {
            poolUpdateTimer.stop()
            reconcilePool()
        }
        updateVisibleCovers()
    }
    function updateVisibleCovers() {
        if (!active || destroying || !visibilityUpdatePending) return
        if (poolUpdateTimer.running) { poolUpdateTimer.stop(); reconcilePool() }
        const started = layoutTrace?.now()
        visibilityUpdatePending = false
        // 等横纵坐标都提交后再取消，只释放真正离开视口的在途图片。
        for (const card of leavingArtwork)
            if (!card.inViewport && card.artworkLoading) card.requestedArtworkPath = ""
        leavingArtwork.clear()
        const playbackEntry = followPlayingSelection && (playbackPlaying || playbackArrival) ? playbackCoverEntry : null
        const reservePlayback = playbackEntry && (playbackArrival || !autoSelectPending)
        const arrival = playbackArrival
        if (reservePlayback && arrival) {
            const incoming = cardAt(arrival.key, arrival.slot)
            if (incoming?.inViewport && hasFocusSize(incoming.localRect)
                    && (!incoming.selected || !incoming.artworkVisible || !incoming.currentCover)) {
                const focus = selectedSlot
                const focused = focus && cardAt(focus.column + "," + focus.row, focus.slot)
                if (!focused?.inViewport || !focused.artworkVisible || !focused.currentCover) {
                    assignTrack(incoming, playbackEntry.index, playbackEntry.track, true, playbackEntry.assignment)
                    autoSelectPending = false
                    selectedTile = incoming.tileKey
                }
            }
        }
        layoutTrace?.record("cover_prepare", started)
        const scanned = layoutTrace?.now()
        const reserveKey = reservePlayback ? playbackEntry.key : ""
        // 稳定槽位保留其唯一归属。曲库、焦点或播放预留变化时重新核对整个视口。
        const rebuild = coverOwnersDirty || reserveKey !== reservedCoverKey
        if (rebuild) visibleCoverOwners.clear()
        coverOwnersDirty = false
        reservedCoverKey = reserveKey
        const changedCards = rebuild ? viewportCards : refillCards
        const used = visibleCoverOwners
        const selection = selectedTile
        const centerX = cameraPosition.x + width / 2, centerY = cameraPosition.y + height / 2
        function distance(card) {
            const rect = card.localRect
            const block = card.blockHost
            const dx = block.worldX + rect.x + rect.width / 2 - centerX
            const dy = block.worldY + rect.y + rect.height / 2 - centerY
            return dx * dx + dy * dy
        }
        function tier(card) {
            return card.selected ? 4 : card.coverAssignedInView ? (card.currentCover ? 3 : 2)
                : card.artworkVisible ? 1 : 0
        }
        // 先保留各封面优先级最高的位置，只有撞封面或补空位时才计算优先级。
        for (const card of changedCards) {
            if (!card.inViewport || card.sourceIndex < 0) continue
            const key = card.coverIdentity
            if (!key) continue
            if (reservePlayback && key === playbackEntry.key && card.tileKey !== selection) continue
            const previous = used.get(key)
            const priority = previous ? tier(card) - tier(previous) : 0
            if (!previous || priority > 0 || (priority === 0 && distance(card) < distance(previous)))
                used.set(key, card)
        }
        if (reserveKey && !used.has(reserveKey)) used.set(reserveKey, null)
        const candidates = []
        const retainedCards = []
        for (const card of changedCards) {
            if (!card.inViewport) continue
            if (used.get(card.coverIdentity) === card) {
                if (!card.artworkVisible || !card.coverAssignedInView) retainedCards.push(card)
            } else {
                candidates.push({card: card, distance: distance(card), tier: tier(card), entry: null})
            }
        }
        refillCards.clear()
        layoutTrace?.record("cover_scan", scanned)
        const sorted = layoutTrace?.now()
        candidates.sort((a, b) => b.tier - a.tier || a.distance - b.distance)
        layoutTrace?.record("cover_sort", sorted)
        const lookedUp = layoutTrace?.now()
        for (const candidate of candidates) {
            const card = candidate.card
            const key = card.coverIdentity
            const retained = key && !used.has(key) ? coversByKey.get(key) : null
            const entry = retained || WallLayout.nextCover(coverCatalog, used,
                WallLayout.modulo(card.suggestedSourceIndex - anchorIndex, Math.max(1, sourceCount)))
            candidate.entry = entry
            if (entry) used.set(entry.key, card)
        }
        layoutTrace?.record("cover_lookup", lookedUp)
        const applied = layoutTrace?.now()
        for (const card of retainedCards) {
            if (!card.artworkVisible) assignTrack(card, card.sourceIndex, card.track, true)
            if (!card.coverAssignedInView) card.coverAssignedInView = true
        }
        for (const {card, entry} of candidates) {
            if (entry) assignTrack(card, entry.index, entry.track, true, entry.assignment)
            else clearTrackRow(card, true)
            card.coverAssignedInView = !!entry
        }
        layoutTrace?.record("cover_bind", applied)
        const assignedCount = used.size - (reserveKey && used.get(reserveKey) === null ? 1 : 0)
        // 封面不足时，下一次变化也允许旧空位领取刚释放的封面。
        if (assignedCount !== viewportCards.size) coverOwnersDirty = true
        if (layoutTrace) layoutTrace.coverCounts(viewportCards.size, assignedCount, candidates.length)
        layoutTrace?.record("visible_covers", started)
        // 快滑时只补位和解码，停稳后才确认播放封面落在哪个槽位。
        const followPlayback = playbackPlaying && followPlayingSelection
        if (navigating || (!autoSelectPending && !deferredPlaybackLayout)) return
        let playingCard = null
        let playingDistance = Infinity
        for (const card of viewportCards) {
            if (!card.inViewport || !card.artworkVisible || !card.currentCover) continue
            const distanceToCenter = distance(card)
            if (card.tileKey === selectedTile || distanceToCenter < playingDistance) {
                playingCard = card
                playingDistance = distanceToCenter
                if (card.tileKey === selectedTile) break
            }
        }
        if (playingCard) {
            autoSelectPending = false
            if (selectedTile !== playingCard.tileKey) {
                if (followPlayback) playbackRelocationTile = playingCard.tileKey
                selectedTile = playingCard.tileKey
                if (entranceCenterPending) entranceCenterPending = !centerOnSelectedTile()
            } else if (deferredPlaybackLayout) {
                const next = deferredPlaybackLayout
                deferredPlaybackLayout = null
                applyLayout(next)
                queueVisibilityUpdate()
            } else if (followPlayback && !hasFocusSize(playingCard.localRect) && !layoutTransitioning
                    && !pendingLayoutRequest && (!runningLayoutRequest || runningLayoutRequest !== layoutRequestId)) {
                reflowLayout()
            }
        }
    }
    function updatePool() {
        if (!active || width <= 0 || height <= 0) return
        poolColumns = Math.ceil(width / blockWidth) + 2
        poolRows = Math.ceil(height / blockHeight) + 2
        if (!initialized) {
            initialized = true
            resetView()
        }
        reconcilePool()
    }
    function resetView() {
        viewport.cancelFlick()
        const x = viewport.contentWidth / 2, y = viewport.contentHeight / 2
        setViewportOffset(x, y, -x + pitch * 1.5 - width / 2, -y + pitch * 2 - height / 2)
    }
    function recenterCoordinates() {
        const homeX = viewport.contentWidth / 2
        const homeY = viewport.contentHeight / 2
        const dx = viewport.contentX - homeX, dy = viewport.contentY - homeY
        const shiftX = Math.abs(dx) > homeX / 2 ? Math.floor(dx / blockWidth) * blockWidth : 0
        const shiftY = Math.abs(dy) > homeY / 2 ? Math.floor(dy / blockHeight) * blockHeight : 0
        if (!shiftX && !shiftY) return
        setViewportOffset(viewport.contentX - shiftX, viewport.contentY - shiftY, worldOriginX + shiftX, worldOriginY + shiftY)
        flushCameraUpdates()
    }
    function panBy(dx, dy) {
        if (!active) return
        // 重启停稳计时器时维持同一次导航，避免每个输入都切换悬停和拼块池范围。
        precisionPanActive = true
        precisionPanIdle.restart()
        viewport.cancelFlick()
        setViewportOffset(viewport.contentX + dx, viewport.contentY + dy)
        recenterCoordinates()
    }
    function setViewportOffset(x, y, originX, originY) {
        // 一次斜向输入只发布一次裁剪坐标，避免用横向新值和纵向旧值补位。
        updatingViewportOffset = true
        if (originX !== undefined) {
            worldOriginX = originX
            worldOriginY = originY
        }
        viewport.contentX = x
        viewport.contentY = y
        updatingViewportOffset = false
        publishCamera()
    }
    function wheelPanBy(dx, dy) {
        if (!active) return
        function nextVelocity(current, distance) {
            if (!distance) return current
            const carry = current * distance > 0 ? current * current : 0
            return Math.sign(distance) * Math.min(viewport.maximumFlickVelocity,
                Math.sqrt(carry + 2 * viewport.flickDeceleration * Math.abs(distance)))
        }
        const vx = nextVelocity(viewport.horizontalVelocity, dx)
        const vy = nextVelocity(viewport.verticalVelocity, dy)
        viewport.cancelFlick()
        viewport.flick(-vx, -vy)
    }
    function isCurrent(track) {
        if (!track || !currentTrack) return false
        if (track.provider && currentTrack.provider && track.provider !== currentTrack.provider) return false
        if (track.songId > 0 && currentTrack.songId > 0) return String(track.songId) === String(currentTrack.songId)
        const path = String(track.path || track.filepath || track.url || "")
        return path.length > 0 && path === String(currentTrack.path || "")
    }
    onSourceModelChanged: invalidateSource()
    onCardCapacityChanged: { catalogDirty = true; invalidateSource(false) }
    onCurrentTrackIdentityChanged: {
        if (followPlayingSelection) autoSelectPending = true
        catalogDirty = true
        invalidateSource(false)
        queueVisibilityUpdate()
    }
    onSelectedTileChanged: {
        coverOwnersDirty = true
        if (playbackRelocationTile !== selectedTile) playbackRelocationTile = ""
        if (playbackArrival?.tileKey !== selectedTile) reflowLayout()
        wakeArtworkRequests()
        queueVisibilityUpdate()
    }
    onActiveChanged: {
        if (active) {
            updatePool()
            updateSource()
            if (layoutResizePending) reflowLayout()
            forceActiveFocus()
            queueVisibilityUpdate()
            wakeArtworkRequests()
            requestWallFrame()
        } else {
            stopEntranceWave()
            layoutTrace?.end()
            if ((runningLayoutRequest && runningLayoutRequest === layoutRequestId) || pendingLayoutRequest) {
                invalidateLayoutRequest()
                layoutResizePending = true
            }
            poolUpdateTimer.stop()
            sourceRefreshTimer.stop()
            precisionPanIdle.stop()
            precisionPanActive = false
            viewport.cancelFlick()
            visibilityUpdatePending = false
        }
    }
    onWidthChanged: scheduleLayoutResize()
    onHeightChanged: scheduleLayoutResize()
    Timer {
        id: resizeLayoutTimer
        interval: 100
        onTriggered: if (root.active && root.layoutResizePending) root.reflowLayout()
    }
    Component.onCompleted: { updatePool(); updateSource(); if (active) forceActiveFocus() }
    Component.onDestruction: destroying = true
    Connections {
        target: root.sourceModel
        function onCountChanged() { if (root.sourceModel.count !== root.sourceCount) root.invalidateSource() }
        function onModelReset() { root.invalidateSource() }
        function onRowsMoved() { root.invalidateSource() }
        function onDataChanged(first, last) { root.updateRows(first, last) }
    }
    Keys.onLeftPressed: event => { panBy(-80, 0); event.accepted = true }
    Keys.onRightPressed: event => { panBy(80, 0); event.accepted = true }
    Keys.onUpPressed: event => { panBy(0, -80); event.accepted = true }
    Keys.onDownPressed: event => { panBy(0, 80); event.accepted = true }
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home) { resetView(); event.accepted = true }
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#171b26" }
            GradientStop { position: 1; color: "#10141d" }
        }
    }
    Flickable {
        id: viewport
        objectName: "coverWallViewport"
        anchors.fill: parent
        clip: true
        // 拖动由 DragHandler 缩放位移；松手后仍交给同一个 Flickable 计算惯性。
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalAndVerticalFlick
        pixelAligned: false
        synchronousDrag: true
        maximumFlickVelocity: 2560
        flickDeceleration: 1800
        // 小范围本地坐标保证 GPU 浮点精度；接近边界时平移原点，逻辑地图连续延伸。
        contentWidth: root.blockWidth * 64
        contentHeight: root.blockHeight * 64
        onMovementEnded: {
            if (root.cameraPublicationPending) root.publishCamera()
            root.recenterCoordinates()
            root.flushCameraUpdates()
        }
        onMovementStarted: root.forceActiveFocus()
        readonly property int firstColumn: Math.floor(root.visibilityCamera.x / root.blockWidth) - 1
        readonly property int firstRow: Math.floor(root.visibilityCamera.y / root.blockHeight) - 1
        TapHandler {
            parent: viewport
            enabled: root.active
            gesturePolicy: TapHandler.DragThreshold
            onPressedChanged: if (pressed) viewport.cancelFlick()
        }
        DragHandler {
            id: dragPan
            parent: viewport
            target: null
            enabled: root.active
            property point startCamera: Qt.point(0, 0)
            property double lastMoveAt: 0
            property bool gestureInProgress: false
            property bool cameraPending: false
            property real pendingWorldX: 0
            property real pendingWorldY: 0
            function commitCamera() {
                if (!cameraPending) return
                cameraPending = false
                if (!root.active || !root.visible) return
                root.setViewportOffset(pendingWorldX - root.worldOriginX, pendingWorldY - root.worldOriginY)
            }
            onActiveChanged: {
                if (active) {
                    gestureInProgress = true
                    viewport.cancelFlick()
                    startCamera = root.cameraPosition
                    lastMoveAt = 0
                    root.forceActiveFocus()
                } else {
                    commitCamera()
                    root.recenterCoordinates()
                    if (root.active && root.visible && lastMoveAt && Date.now() - lastMoveAt <= 100) {
                        const limit = viewport.maximumFlickVelocity
                        const vx = Math.max(-limit, Math.min(limit, centroid.velocity.x * root.dragSensitivity))
                        const vy = Math.max(-limit, Math.min(limit, centroid.velocity.y * root.dragSensitivity))
                        viewport.flick(vx, vy)
                    }
                    gestureInProgress = false
                    root.flushCameraUpdates()
                }
            }
            onTranslationChanged: {
                if (!active) return
                root.layoutTrace?.pointerMove()
                pendingWorldX = startCamera.x - activeTranslation.x * root.dragSensitivity
                pendingWorldY = startCamera.y - activeTranslation.y * root.dragSensitivity
                lastMoveAt = Date.now()
                if (!cameraPending) {
                    cameraPending = true
                    root.requestWallFrame()
                }
            }
            onCanceled: {
                cameraPending = false
                viewport.cancelFlick()
            }
        }
        Repeater {
            id: blockRepeater
            model: blockPool
            delegate: Item {
                id: block
                required property string positionKey
                readonly property var coordinates: positionKey.split(",").map(Number)
                readonly property int column: coordinates[0]
                readonly property int row: coordinates[1]
                readonly property int cellColumn: column * WallLayout.blockColumns
                readonly property int cellRow: row * WallLayout.blockRows
                readonly property int variant: WallLayout.blockVariant(coordinates[0], coordinates[1])
                readonly property real worldX: column * root.blockWidth
                readonly property real worldY: row * root.blockHeight
                // 先裁剪拼块，屏外卡片无需订阅相机。重排时包围框包含起止两套布局。
                readonly property var layoutBounds: root.layoutBlockBounds[positionKey]
                readonly property var preparedPlayback: root.playbackArrival?.key === positionKey ? root.playbackArrival : null
                readonly property bool animatingLayout: !!layoutBounds?.interpolates && root.layoutInterpolating
                readonly property rect blockCells: {
                    const bounds = layoutBounds
                    if (!bounds) return Qt.rect(cellColumn, cellRow,
                        WallLayout.blockColumns, WallLayout.blockRows)
                    // 重排包围框含起止布局，向外取整只用于粗筛。
                    const pitch = root.pitch
                    const left = Math.floor(bounds.left / pitch), top = Math.floor(bounds.top / pitch)
                    return Qt.rect(left, top, Math.ceil((bounds.right + root.gap) / pitch) - left,
                        Math.ceil((bounds.bottom + root.gap) / pitch) - top)
                }
                // 每块只算一次局部可见格。格线在块外移动时，块内卡片不用重新判定。
                readonly property rect visibleLocalCells: {
                    const view = root.visibleCells, cells = blockCells
                    const left = Math.max(view.x, cells.x), top = Math.max(view.y, cells.y)
                    const right = Math.min(view.x + view.width, cells.x + cells.width)
                    const bottom = Math.min(view.y + view.height, cells.y + cells.height)
                    return right > left && bottom > top
                        ? Qt.rect(left - cellColumn, top - cellRow, right - left, bottom - top) : root.emptyCells
                }
                readonly property bool inViewport: visibleLocalCells.width > 0
                function intersectsLocalCells(cells) {
                    if (cells.width <= 0 || cells.height <= 0) return false
                    const view = visibleLocalCells
                    return cells.x < view.x + view.width && cells.x + cells.width > view.x
                        && cells.y < view.y + view.height && cells.y + cells.height > view.y
                }
                function localCellsForRect(rect) {
                    if (rect.width <= 0 || rect.height <= 0) return root.emptyCells
                    const pitch = root.pitch
                    return Qt.rect(Math.round(rect.x / pitch), Math.round(rect.y / pitch),
                        Math.round((rect.width + root.gap) / pitch), Math.round((rect.height + root.gap) / pitch))
                }
                function intersectsViewport(rect) {
                    if (rect.width <= 0 || rect.height <= 0) return false
                    const x = worldX + rect.x, y = worldY + rect.y
                    const camera = root.visibilityCamera
                    return x < camera.x + root.width && x + rect.width > camera.x
                        && y < camera.y + root.height && y + rect.height > camera.y
                }
                function reflowedLocalRect(key, base) {
                    const from = root.layoutFromRects[key]
                    const to = preparedPlayback?.rects[key] || root.layoutOverrides[key]
                    if (!to && (!from || !inViewport)) return base
                    // 屏外只保留目标矩形；进入视口时直接按当前进度取该帧的位置。
                    let rect = to
                    if (from && inViewport) {
                        const target = to || Qt.rect(worldX + base.x, worldY + base.y, base.width, base.height)
                        rect = WallLayout.interpolateRect(from, target, root.layoutProgress)
                    }
                    return Qt.rect(rect.x - worldX, rect.y - worldY, rect.width, rect.height)
                }
                property var members: []
                property int cardPriority: 0
                readonly property int focusedSlot: root.selectedSlot && root.selectedSlot.column === column
                    && root.selectedSlot.row === row ? root.selectedSlot.slot : -1
                z: Math.max(cardPriority, focusedSlot >= 0 ? 1 : 0)
                x: worldX - root.worldOriginX
                y: worldY - root.worldOriginY
                width: root.blockWidth
                height: root.blockHeight
                component Oran7CoverWallTile: Oran7CoverWallCard {
                    id: card
                    required property int slotIndex
                    required property Item blockHost
                    readonly property int column: blockHost.column
                    readonly property int row: blockHost.row
                    readonly property rect baseRect: WallLayout.localSlotRect(blockHost.variant, slotIndex, root.pitch, root.gap)
                    property rect localRect: blockHost.layoutBounds || blockHost.preparedPlayback ? blockHost.reflowedLocalRect(tileKey, baseRect) : baseRect
                    readonly property rect tileCells: !blockHost.layoutBounds && !blockHost.preparedPlayback ? WallLayout.localSlotCells(blockHost.variant, slotIndex)
                        : blockHost.animatingLayout ? root.emptyCells : blockHost.localCellsForRect(localRect)
                    property var coverAssignment: null
                    track: coverAssignment?.track ?? root.emptyTrack
                    readonly property int sourceIndex: coverAssignment?.index ?? -1
                    readonly property string coverIdentity: coverAssignment?.index >= 0 ? coverAssignment.track.coverKey : ""
                    readonly property bool artworkVisible: coverAssignment?.visible ?? false
                    property bool coverAssignedInView: false
                    property string requestedArtworkPath: ""
                    readonly property string queuedArtworkPath: inViewport && coverAssignment?.visible
                        ? coverAssignment.track.cover : ""
                    artworkPath: requestedArtworkPath
                    property string presentedArtworkPath: ""
                    artworkPresentationAllowed: presentedArtworkPath === desiredArtworkPath
                    playbackLayoutReady: selected && root.hasFocusSize(localRect)
                    onArtworkDecodedChanged: root.queueArtworkPresentation(card)
                    onQueuedArtworkPathChanged: root.queueArtwork(card)
                    // 非整数的重排中间帧使用真实矩形，常态仅监听格线。
                    readonly property bool inViewport: blockHost.inViewport && (blockHost.animatingLayout
                        ? blockHost.intersectsViewport(localRect)
                        : blockHost.intersectsLocalCells(tileCells))
                    visible: inViewport
                    emptySlot: !artworkVisible
                    onInViewportChanged: {
                        if (!inViewport) {
                            coverAssignedInView = false
                            if (card.entranceReveal !== 1.0 && !root.entranceActive) card.entranceReveal = 1.0
                        } else if (root.entranceActive) {
                            card.entranceReveal = card.selected ? 1.0 : 0.0
                        }
                        root.updateCardVisibility(card)
                    }
                    onZChanged: root.refreshBlockStacking(blockHost)
                    onTileKeyChanged: {
                        // 回收时使旧行号失效，等新位置补位时再提交整份曲目快照。
                        root.forgetCoverOwner(card)
                        root.clearTrackRow(card, true)
                        coverAssignedInView = false
                        if (artworkLoading) requestedArtworkPath = ""
                        if (inViewport) {
                            root.refillCards.add(card)
                            root.queueVisibilityUpdate()
                        }
                    }
                    Component.onCompleted: root.registerCard(card)
                    Component.onDestruction: root.unregisterCard(card)
                    readonly property int suggestedSourceIndex: WallLayout.sourceIndex(column, row, slotIndex, root.sourceCount, root.anchorIndex)
                    x: localRect.x; y: localRect.y
                    width: Math.max(0, localRect.width); height: Math.max(0, localRect.height)
                    hoverPadding: root.gap
                    tileKey: blockHost.positionKey + "," + slotIndex
                    artworkSize: Math.max(WallLayout.slots[slotIndex % WallLayout.slots.length][2],
                                          WallLayout.slots[slotIndex % WallLayout.slots.length][3]) * root.pitch + root.gap
                    titlePixelSize: 17
                    playingAccentColor: root.playingAccentColor
                    maskColor: root.maskColor
                    maskOpacity: root.maskOpacity
                    moving: root.navigating || root.layoutTransitioning
                    readonly property bool currentCover: coverAssignment?.index >= 0 && root.isCurrent(coverAssignment.track)
                    playbackOpening: root.playbackOpening && currentCover
                    // 6×6 门槛只控制播放外观；原图在进出聚焦时连续绘制。
                    playing: root.playbackPlaying && currentCover && playbackLayoutReady
                    selected: blockHost.focusedSlot === slotIndex
                    onPlayRequested: root.activateCard(card)
                }
                Repeater {
                    model: WallLayout.slots.length
                    delegate: Oran7CoverWallTile {
                        required property int index
                        slotIndex: index
                        blockHost: block
                    }
                }
                Component {
                    id: splitLoader
                    Loader {
                        id: loader
                        required property Item slotHost
                        property bool retained: false
                        active: retained || slotHost.needsCard
                        asynchronous: true
                        onLoaded: retained = true
                        sourceComponent: Oran7CoverWallTile {
                            slotIndex: loader.slotHost.slotIndex
                            blockHost: block
                            localRect: loader.slotHost.localRect
                        }
                        Rectangle {
                            objectName: "coverWallPendingTile"
                            visible: !root.entranceActive && loader.slotHost.needsCard && loader.status !== Loader.Ready
                            x: loader.slotHost.localRect.x; y: loader.slotHost.localRect.y
                            width: Math.max(0, loader.slotHost.localRect.width)
                            height: Math.max(0, loader.slotHost.localRect.height)
                            color: "#282b3b"
                            border.width: 1
                            border.color: "#443e4658"
                        }
                    }
                }
                readonly property var splitSlots: preparedPlayback?.splitSlots ?? layoutBounds?.splitSlots ?? WallLayout.baseSplitSlots[variant]
                property var splitHosts: []
                function prepareSplitSlots() {
                    if (!inViewport || !splitSlotHost) return
                    // 只给当前布局中有面积的分割槽位创建宿主，布局重排后继续复用。
                    for (const slot of splitSlots) {
                        if (!splitHosts[slot]) splitHosts[slot] = splitSlotHost.createObject(block, {slotIndex: slot})
                    }
                }
                onSplitSlotsChanged: prepareSplitSlots()
                onInViewportChanged: prepareSplitSlots()
                Component.onCompleted: prepareSplitSlots()
                Component {
                    id: splitSlotHost
                    Item {
                        id: extra
                        required property int slotIndex
                        readonly property string tileKey: block.positionKey + "," + slotIndex
                        readonly property rect baseRect: WallLayout.localSlotRect(block.variant, slotIndex, root.pitch, root.gap)
                        readonly property rect localRect: block.layoutBounds || block.preparedPlayback ? block.reflowedLocalRect(tileKey, baseRect) : baseRect
                        readonly property rect tileCells: !block.layoutBounds && !block.preparedPlayback ? WallLayout.localSlotCells(block.variant, slotIndex)
                            : block.animatingLayout ? root.emptyCells : block.localCellsForRect(localRect)
                        readonly property bool needsCard: block.inViewport && (block.animatingLayout
                            ? block.intersectsViewport(localRect)
                            : block.intersectsLocalCells(tileCells))
                        property var tileLoader: null
                        z: tileLoader?.item?.z ?? (block.focusedSlot === slotIndex ? 1 : 0)
                        // 第一次真正出现在视口内才创建孵化器和占位，创建完成的卡片随拼块保留。
                        function prepareIfNeeded() {
                            if (needsCard && !tileLoader) tileLoader = splitLoader.createObject(extra, {slotHost: extra})
                        }
                        onNeedsCardChanged: prepareIfNeeded()
                        Component.onCompleted: prepareIfNeeded()
                    }
                }
            }
        }
    }
    Item {
        anchors.fill: parent
        z: 2
        // 只接管滚轮，不接管鼠标按下；防止 Flickable 默认滚轮处理覆盖自定义惯性。
        WheelHandler {
            objectName: "coverWallWheel"
            target: null
            enabled: root.active
            onWheel: event => {
                let dx = (event.pixelDelta.x || event.angleDelta.x / 120 * 72) * root.scrollSensitivity
                let dy = (event.pixelDelta.y || event.angleDelta.y / 120 * 72) * root.scrollSensitivity
                if (event.modifiers & Qt.ShiftModifier) {
                    const swap = dx; dx = dy; dy = swap
                }
                // 精确触控板沿用系统传入的动量事件；离散滚轮由 Flickable 连续减速。
                if (event.pixelDelta.x || event.pixelDelta.y) root.panBy(-dx, -dy)
                else root.wheelPanBy(-dx, -dy)
                event.accepted = true
            }
        }
    }
    HoverHandler { cursorShape: dragPan.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor }
    Rectangle {
        anchors.top: parent.top
        width: parent.width
        height: 168
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(root.maskColor.r, root.maskColor.g, root.maskColor.b, root.maskOpacity) }
            GradientStop { position: 0.42; color: Qt.rgba(root.maskColor.r, root.maskColor.g, root.maskColor.b, root.maskOpacity * 0.85) }
            GradientStop { position: 0.72; color: Qt.rgba(root.maskColor.r, root.maskColor.g, root.maskColor.b, root.maskOpacity * 0.44) }
            GradientStop { position: 1; color: Qt.rgba(root.maskColor.r, root.maskColor.g, root.maskColor.b, 0) }
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 62
        gradient: Gradient {
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 1; color: "#ba10141d" }
        }
    }
    Label {
        anchors.left: parent.left
        anchors.leftMargin: 24
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        text: qsTranslate("Oran7Ui", "拖动浏览 · 滚轮平移 · 单击封面聚焦并播放")
        color: "#aab0be"
        font.pixelSize: 12
    }
}
