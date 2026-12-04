import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

AbstractButton {
    id: root

    property url accountIcon
    property bool tintIcon: false
    property color brandColor
    property bool loggedIn: false
    property string userName
    property string nicknameObjectName

    signal loginClicked()

    implicitHeight: 28
    implicitWidth: Math.max(0, height - 6) + accountRow.spacing + nickname.implicitWidth + 8
    padding: 0
    hoverEnabled: true
    text: loggedIn ? (userName + " ∨") : qsTranslate("Oran7Ui", "未登录∧")
    onClicked: loginClicked()
    layer.enabled: true
    layer.effect: DropShadow {
        horizontalOffset: 0
        verticalOffset: 1
        radius: 4
        samples: 9
        color: "#b3000000"
        transparentBorder: true
    }

    contentItem: Item {
        Row {
            id: accountRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5

            Rectangle {
                id: avatarCircle
                width: Math.max(0, Math.min(root.height - 6, root.width))
                height: width
                radius: width / 2
                color: "#fef2e8"

                Image {
                    width: parent.width * 1.12
                    height: width
                    anchors.centerIn: parent
                    source: root.accountIcon
                    sourceSize: Qt.size(80, 80)
                    fillMode: Image.PreserveAspectFit
                    layer.enabled: root.tintIcon
                    layer.effect: ColorOverlay { color: root.brandColor }
                }
            }

            Text {
                id: nickname
                objectName: root.nicknameObjectName
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, root.width - avatarCircle.width - accountRow.spacing - 4)
                text: root.text
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: root.loggedIn || root.hovered ? root.brandColor : Qt.alpha(root.brandColor, 0.84)
                Behavior on color {
                    ColorAnimation { duration: 170; easing.type: Easing.OutCubic }
                }
                font.pixelSize: 20
                font.bold: true
                font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
            }
        }
    }
}
