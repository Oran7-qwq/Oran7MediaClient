import QtQuick
import QtQuick.Controls

AbstractButton {
    id: action
    property color gradientStart: "#ff1168"
    property color gradientEnd: "#fc3d49"

    implicitHeight: 44
    implicitWidth: implicitContentWidth + 32
    font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
    padding: 0
    palette.buttonText: "white"
    focusPolicy: Qt.StrongFocus
    opacity: enabled ? 1 : 0.55
    scale: down ? 0.97 : 1
    Behavior on scale { NumberAnimation { duration: 80; easing.type: Easing.OutQuad } }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    background: Rectangle {
        radius: height / 2
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { color: action.gradientStart; position: 0.0 }
            GradientStop { color: action.gradientEnd; position: 1.0 }
        }
    }
    contentItem: Label {
        text: action.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.family: action.font.family
        font.bold: true
        font.pixelSize: 17
        color: action.palette.buttonText
    }
}
