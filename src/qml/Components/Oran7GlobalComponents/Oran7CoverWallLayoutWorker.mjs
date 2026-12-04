import { packRegion } from "./Oran7CoverWallLayout.mjs"

WorkerScript.onMessage = function(request) {
    const { id, column, row, columns, rows, focus, pitch, gap, previous } = request
    WorkerScript.sendMessage({id: id, rects: packRegion(column, row, columns, rows, focus, pitch, gap, previous)})
}
