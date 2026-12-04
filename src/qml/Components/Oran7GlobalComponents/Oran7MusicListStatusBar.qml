import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: root

    property alias statusText: statusLabel.text
    property alias statusObjectName: statusLabel.objectName
    property alias refreshObjectName: refreshButton.objectName
    property alias refreshEnabled: refreshButton.enabled
    property bool loggedIn: false
    signal refreshRequested()

    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    anchors.leftMargin: 33
    anchors.rightMargin: 16
    anchors.bottomMargin: 15
    height: 12
    spacing: 8

    Rectangle {
        width: 5; height: 5; radius: 2.5
        color: root.loggedIn ? "#31c27c" : "#e99763"
    }

    Label {
        id: statusLabel
        Layout.fillWidth: true
        font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
        font.pixelSize: 12
        color: root.loggedIn ? "#31c27c" : "#d5d3d0"
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }

    AbstractButton {
        id: refreshButton
        implicitWidth: 30
        implicitHeight: 30
        padding: 0
        hoverEnabled: true
        text: qsTranslate("Oran7Ui", "刷新列表")
        opacity: enabled ? 1 : 0.42
        ToolTip.visible: hovered
        ToolTip.delay: 500
        ToolTip.text: refreshButton.text
        onClicked: root.refreshRequested()

        background: Rectangle {
            radius: height / 2
            color: refreshButton.down ? "#60404a57"
                : refreshButton.hovered || refreshButton.visualFocus ? "#50394049" : "#362c343d"
        }

        contentItem: Item {
            Oran7GradientMask {
                anchors.centerIn: parent
                width: 20; height: 20
                gradientMaskEnabled: GraphicsInfo.api !== GraphicsInfo.Software
                dynamicGradient: gradientMaskEnabled && visible
                transitionDuration: 400
                dynamicInterval: 400

                Image {
                    anchors.fill: parent
                    source: "qrc:/image/mage_refresh-reverse.png"
                    sourceSize: Qt.size(20, 20)
                    fillMode: Image.PreserveAspectFit
                }
            }
        }
    }
}
