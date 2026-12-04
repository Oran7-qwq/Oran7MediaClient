import QtQuick
import QtQuick.Controls
import "../../Basic"

// QQ 音乐账号弹窗。只呈现外部传入的账号/登录状态，不借用网易云会话。
Oran7MusicLoginPopup {
    id: root
    objectName: "qqMusicLoginPopup"
    serviceConnected: false
    closeButtonObjectName: "qqMusicLoginClose"
    providerTitle: qsTranslate("Oran7Ui", "QQ 音乐登录")
    subtitle: qsTranslate("Oran7Ui", "官方网页扫码登录")
    startText: qsTranslate("Oran7Ui", "打开网页扫码登录")
    instructions: qsTranslate("Oran7Ui", "在官方网页中使用手机扫码，确认登录后同步账号与喜欢的音乐。")
    loginFailed: serviceConnected && !loggedIn && !loginBusy && statusText.length > 0

    panelColor: "#f5faf6"
    panelBorderColor: "#cedfd4"
    accentColor: "#46a581"
    loginGradientStart: "#31c27c"
    loginGradientEnd: "#6ed26c"
    loginTextColor: "#123b28"
    closeHoverColor: "#e4f2e9"
    closePressedColor: "#cfe7d9"

    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onAboutToShow: {
        if (BasicConfig.activeMusicAccountPopup && BasicConfig.activeMusicAccountPopup !== root)
            BasicConfig.activeMusicAccountPopup.close()
        BasicConfig.activeMusicAccountPopup = root
    }
    onClosed: {
        if (BasicConfig.activeMusicAccountPopup === root) BasicConfig.activeMusicAccountPopup = null
        if (root.loginBusy) root.loginCancelled()
    }
    Component.onDestruction: {
        if (BasicConfig.activeMusicAccountPopup === root) BasicConfig.activeMusicAccountPopup = null
    }
}
