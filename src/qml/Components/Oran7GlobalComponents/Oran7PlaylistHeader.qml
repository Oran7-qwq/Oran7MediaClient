import QtQuick 2.15
import QtQuick.Controls
import QtQuick.Dialogs
import Qt5Compat.GraphicalEffects
import "../../Basic"
import Client 1.0

import Oran7UI.Impl

Item {
    required property var view
    required property var listView
    required property var reorderController
    property alias currentPageIndex: titleRepeater.focIndex
    height: titleFlow.height

    // 放在 Flow 外，避免下划线的宽度变化挤动页签。
    Rectangle {
        id: underline
        objectName: "playlistHeaderUnderline"

        property Item targetLabel: null
        property real progress: 1
        property real startLeft: 0
        property real startRight: 0
        property bool movingRight: true
        readonly property real targetCenter: targetLabel ? titleFlow.x + targetLabel.x + targetLabel.width / 2 : 0
        readonly property real targetWidth: targetLabel ? Math.min(targetLabel.width, Math.max(12, targetLabel.width - 24)) : 0
        readonly property real leadingProgress: 1 - Math.pow(1 - progress, 3)
        readonly property real trailingProgress: progress * progress * (3 - 2 * progress)
        readonly property real leftEdge: startLeft + (targetCenter - targetWidth / 2 - startLeft)
            * (movingRight ? trailingProgress : leadingProgress)
        readonly property real rightEdge: startRight + (targetCenter + targetWidth / 2 - startRight)
            * (movingRight ? leadingProgress : trailingProgress)

        visible: targetLabel !== null
        x: leftEdge
        y: targetLabel ? titleFlow.y + targetLabel.y + targetLabel.height + 3 : 0
        width: Math.max(0, rightEdge - leftEdge)
        height: 3
        radius: height / 2
        color: Oran7Theme.Oran7MusicPlaylistView["colorPrimaryBase-7"]

        function follow(label, animate) {
            const slide = animate && label && targetLabel && visible && label.y === targetLabel.y
            // 连续切换时从屏幕上的两端继续移动。
            const previousLeft = leftEdge
            const previousRight = rightEdge
            slideAnimation.stop()
            if (!slide) {
                targetLabel = label ?? null
                progress = 1
                return
            }
            startLeft = previousLeft
            startRight = previousRight
            movingRight = titleFlow.x + label.x + label.width / 2 >= (startLeft + startRight) / 2
            progress = 0
            targetLabel = label
            slideAnimation.start()
        }

        NumberAnimation {
            id: slideAnimation
            target: underline
            property: "progress"
            from: 0
            to: 1
            duration: 320
        }
    }

    // ===== 标题栏 =====
    Flow {
        id: titleFlow
        objectName: "playlistHeaderTabs"
        anchors.top: parent.top
        anchors.left: parent.left
        spacing: 16

        Repeater {
            id: titleRepeater
            model: view.titleModel ? view.titleModel : [qsTranslate("Oran7Ui", "列表")]
            anchors.fill: parent
            property int focIndex: 0
            onItemAdded: function(index, item) {
                if (index === focIndex)
                    underline.follow(item, false)
            }
            onItemRemoved: function(index, item) {
                if (item === underline.targetLabel)
                    underline.follow(null, false)
            }
            // 页签只更新导航状态；模型绑定和焦点同步统一由列表门面处理。
            onFocIndexChanged: {
                underline.follow(itemAt(focIndex), true)
                if (view.pageListModels && view.pageListModels.length > 0
                        && focIndex >= 0 && focIndex < view.pageListModels.length) {
                    view.isMultiSelected = false;
                }
            }
            delegate: Label {
                objectName: "playlistTabLabel" + index
                text: modelData
                font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
                font.bold: true
                font.pixelSize: 24
                color: index === titleRepeater.focIndex ? Oran7Theme.Oran7MusicPlaylistView["colorPrimaryBase-8"] :
                                     Oran7Theme.Oran7MusicPlaylistView["colorPrimaryBase-5"]
                layer.enabled: true
                layer.effect: DropShadow {
                    horizontalOffset: 0
                    verticalOffset: 1
                    radius: 4
                    samples: 9
                    color: "#b3000000"
                    transparentBorder: true
                }
                Behavior on color { ColorAnimation { duration: 180 } }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        titleRepeater.focIndex = index;
                    }
                }
            }
        }
    }

    // ===== 搜索框 =====
    Rectangle {
        id: searchRect
        objectName: "playlistHeaderSearchRect"
        anchors.right: multiSelectRect.left
        anchors.rightMargin: 10
        anchors.verticalCenter: titleFlow.verticalCenter
        anchors.top: parent.top

        property int initWidth: view.showSearch ? 60 : 0
        width: searchRect.initWidth
        height: 30
        color: "#fef2e8"
        radius: height / 2
        border.width: 1
        border.color: "#4d4d56"
        visible: view.showSearch

        TextField {
            id: searchField
            objectName: "playlistHeaderSearchField"
            anchors.top: parent.top
            anchors.topMargin: 2
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 2
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.rightMargin: 8
            color: view.playlistText
            font.pixelSize: 16
            font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
            background: Rectangle {
                color: "transparent"
            }

            onFocusChanged: {
                if (focus) {
                    BasicConfig.newTextAreaFocused(searchField);
                    searchRectParallelAnimation_maxsize.restart();
                }
                else{
                    if(searchField.text.length === 0)
                        searchRectParallelAnimation_minisize.restart();
                }

            }

            onTextChanged: {
                var text = searchField.text.trim();
                if (text.length === 0) {
                    view.searchActive = false;
                    view.searchQuery = "";
                } else {
                    if (!view.searchActive) {
                        view._savedPlayingPath = listView.playingIndex >= 0 ?
                            view.listModel.get(listView.playingIndex).filepath : "";
                        view._savedSelectedPath = listView.itemSelected_index >= 0 ?
                            view.listModel.get(listView.itemSelected_index).filepath : "";
                    }
                    view.searchActive = true;
                    view.searchQuery = text;
                }
            }
        }
        Connections {
            target: BasicConfig
            function onClickedOutside() {
                if (searchField.focus === true)
                    searchField.focus = false;
            }
        }

        ParallelAnimation {
            id: searchRectParallelAnimation_maxsize
            PropertyAnimation {
                target: searchRect
                property: "width"
                from: searchRect.initWidth
                to: searchRect.initWidth * 2
                easing.type: Easing.OutCubic
            }
        }
        ParallelAnimation {
            id: searchRectParallelAnimation_minisize
            PropertyAnimation {
                target: searchRect
                property: "width"
                from: searchRect.width
                to: searchRect.initWidth
                easing.type: Easing.OutCubic
            }
        }
        HoverHandler{
            id: headerSearchHover
            enabled: true
            acceptedDevices: PointerDevice.Mouse
            onHoveredChanged: {
                reorderController.setButtonCursor(headerSearchHover)
            }
        }
    }

    // ===== 多选按钮 =====
    Rectangle {
        id: multiSelectRect
        objectName: "playlistHeaderMultiSelect"
        width: 40
        height: width
        anchors.top: parent.top
        anchors.topMargin: 4
        anchors.right: parent.right
        anchors.rightMargin: 30
        // 盖过 dragController(z=20) 等，保证始终可点击
        z: 100

        color: "transparent"
        visible: view.showMultiSelect

        layer.enabled: true
        layer.effect: DropShadow {
            horizontalOffset: 0
            verticalOffset: 1
            radius: 4
            samples: 15
            color: "#b3000000"
            transparentBorder: true
        }

        Image {
            id: multiSelectIcon
            anchors.fill: parent
            source: "qrc:/image/selectmore.png"
            sourceSize.width: parent.width
            sourceSize.height: parent.height

            asynchronous: true
            cache: false
            mipmap: true

            layer.enabled: true
            layer.effect: ColorOverlay {
                source: multiSelectIcon
                color: multiSelectRect_HoverHandler.hovered ? Oran7Theme.Oran7MusicPlaylistView["colorPrimaryBase-8"] :
                                                              Oran7Theme.Oran7MusicPlaylistView["colorPrimaryBase-5"]
            }

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    view.isMultiSelected = !view.isMultiSelected;
                }
            }
            HoverHandler{
                id:multiSelectRect_HoverHandler
                enabled: true
                acceptedDevices: PointerDevice.Mouse
                onHoveredChanged: {
                    reorderController.setButtonCursor(multiSelectRect_HoverHandler)
                }
            }
        }
    }


}
