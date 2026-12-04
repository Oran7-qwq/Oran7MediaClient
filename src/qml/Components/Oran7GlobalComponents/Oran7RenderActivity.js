.pragma library

// 页面实例保留，所属页面隐藏或被覆盖时停止动态采样；普通业务状态不参与。
function allowed(item) {
    for (let current = item; current; current = current.parent) {
        if (typeof current.renderingActive === "boolean" && !current.renderingActive) return false
    }
    return true
}
