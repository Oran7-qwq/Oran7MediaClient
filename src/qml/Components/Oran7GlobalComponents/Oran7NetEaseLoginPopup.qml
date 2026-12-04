import QtQuick
import QtQuick.Controls
import Oran7NetEaseAuth 1.0

Oran7MusicLoginPopup {
    id: root

    closePolicy: Popup.NoAutoClose
    closeButtonObjectName: "neteaseMusicLoginClose"
    providerTitle: qsTranslate("Oran7Ui", "网易云音乐登录")
    subtitle: qsTranslate("Oran7Ui", "网页登录 · 无需扫码接口，更稳定")
    instructions: qsTranslate("Oran7Ui", "将打开浏览器，请在浏览器内完成登录；")
    loggedIn: NcmSession.isLoggedIn
    userName: NcmSession.userName
    loginBusy: NcmWebLogin.loginState === NcmWebLogin.StartingBrowser
        || NcmWebLogin.loginState === NcmWebLogin.WaitingLogin
        || NcmWebLogin.loginState === NcmWebLogin.Captured
    loginFailed: NcmWebLogin.loginState === NcmWebLogin.Error
    statusText: NcmWebLogin.statusText

    onLoginRequested: NcmWebLogin.start()
    onLoginCancelled: NcmWebLogin.cancel()
    onLogoutRequested: {
        NcmSession.logout()
        // 退出登录后复位网页登录状态。
        NcmWebLogin.cancel()
    }
    onClosed: {
        closeTimer.stop()
        if (!root.loggedIn)
            NcmWebLogin.cancel()
    }

    Connections {
        target: NcmWebLogin
        function onLoginSucceeded() {
            if (root.visible)
                closeTimer.restart()
        }
    }

    Timer {
        id: closeTimer
        interval: 1200
        onTriggered: root.close()
    }
}
