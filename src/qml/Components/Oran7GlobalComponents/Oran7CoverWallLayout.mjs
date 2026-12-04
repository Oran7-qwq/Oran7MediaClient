// 所有静止布局均由整数格组成，格间距只在绘制时扣除。
var blockColumns = 10
var blockRows = 9
var focusSpan = 6
// 普通封面最长边为 5，长宽比不超过 2:1；6×6 仅留给选中封面。
var normalSizes = [
    [2, 2], [2, 3], [3, 2], [2, 4], [4, 2], [3, 3],
    [3, 4], [4, 3], [4, 4], [3, 5], [5, 3], [4, 5], [5, 4], [5, 5]
]
var normalSizeKeys = normalSizes.reduce(function(keys, size) {
    const widths = keys[size[0]] || (keys[size[0]] = [])
    widths[size[1]] = true
    return keys
}, [])
function isNormalSize(w, h) { return normalSizeKeys[w]?.[h] === true }
// 邻接分区可以有 6 格边，但会拆成两张独立封面，不作为一张普通封面绘制。
var packingSizes = normalSizes.concat([[6, 2], [6, 3], [6, 4], [6, 5], [2, 6], [3, 6], [4, 6], [5, 6]])
function isPackingSize(w, h) { return isNormalSize(w, h) || w === 6 && h >= 2 && h <= 5 || h === 6 && w >= 2 && w <= 5 }
// 每个普通叶子的可行边长集合相同，按方向和边长共享上下界。
var leafRanges = []
for (const [w, h] of packingSizes) {
    for (const [key, other] of [[w * 2, h], [h * 2 + 1, w]]) {
        const bounds = leafRanges[key]
        if (bounds) {
            bounds[0] = Math.min(bounds[0], other)
            bounds[1] = Math.max(bounds[1], other)
        } else leafRanges[key] = [other, other]
    }
}
var focusRange = [focusSpan, focusSpan]
var slots = [
    [0, 0, 3, 5], [3, 0, 4, 2], [7, 0, 3, 4], [3, 2, 4, 4],
    [7, 4, 3, 5], [0, 5, 3, 4], [3, 6, 4, 3]
]
var cardSlotCount = slots.length * 3

// 固定的三段切片：左上、右侧、左下。闲置段收至零，整个过程中仍共享分割线。
function cardParts(rect, focusedPart, preferSmallSquares) {
    const x = rect[0], y = rect[1], w = rect[2], h = rect[3]
    let cutX = focusedPart === 1 ? 0 : focusedPart >= 0 ? w : w === 6 ? 3 : w
    let cutY = focusedPart === 2 ? 0 : focusedPart >= 0 ? h : h === 6 ? 3 : h
    // 每个默认拼块保留一处小方块组合，重排后也优先延续，而非只把 2×2 列为候选。
    if (focusedPart < 0 && preferSmallSquares) {
        if (w >= 4 && isNormalSize(w - 2, h) && (h === 2 || isNormalSize(2, h - 2))) {
            cutX = 2; cutY = 2
        } else if (w === 2 && h >= 4 && isNormalSize(2, h - 2)) {
            cutX = 2; cutY = 2
        }
    }
    return [[x, y, cutX, cutY], [x + cutX, y, w - cutX, h], [x, y + cutY, cutX, h - cutY]]
}

function normalPreferenceCost(w, h, preferSmallSquares) {
    let cost = 0, smallSquares = 0
    for (const part of cardParts([0, 0, w, h], -1, preferSmallSquares)) {
        if (part[2] <= 0 || part[3] <= 0) continue
        if (part[2] === 2 && part[3] === 2) ++smallSquares
        else cost += 0.25
        const difference = Math.abs(part[2] - part[3])
        if (difference >= 2) cost += 0.9 * (difference - 1)
    }
    return cost + (preferSmallSquares && !smallSquares ? 0.6 : 0)
}

