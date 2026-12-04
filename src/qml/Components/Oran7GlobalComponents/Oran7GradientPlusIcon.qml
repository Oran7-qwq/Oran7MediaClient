import QtQuick

Oran7GradientMask {
    id: root
    gradientMaskEnabled: GraphicsInfo.api !== GraphicsInfo.Software
    dynamicGradient: gradientMaskEnabled && visible
    transitionDuration: 400
    dynamicInterval: 400

    Rectangle {
        anchors.centerIn: parent
        width: root.width
        height: root.height * 0.2
        radius: height * 0.36
        color: "white"
    }

    Rectangle {
        anchors.centerIn: parent
        width: root.width * 0.2
        height: root.height
        radius: width * 0.36
        color: "white"
    }
}
