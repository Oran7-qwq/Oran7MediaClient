import QtQuick

// 直接沿用原歌单的字体、封面、按钮、强调色及交互，只替换行背景。
Oran7MusicPlaylistView {
    titleModel: []
    animatePageEntry: false
    preserveViewportOnModelReset: true
    simplifiedPresentation: true
    showAddButton: false
    showSearch: false
    showMultiSelect: false
    allowDragReorder: false
    showLoveButton: true
    showIntegrateButton: true
}