// 朝向和拆分只取决于拼块模板，回收拼块时只换世界坐标。
var baseParts = [0, 1, 2, 3].map(variant => slots.map((slot, index) =>
    cardParts(slotUnits(variant, 0, index), -1, index === 1).map(part =>
        [part[0] - variant * blockColumns, part[1], part[2], part[3]])))
var baseCells = baseParts.map(variant => variant.map(parts => parts.map(part => pixelRect(part, 1, 0))))
var baseSplitSlots = baseCells.map(variant => {
    const result = []
    for (let slot = slots.length; slot < cardSlotCount; ++slot) {
        const rect = variant[slot % slots.length][Math.floor(slot / slots.length)]
        if (rect.width > 0 && rect.height > 0) result.push(slot)
    }
    return result
})

var shapeCosts = [false, true].map(preferSmallSquares => {
    const costs = []
    for (const [w, h] of packingSizes) costs[w * 7 + h] = normalPreferenceCost(w, h, preferSmallSquares)
    return costs
})

function parseTileKey(key) {
    const values = key.split(",").map(Number)
    return values.length === 3 && values.every(Number.isInteger)
        ? {column: values[0], row: values[1], slot: values[2]} : null
}

function slotUnits(column, row, index) {
    const slot = slots[modulo(index, slots.length)]
    const variant = modulo(column + row * 3, 4)
    return [column * blockColumns + (variant & 1 ? blockColumns - slot[0] - slot[2] : slot[0]),
        row * blockRows + (variant & 2 ? blockRows - slot[1] - slot[3] : slot[1]), slot[2], slot[3]]
}

function pixelRect(rect, pitch, gap) {
    return Qt.rect(rect[0] * pitch, rect[1] * pitch, rect[2] * pitch - gap, rect[3] * pitch - gap)
}

// 复用切片树预排一个原尺寸拼块，保持拼块接缝和槽位顺序。单位格模板按角落缓存。
var playbackTemplates = new Map()
function playbackBlockRects(column, row, flipX, flipY, pitch, gap) {
    const variant = blockVariant(column, row)
    const right = flipX !== !!(variant & 1), bottom = flipY !== !!(variant & 2)
    const focus = right ? (bottom ? 4 : 2) : (bottom ? 5 : 0)
    const prefix = variant + ",0,", templateKey = prefix + focus
    let template = playbackTemplates.get(templateKey)
    if (!template) {
        template = packRegion(variant, 0, 1, 1, {column: variant, row: 0, slot: focus}, 1, 0, null)
        playbackTemplates.set(templateKey, template)
    }
    const blockPrefix = column + "," + row + ","
    const rects = Object.create(null)
    const splitSlots = []
    for (let slot = 0; slot < cardSlotCount; ++slot) {
        const rect = template[prefix + slot]
        if (slot >= slots.length && rect.width > 0 && rect.height > 0) splitSlots.push(slot)
        rects[blockPrefix + slot] = pixelRect([
            (column - variant) * blockColumns + rect.x, row * blockRows + rect.y,
            rect.width, rect.height], pitch, gap)
    }
    return {tileKey: blockPrefix + focus, slot: focus, rects: rects, splitSlots: splitSlots}
}

