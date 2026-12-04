import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects
import "../../Basic"

Item {
    id: root

    property real providerHeaderInset: 0
    property string inputObjectName
    property string buttonObjectName
    property bool searchBusy: false
    property alias placeholderText: searchField.placeholderText
    property alias maximumLength: searchField.maximumLength
    property alias accountControl: accountLoader.sourceComponent
    readonly property string keywords: searchField.text.trim()
    readonly property real availableWidth: Math.max(0, Math.min(460, parent.width - providerHeaderInset - 48))
    property bool hoverFromSearch: false

    signal searchRequested()

    width: searchFrame.x + searchFrame.width
    height: 45

    function clearSearchFocus() {
        searchField.focus = false
    }

    // 从搜索框移到同一行的登录入口时继续保持展开。
    HoverHandler {
        onHoveredChanged: if (!hovered) root.hoverFromSearch = false
    }

    Item {
        id: searchFrame
        readonly property real expandedWidth: Math.max(0, root.availableWidth - accountLoader.width - anchors.leftMargin)
        readonly property real compactWidth: Math.min(156, expandedWidth)

        anchors.left: accountLoader.right
        anchors.leftMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: root.hoverFromSearch || searchField.activeFocus ? expandedWidth : compactWidth
        height: parent.height
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: "#fff5ef"

            layer.enabled: searchField.activeFocus
            layer.effect: DropShadow {
                color: "#80000000"
                radius: 10
                samples: 21
                verticalOffset: 3
            }
        }

        HoverHandler {
            onHoveredChanged: if (hovered) root.hoverFromSearch = true
        }

        Behavior on width {
            NumberAnimation {
                duration: 500
                easing.type: Easing.OutCubic
            }
        }

        AbstractButton {
            id: searchButton
            objectName: root.buttonObjectName
            anchors.left: parent.left
            anchors.leftMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            width: 30
            height: 30
            enabled: !root.searchBusy
            hoverEnabled: true
            text: qsTranslate("Oran7Ui", "搜索")
            onClicked: root.searchRequested()
            background: Rectangle {
                radius: width / 2
                color: searchButton.down ? "#30fc3d49"
                    : searchButton.hovered || searchButton.activeFocus ? "#18fc3d49" : "transparent"
            }
            contentItem: Item {
                Image {
                    width: 20
                    height: 20
                    anchors.centerIn: parent
                    source: "qrc:/image/search.png"
                    sourceSize: Qt.size(20, 20)
                    fillMode: Image.PreserveAspectFit
                }
            }
        }

        TextField {
            id: searchField
            objectName: root.inputObjectName
            anchors.left: searchButton.right
            anchors.leftMargin: 5
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            padding: 0
            clip: true
            placeholderTextColor: "#75616a"
            color: "#2a1a22"
            font.pixelSize: 14
            font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
            selectByMouse: true
            verticalAlignment: TextInput.AlignVCenter
            background: Item {}
            onActiveFocusChanged: if (activeFocus) BasicConfig.newTextAreaFocused(searchField)
            onAccepted: root.searchRequested()
        }
    }

    Loader {
        id: accountLoader
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(item ? item.implicitWidth : 0, root.availableWidth * 0.42)
        height: parent.height
    }

    Connections {
        target: BasicConfig
        function onClickedOutside() { root.clearSearchFocus() }
    }
}
