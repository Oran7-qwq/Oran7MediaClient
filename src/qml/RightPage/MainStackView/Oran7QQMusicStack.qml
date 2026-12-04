import QtQuick
import QtQuick.Controls
import Client 1.0
import "../../Components/Oran7GlobalComponents"

// 账号由 Client 的 QQ 音乐会话管理；曲库与播放命令保留独立注入边界。
Item {
    id: root
    property string __stack__: "QQMusicStack"
    property real providerHeaderInset: 0
    property real bottomOverlayInset: 0
    property var musicService: null
    property bool serviceConnected: musicService !== null
    property var accountSession: null
    property bool loginServiceConnected: accountSession !== null
    property bool loggedIn: accountSession ? accountSession.loggedIn : false
    property bool loginBusy: accountSession ? accountSession.loginBusy : false
    property bool searchBusy: musicService ? musicService.searchBusy : false
    property bool likedBusy: musicService ? musicService.likedBusy : false
    property string userName: accountSession ? accountSession.userName : ""
    property string loginStatus: accountSession ? qsTranslate("Oran7Ui", accountSession.statusText) : ""
    property string errorMessage: musicService ? qsTranslate("Oran7Ui", musicService.errorMessage) : ""
    property var likedModel: null
    property var searchModel: null
    property color accentColor: "#31c27c"
    readonly property var uiFont: typeof Oran7UiPreferences !== "undefined"
        ? Oran7UiPreferences.font : Qt.application.font
    property bool isActive: false
    readonly property bool presentationReady: musicList.presentationReady
    readonly property int currentPageIndex: musicList.currentPageIndex
    property string _feedback: ""
    signal searchRequested(string keywords)
    signal likedRefreshRequested()
    signal loginRequested()
    signal loginCancelled()
    signal logoutRequested()
    signal trackPlayRequested(var model, int index)
    signal trackLikeRequested(var track)
    signal trackIntegrateRequested(var track)
    onLoginRequested: { if (accountSession) accountSession.startLogin() }
    onLoginCancelled: { if (accountSession) accountSession.cancelLogin() }
    onLogoutRequested: { if (accountSession) accountSession.logout() }
    onSearchRequested: function(keywords) { if (musicService) musicService.search(keywords) }
    onLikedRefreshRequested: { if (musicService) musicService.fetchLiked(true) }
    onTrackPlayRequested: function(model, index) { Client.musicQueue.activate(model, index) }
    onTrackLikeRequested: function(track) { if (musicService) musicService.toggleLike(track) }
    onTrackIntegrateRequested: function(track) { Client.toggleTrackIntegration(track) }
    onVisibleChanged: { if (!visible) loginPopup.close() }
    onIsActiveChanged: if (isActive) Qt.callLater(root.fetchLikedForActivePage)
    onMusicServiceChanged: { if (isActive) Qt.callLater(root.fetchLikedForActivePage) }

    function fetchLikedForActivePage() {
        if (isActive && musicService)
            musicService.fetchLiked()
    }

    function submitSearch() {
        const keywords = topBar.keywords
        if (!keywords.length) {
            root._feedback = qsTranslate("Oran7Ui", "请输入歌曲、歌手或专辑")
            return
        }
        if (root.searchBusy) return
        musicList.switchToPage(1)
        topBar.clearSearchFocus()
        root._feedback = root.serviceConnected ? ""
            : qsTranslate("Oran7Ui", "搜索服务暂未连接")
        if (root.serviceConnected) root.searchRequested(keywords)
    }

    Oran7MusicSearchBar {
        id: topBar
        objectName: "qqMusicSearchTopBar"
        anchors.top: parent.top
        anchors.topMargin: 7
        anchors.left: parent.left
        anchors.leftMargin: musicList.leftMargin
        providerHeaderInset: root.providerHeaderInset
        inputObjectName: "qqMusicSearchField"
        buttonObjectName: "qqMusicSearchButton"
        placeholderText: qsTranslate("Oran7Ui", "QQ 音乐")
        maximumLength: 70
        searchBusy: root.searchBusy
        onSearchRequested: root.submitSearch()

        accountControl: Oran7MusicAccountButton {
            objectName: "qqMusicAccountButton"
            accountIcon: "qrc:/image/oran7_qq_music.svg"
            nicknameObjectName: "qqMusicAccountNickname"
            brandColor: root.accentColor
            loggedIn: root.loggedIn
            userName: root.userName
            onLoginClicked: loginPopup.open()
        }
    }

    Oran7MusicPlaylistView {
        id: musicList
        entryPageActive: root.isActive
        objectName: "qqMusicPlaylist"
        bottomOverlayInset: root.bottomOverlayInset
        anchors.top: topBar.bottom
        anchors.topMargin: 7
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: statusRow.top
        anchors.bottomMargin: 3
        leftMargin: 33
        backdropBlurRequested: emptyState.blurRequested
        showAddButton: false
        showSearch: false
        showMultiSelect: root.serviceConnected && listModel !== null && listModel.count > 0
        showLoveButton: true
        showIntegrateButton: true
        // 云端排序策略接入前不提交拖拽，避免把本地排序误认为已保存到云端。
        allowDragReorder: false
        titleModel: [qsTranslate("Oran7Ui", "我喜欢的音乐"), qsTranslate("Oran7Ui", "搜索结果")]
        listModel: currentPageIndex === 0 ? root.likedModel : root.searchModel
        onCurrentPageIndexChanged: {
            isMultiSelected = false
            Qt.callLater(syncIndicesToCurrentMedia)
            root._feedback = ""
        }
        onItemClicked: function(index) { if (root.serviceConnected) root.trackPlayRequested(listModel, index) }
        onItemDoubleClicked: function(index) { if (root.serviceConnected) root.trackPlayRequested(listModel, index) }
        onItemLoved: function(index) { if (root.serviceConnected) root.trackLikeRequested(listModel.get(index)) }
        onItemIntegrated: function(index) { if (root.serviceConnected) root.trackIntegrateRequested(listModel.get(index)) }
    }
    Oran7PlaylistEmptyCard {
        id: emptyState
        playlist: musicList
        cardObjectName: "qqMusicEmptyState"
        blurObjectName: "qqMusicEmptyStateBlur"
        loginObjectName: "qqMusicEmptyLogin"
        iconSource: "qrc:/image/oran7_qq_music.svg"
        accentColor: root.accentColor
        visible: (!musicList.listModel || musicList.listModel.count === 0) && !musicList.isMultiSelected
        showLogin: musicList.currentPageIndex === 0 && !root.loggedIn
        loginText: qsTranslate("Oran7Ui", "扫码登录")
        loginGradientStart: loginPopup.loginGradientStart
        loginGradientEnd: loginPopup.loginGradientEnd
        loginTextColor: loginPopup.loginTextColor
        title: musicList.currentPageIndex === 0
            ? root.likedBusy ? qsTranslate("Oran7Ui", "正在加载喜欢的音乐…")
                : root.loggedIn ? !root.serviceConnected ? qsTranslate("Oran7Ui", "喜欢列表尚未同步")
                    : qsTranslate("Oran7Ui", "暂无喜欢的音乐")
                : qsTranslate("Oran7Ui", "登录后查看喜欢的音乐")
            : root.searchBusy ? qsTranslate("Oran7Ui", "正在搜索…")
                : !root.serviceConnected ? qsTranslate("Oran7Ui", "搜索歌曲、歌手或专辑")
                : qsTranslate("Oran7Ui", "暂无搜索结果")
        hint: !root.serviceConnected ? qsTranslate("Oran7Ui", "QQ 音乐服务暂未连接")
            : qsTranslate("Oran7Ui", "搜索歌曲、歌手或专辑")
        onLoginRequested: loginPopup.open()
    }
    Oran7MusicListStatusBar {
        id: statusRow
        statusObjectName: "qqMusicPageStatus"
        refreshObjectName: "qqMusicRefreshButton"
        loggedIn: root.loggedIn
        statusText: root.errorMessage || root._feedback
            || (!root.serviceConnected ? root.loggedIn
                    ? qsTranslate("Oran7Ui", "账号已登录，音乐服务尚未连接")
                    : qsTranslate("Oran7Ui", "QQ 音乐服务暂未连接")
                : root.loggedIn ? qsTranslate("Oran7Ui", "已登录 QQ 音乐")
                : qsTranslate("Oran7Ui", "登录后自动同步云端数据"))
        refreshEnabled: root.serviceConnected && root.loggedIn && !root.likedBusy && musicList.currentPageIndex === 0
        onRefreshRequested: root.likedRefreshRequested()
    }
    Oran7QQMusicLoginPopup {
        id: loginPopup
        serviceConnected: root.loginServiceConnected
        loggedIn: root.loggedIn
        loginBusy: root.loginBusy
        userName: root.userName
        statusText: root.loginStatus
        onLoginRequested: root.loginRequested()
        onLoginCancelled: root.loginCancelled()
        onLogoutRequested: root.logoutRequested()
    }
}