// 固定邻接顺序的切片树：只调整共享分割线，封面不会换位或跨越彼此。
// 动态规划按允许的整数格尺寸分割，整块铺满；普通封面至少 2×2，选中为 6×6。
function packRegion(firstColumn, firstRow, columns, rows, focus, pitch, gap, previous) {
    let focusedArea = 0
    const width = columns * blockColumns, height = rows * blockRows
    const originX = firstColumn * blockColumns, originY = firstRow * blockRows
    const focusSlot = focus.slot % slots.length
    function leaf(column, row, index) {
        const key = column + "," + row + "," + index
        const base = slotUnits(column, row, index)
        const inFocusBlock = column === focus.column && row === focus.row
        const focused = inFocusBlock && index === focusSlot
        if (focused) focusedArea = base[2] * base[3]
        let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity
        if (previous) for (let part = 0; part < 3; ++part) {
            const old = previous[column + "," + row + "," + (index + part * slots.length)]
            if (!old || old.width + gap <= 0 || old.height + gap <= 0) continue
            const x = old.x / pitch, y = old.y / pitch
            left = Math.min(left, x); top = Math.min(top, y)
            right = Math.max(right, x + (old.width + gap) / pitch)
            bottom = Math.max(bottom, y + (old.height + gap) / pitch)
        }
        const old = left === Infinity ? base : [left, top, right - left, bottom - top]
        return {key: key, base: base, focused: focused,
            column: column, row: row, slot: index, focusedPart: focused ? Math.floor(focus.slot / slots.length) : -1,
            preferSmallSquares: index === 1 || inFocusBlock && focusSlot === 1 && index === 3,
            minW: focused ? focusSpan : 2, minH: focused ? focusSpan : 2,
            maxW: focusSpan, maxH: focusSpan,
            minArea: focused ? focusSpan * focusSpan : 4, maxArea: focused ? focusSpan * focusSpan : 30,
            old: old,
            cacheStride: focused ? 1 : focusSpan - 1, cache: []}
    }
    function split(axis, a, b) {
        const x = Math.min(a.old[0], b.old[0]), y = Math.min(a.old[1], b.old[1])
        const old = [x, y, Math.max(a.old[0] + a.old[2], b.old[0] + b.old[2]) - x,
            Math.max(a.old[1] + a.old[3], b.old[1] + b.old[3]) - y]
        const dimension = axis === "x" ? 2 : 3
        const minH = axis === "y" ? a.minH + b.minH : Math.max(a.minH, b.minH)
        const maxH = axis === "y" ? a.maxH + b.maxH : Math.min(a.maxH, b.maxH)
        return {axis: axis, a: a, b: b, old: old,
            fraction: a.old[dimension] / (a.old[dimension] + b.old[dimension]),
            minW: axis === "x" ? a.minW + b.minW : Math.max(a.minW, b.minW),
            maxW: axis === "x" ? a.maxW + b.maxW : Math.min(a.maxW, b.maxW),
            minH: minH, maxH: maxH,
            minArea: a.minArea + b.minArea, maxArea: a.maxArea + b.maxArea,
            cacheStride: maxH - minH + 1, cache: [], ranges: []}
    }
    function combine(axis, nodes) {
        if (nodes.length === 1) return nodes[0]
        const middle = Math.floor(nodes.length / 2)
        return split(axis, combine(axis, nodes.slice(0, middle)), combine(axis, nodes.slice(middle)))
    }
    function block(column, row) {
        const leaves = slots.map((slot, index) => leaf(column, row, index))
        const variant = modulo(column + row * 3, 4)
        function cut(axis, a, b) {
            return variant & (axis === "x" ? 1 : 2) ? split(axis, b, a) : split(axis, a, b)
        }
        return cut("x", cut("y", leaves[0], leaves[5]),
            cut("x", cut("y", leaves[1], cut("y", leaves[3], leaves[6])), cut("y", leaves[2], leaves[4])))
    }
    const rowTrees = []
    for (let row = firstRow; row < firstRow + rows; ++row) {
        const blocks = []
        for (let column = firstColumn; column < firstColumn + columns; ++column) blocks.push(block(column, row))
        rowTrees.push(combine("x", blocks))
    }
    const tree = combine("y", rowTrees)
    if (!focusedArea) return ({})
    const share = (width * height - focusSpan * focusSpan) / (width * height - focusedArea)
    // 预先限定另一方向的可行范围，避免禁用细长形状后遍历大量无解分割。
    function range(node, axis, size) {
        const horizontal = axis === "x"
        const key = size * 2 + (horizontal ? 0 : 1)
        if (node.key) return node.focused ? size === focusSpan ? focusRange : null : leafRanges[key] || null
        if (node.ranges[key] !== undefined) return node.ranges[key]
        if (size < (horizontal ? node.minW : node.minH) || size > (horizontal ? node.maxW : node.maxH)) return null
        let result = null
        if (node.axis !== axis) {
            const a = range(node.a, axis, size), b = range(node.b, axis, size)
            if (a && b) result = [a[0] + b[0], a[1] + b[1]]
        } else {
            const lower = Math.max(horizontal ? node.a.minW : node.a.minH,
                size - (horizontal ? node.b.maxW : node.b.maxH))
            const upper = Math.min(horizontal ? node.a.maxW : node.a.maxH,
                size - (horizontal ? node.b.minW : node.b.minH))
            for (let cut = lower; cut <= upper; ++cut) {
                const a = range(node.a, axis, cut), b = range(node.b, axis, size - cut)
                if (!a || !b) continue
                const lo = Math.max(a[0], b[0]), hi = Math.min(a[1], b[1])
                if (lo <= hi) result = result ? [Math.min(result[0], lo), Math.max(result[1], hi)] : [lo, hi]
            }
        }
        node.ranges[key] = result
        return result
    }
    function solve(node, w, h) {
        if (w < node.minW || w > node.maxW || h < node.minH || h > node.maxH
                || w * h < node.minArea || w * h > node.maxArea) return null
        // 普通封面最大长宽比为 2:1；6×6 仅由选中封面使用。
        if (node.key && !node.focused && !isPackingSize(w, h)) return null
        // 每个节点只索引自己的尺寸区间，避免用整幅地图的跨度作为缓存键。
        const key = (w - node.minW) * node.cacheStride + h - node.minH
        const cached = node.cache[key]
        if (cached !== undefined) return cached
        if (node.key) {
            const desired = node.focused ? focusSpan * focusSpan : Math.max(4, node.base[2] * node.base[3] * share)
            const shape = Math.abs(Math.log((w / h) / (node.base[2] / node.base[3])))
            const movement = Math.pow(w - node.old[2], 2) + Math.pow(h - node.old[3], 2)
            const areaCost = Math.pow(w * h - desired, 2) / desired + shape * 0.4 + movement * 0.15
            const result = {cost: areaCost + (node.focused ? 0 : shapeCosts[node.preferSmallSquares ? 1 : 0][w * 7 + h])
                + (!node.focused && !isNormalSize(w, h) ? 2 : 0)}
            node.cache[key] = result
            return result
        }
        const horizontal = node.axis === "x"
        const size = horizontal ? w : h
        const aRange = range(node.a, horizontal ? "y" : "x", horizontal ? h : w)
        const bRange = range(node.b, horizontal ? "y" : "x", horizontal ? h : w)
        if (!aRange || !bRange) { node.cache[key] = null; return null }
        const lower = Math.max(aRange[0], size - bRange[1])
        const upper = Math.min(aRange[1], size - bRange[0])
        const ideal = size * node.fraction
        let left = Math.min(upper, Math.floor(ideal)), right = Math.max(lower, left + 1)
        let best = null
        // 从最接近原分割线的整数开始，距离相等时保持原有的从左至右顺序。
        while (left >= lower || right <= upper) {
            const cut = left >= lower && (right > upper || ideal - left <= right - ideal) ? left-- : right++
            const movement = Math.pow(cut - ideal, 2) * 0.35
            if (best && movement >= best.cost) break
            const a = solve(node.a, horizontal ? cut : w, horizontal ? h : cut)
            if (!a) continue
            if (best && a.cost + movement >= best.cost) continue
            const b = solve(node.b, horizontal ? size - cut : w, horizontal ? h : size - cut)
            if (!b) continue
            const cost = a.cost + b.cost + movement
            if (!best || cost < best.cost) best = {cost: cost, cut: cut, a: a, b: b}
        }
        node.cache[key] = best
        return best
    }
    const plan = solve(tree, width, height)
    if (!plan) return ({})
    const result = Object.create(null)
    function emitRects(node, layout, x, y, w, h) {
        if (node.key) {
            const parts = cardParts([x, y, w, h], node.focusedPart, node.preferSmallSquares)
            for (let part = 0; part < parts.length; ++part)
                result[node.column + "," + node.row + "," + (node.slot + part * slots.length)] = pixelRect(parts[part], pitch, gap)
            return
        }
        const horizontal = node.axis === "x", cut = layout.cut
        emitRects(node.a, layout.a, x, y, horizontal ? cut : w, horizontal ? h : cut)
        emitRects(node.b, layout.b, horizontal ? x + cut : x, horizontal ? y : y + cut,
            horizontal ? w - cut : w, horizontal ? h : h - cut)
    }
    emitRects(tree, plan, originX, originY, width, height)
    return result
}

