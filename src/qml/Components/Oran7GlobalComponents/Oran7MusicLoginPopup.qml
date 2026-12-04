import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects
import Oran7Network 1.0

Popup {
    id: root

    property string closeButtonObjectName
    property string providerTitle
    property string subtitle
    property string instructions
    property string startText: qsTranslate("Oran7Ui", "在浏览器中打开登录")
    property color panelColor: "#fff5ef"
    property color panelBorderColor: "#ded0cb"
    property color accentColor: "#d9787c"
    property color loginGradientStart: "#ff1168"
    property color loginGradientEnd: "#fc3d49"
    property color loginTextColor: "white"
    property color closeHoverColor: "#f4e1df"
    property color closePressedColor: "#edcfd1"
    property bool serviceConnected: true
    property bool loggedIn: false
    property bool loginBusy: false
    property bool loginFailed: false
    property string userName
    property string statusText

    readonly property bool offline: !Oran7NetworkMonitor.online
    readonly property font uiFont: typeof Oran7UiPreferences !== "undefined"
        ? Oran7UiPreferences.font : Qt.application.font
    property string logoutError

    signal loginRequested()
    signal loginCancelled()
    signal logoutRequested()

    width: 380
    height: loggedIn ? 200 : 480
    Behavior on height { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
    onLoggedInChanged: if (!loggedIn) logoutError = ""

    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    padding: 0

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 220; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: 240; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: 170; easing.type: Easing.InOutCubic }
    }

    Overlay.modal: Rectangle {
        color: "#601a1520"
        Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.InOutCubic } }
    }

    background: Item {
        DropShadow {
            anchors.fill: surface
            source: surface
            color: "#50161018"
            verticalOffset: 8
            radius: 18
            samples: 37
            transparentBorder: true
        }
        Rectangle {
            id: surface
            anchors.fill: parent
            color: root.panelColor
            radius: 18
            border.color: root.panelBorderColor
            border.width: 1
        }
    }

    contentItem: Item {
        Item {
            anchors.fill: parent

            // ========== 已登录态 ==========
            Column {
                // 离线时隐藏"已登录：用户名"与"退出登录"按钮，改由根层"无网络连接"覆盖层展示
                visible: root.loggedIn && !root.offline
                anchors.centerIn: parent
                spacing: 16
                Text {
                    text: qsTranslate("Oran7Ui", "已登录：") + root.userName
                    textFormat: Text.PlainText
                    font.family:  (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
                    font.bold: true
                    font.pixelSize: 16
                    color: "#2ea44f"
                }
                // 退出登录按钮（与"在浏览器中打开登录"同款圆角渐变，改棕灰色）
                Oran7LoginAction {
                    objectName: "musicLoginLogout"
                    width: 220
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTranslate("Oran7Ui", "退出登录")
                    gradientStart: "#8d7a6a"
                    gradientEnd: "#5e5045"
                    onClicked: {
                        root.logoutRequested()
                        root.logoutError = root.loggedIn ? root.statusText : ""
                    }
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 300
                    text: root.logoutError
                    visible: text.length > 0
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    font.family: root.uiFont.family
                    font.pixelSize: 13
                    color: "#c42b1c"
                }
            }

            // ========== 未登录态 ==========
            Item {
                visible: !root.loggedIn
                anchors.fill: parent

                // 标题
                Label {
                    id: titleLabel
                    anchors.top: parent.top
                    anchors.topMargin: 45
                    anchors.horizontalCenter: parent.horizontalCenter
                    objectName: "musicLoginTitle"
                    text: root.providerTitle
                    font.pixelSize: 20
                    font.family: root.uiFont.family
                    color: "#2a1a22"
                    font.bold: true
                }

                // 副标题
                Label {
                    id: subtitleLabel
                    anchors.top: titleLabel.bottom
                    anchors.topMargin: 14
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.subtitle
                    font.pixelSize: 13
                    font.family: root.uiFont.family
                    color: "#98989b"
                }

                // 主体：按钮 或 状态/进度（离线时隐藏，改显"无网络"提示）
                Column {
                    anchors.top: subtitleLabel.bottom
                    anchors.topMargin: 40
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 20
                    width: 300
                    visible: !root.offline

                    // 开始与重试按钮
                    Oran7LoginAction {
                        objectName: "musicLoginStart"
                        enabled: root.serviceConnected
                        width: 300
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: !root.loginBusy
                        text: root.loginFailed ? qsTranslate("Oran7Ui", "在浏览器中打开登录") : root.startText
                        gradientStart: root.loginGradientStart
                        gradientEnd: root.loginGradientEnd
                        palette.buttonText: root.loginTextColor
                        onClicked: root.loginRequested()
                    }

                    // 进行中状态（StartingBrowser / WaitingLogin / Captured）
                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 16
                        visible: root.loginBusy

                        BusyIndicator {
                            anchors.horizontalCenter: parent.horizontalCenter
                            running: parent.visible
                            width: 44
                            height: 44
                        }

                        Label {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 280
                            wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                            objectName: "musicLoginProgress"
                            text: root.statusText
                            textFormat: Text.PlainText
                            font.pixelSize: 14
                            font.family: root.uiFont.family
                            color: "#2a1a22"
                        }

                        // 取消按钮
                        AbstractButton {
                            id: cancelButton
                            anchors.horizontalCenter: parent.horizontalCenter
                            objectName: "musicLoginCancel"
                            text: qsTranslate("Oran7Ui", "取消登录")
                            padding: 0
                            focusPolicy: Qt.StrongFocus
                            implicitWidth: implicitContentWidth
                            implicitHeight: implicitContentHeight
                            onClicked: root.loginCancelled()
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                            contentItem: Label {
                                text: cancelButton.text
                                font.pixelSize: 13
                                font.family: root.uiFont.family
                                color: "#5b9bd5"
                            }
                        }
                    }
                }

                // 状态/错误文案（错误或提示）
                Label {
                    id: statusLabel
                    objectName: "musicLoginStatus"
                    anchors.top: subtitleLabel.bottom
                    anchors.topMargin: 150
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 300
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    visible: !root.offline && !root.loginBusy && (!root.serviceConnected || root.loginFailed)
                        && text.length > 0
                    text: root.serviceConnected ? root.statusText : qsTranslate("Oran7Ui", "登录服务暂未连接")
                    textFormat: Text.PlainText
                    font.pixelSize: 13
                    font.family: root.uiFont.family
                    color: "#c42b1c"
                }

                // 底部说明
                Label {
                    id: instructionLabel
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 40
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 320
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    visible: !root.offline
                    text: root.instructions
                    font.pixelSize: 13
                    font.family: root.uiFont.family
                    color: "#bbbbbe"
                }
            }

            // 无网络覆盖提示：无论登录态，离线时显示在弹窗最上层（登录按钮/已登录文案都被盖住）
            Column {
                objectName: "musicLoginOffline"
                visible: root.offline
                anchors.centerIn: parent
                spacing: 14
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTranslate("Oran7Ui", "无网络连接")
                    font.pixelSize: 18
                    font.bold: true
                    font.family: root.uiFont.family
                    color: "#c42b1c"
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTranslate("Oran7Ui", "请检查网络连接后重试")
                    font.pixelSize: 13
                    font.family: root.uiFont.family
                    color: "#98989b"
                }
            }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.leftMargin: 22
            anchors.top: parent.top
            anchors.topMargin: 28
            width: 26
            height: 3
            radius: height / 2
            color: root.accentColor
        }

        AbstractButton {
            id: closeButton
            objectName: root.closeButtonObjectName
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.top: parent.top
            anchors.topMargin: 14
            width: 32
            height: 32
            padding: 0
            text: qsTranslate("Oran7Ui", "关闭")
            hoverEnabled: true
            onClicked: root.close()
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            background: Rectangle {
                radius: 9
                color: closeButton.down ? root.closePressedColor
                    : closeButton.hovered || closeButton.activeFocus ? root.closeHoverColor : "transparent"
            }
            contentItem: Text {
                text: "×"
                font.pixelSize: 23
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: "#67545b"
            }
        }
    }
}