// 全体矩形使用同一个动画进度；固定邻接顺序使中间帧也保持分离。
function interpolateRect(from, to, progress) {
    return Qt.rect(from.x + (to.x - from.x) * progress, from.y + (to.y - from.y) * progress,
        from.width + (to.width - from.width) * progress, from.height + (to.height - from.height) * progress)
}

// 仅忽略图像尺寸/质量参数，保留 id、签名等其它查询参数，避免合并不同封面。
function coverIdentity(source) {
    let value = String(source || "").trim()
    if (!value) return ""
    const queryAt = value.indexOf("?")
    if (queryAt >= 0) {
        const query = value.slice(queryAt + 1).split("&").filter(part =>
            !/^(param|w|h|width|height|quality|q|format|fit|auto)=/i.test(part)).sort()
        value = value.slice(0, queryAt) + (query.length ? "?" + query.join("&") : "")
    }
    if (/^(file:|[a-z]:[\\/])/i.test(value)) value = value.replace(/\\/g, "/").toLowerCase()
    return value
}

function modulo(value, size) {
    return ((value % size) + size) % size
}

// 环形复用池：跨过块边界时，只将最远的一列/行搬到另一侧。
function pooledCoordinate(poolIndex, first, count) {
    return first + modulo(poolIndex - modulo(first, count), count)
}

function blockVariant(column, row) {
    return modulo(column + row * 3, 4)
}

function localSlotRect(variant, index, pitch, gap) {
    const part = baseParts[variant][index % slots.length][Math.floor(index / slots.length)]
    return pixelRect(part, pitch, gap)
}

function localSlotCells(variant, index) {
    return baseCells[variant][index % slots.length][Math.floor(index / slots.length)]
}

function slotRect(column, row, index, pitch, gap) {
    const part = baseParts[blockVariant(column, row)][index % slots.length][Math.floor(index / slots.length)]
    return Qt.rect((column * blockColumns + part[0]) * pitch, (row * blockRows + part[1]) * pitch,
        part[2] * pitch - gap, part[3] * pitch - gap)
}

// 候选沿数据源环形排列，先定位起点，仅越过已出现在视口中的封面。
function nextCover(catalog, used, offset) {
    let first = 0, last = catalog.length
    while (first < last) {
        const middle = (first + last) >>> 1
        if (catalog[middle].offset < offset) first = middle + 1
        else last = middle
    }
    for (let count = 0; count < catalog.length; ++count) {
        if (first === catalog.length) first = 0
        const entry = catalog[first++]
        if (!used.has(entry.key)) return entry
    }
    return null
}

function sourceIndex(column, row, slot, count, anchor) {
    if (count <= 0) return -1
    return modulo((column * 17 + row * 31) * cardSlotCount + slot + anchor, count)
}

export { blockColumns, blockRows, focusSpan, slots, cardSlotCount, baseSplitSlots, isNormalSize, parseTileKey,
    packRegion, playbackBlockRects, interpolateRect, coverIdentity, modulo, blockVariant, localSlotRect, localSlotCells, slotRect, nextCover, sourceIndex }
