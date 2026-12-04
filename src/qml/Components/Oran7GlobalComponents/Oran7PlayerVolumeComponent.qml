import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects
import "../../Basic"
import Client 1.0

Item{
    id:root
    width: volumeIamge.width
    height:volumeIamge.height

    property color icon_defaultColor: "white"
    property color icon_hoverdColor: "white"
    property real iconSize: 0
    property color volumeSliderBkgrdColor: "white"
    readonly property bool interacting: volumeSliderPopup.visible || volumeSliderMouseArea.volumeSliderMouseArea_isPressed
    function closePopup() {
        closeTimer.stop()
        volumeSliderPopup.close()
    }
    function updatePopupClose() {
        if (iconHover.hovered || popupHover.hovered || volumeSliderMouseArea.volumeSliderMouseArea_isPressed)
            closeTimer.stop()
        else if (volumeSliderPopup.visible)
            closeTimer.restart()
    }
    onVisibleChanged: if (!visible) closePopup()
    onEnabledChanged: if (!enabled) closePopup()

    // 悬停直接读取处理器状态，不让延迟退出事件改写已经重新进入的状态。
    HoverHandler {
        id: iconHover
        objectName: "volumeIconHover"
        blocking: false
        onHoveredChanged: {
            if (hovered) {
                closeTimer.stop()
                volumeSliderPopup.open()
            } else {
                root.updatePopupClose()
            }
        }
    }
    Timer {
        id: closeTimer
        interval: 120
        onTriggered: {
            if (!iconHover.hovered && !popupHover.hovered && !volumeSliderMouseArea.volumeSliderMouseArea_isPressed)
                volumeSliderPopup.close()
        }
    }

    Image {
        id: volumeIamge
        source: "qrc:/image/volume.png"
        width: root.iconSize > 0 ? root.iconSize : implicitWidth
        height: root.iconSize > 0 ? root.iconSize : implicitHeight
        fillMode: Image.PreserveAspectFit
        mipmap: true

        anchors.verticalCenter: root.verticalCenter
        anchors.horizontalCenter: root.horizontalCenter

        layer.enabled: true
        layer.effect: ColorOverlay{
            source: volumeIamge
            color: iconHover.hovered || popupHover.hovered ? root.icon_hoverdColor : root.icon_defaultColor
        }
        MouseArea{
            id:volumeImageMouseArea
            anchors.fill: parent
            anchors.leftMargin: (parent.width - root.width) / 2
            anchors.rightMargin: anchors.leftMargin
            anchors.topMargin: (parent.height - root.height) / 2
            anchors.bottomMargin: anchors.topMargin
            hoverEnabled: false
        }
    }

    //音量调节Popup
    Popup{
        id:volumeSliderPopup
        objectName: "volumeSliderPopup"
        width: 44
        height: 120
        modal: false
        focus:false
        closePolicy: Popup.NoAutoClose
        padding: 0
        onAboutToHide: closeTimer.stop()

        y:volumeIamge.y - popupBackground.height - 2
        x:volumeIamge.x - (popupBackground.width - volumeIamge.width)/2

        background: Oran7RecommendationSurface {
            id: popupBackground
            objectName: "volumeSliderPopupSurface"
            sourceTrackingPosition: Qt.point(volumeSliderPopup.x, volumeSliderPopup.y)

            HoverHandler {
                id: popupHover
                blocking: false
                onHoveredChanged: root.updatePopupClose()
            }

            // 音量滑块
            Slider {
                id: volumeSlider
                anchors.top: parent.top
                anchors.topMargin: 10
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 28

                visible: true
                from: 0
                to: 100
                value: 50

                // 确保Slider本身不会拦截鼠标悬停事件
                hoverEnabled: false

                orientation: Qt.Vertical

                property real volumeSlider_progressValue: BasicConfig.playerVolume
                Behavior on volumeSlider_progressValue{
                    NumberAnimation{
                        duration:200
                        easing.type:Easing.OutCubic
                    }
                }
                property real volumeSliderVisibleRectangle_posY: (volumeSlider.volumeSlider_progressValue / 100 ) * volumeSlider.height
                                                                 - volumeSliderHandleRectangle.width/2
                background: Rectangle{
                    id:volumeSliderBackgroundRectangle
                    implicitWidth: 7
                    implicitHeight: volumeSlider.availableHeight
                    width: implicitWidth
                    radius: implicitWidth/2
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: "#526070"
                    Rectangle{
                        id:volumeSliderVisibleRectangle
                        width: volumeSliderBackgroundRectangle.width
                        anchors.bottom: parent.bottom
                        height: volumeSlider.volumeSliderVisibleRectangle_posY
                        color: root.volumeSliderBkgrdColor
                        radius: width/2
                    }
                }
                property real volumeSliderHandle_posY: volumeSliderBackgroundRectangle.height - volumeSliderHandleRectangle.width/2 + 2
                                                                                - (volumeSlider.volumeSlider_progressValue / 100 ) * volumeSlider.height
                handle: Rectangle{
                    id:volumeSliderHandleRectangle
                    width: volumeSliderBackgroundRectangle.width + 6
                    height: width
                    radius: width/2
                    anchors.horizontalCenter: volumeSliderBackgroundRectangle.horizontalCenter
                    color:root.volumeSliderBkgrdColor

                    y:volumeSlider.volumeSliderHandle_posY
                }
            }
            //volumeSliderMouseArea   but  anchors.fill:popupBackground
            MouseArea{
                id:volumeSliderMouseArea
                property bool volumeSliderMouseArea_isPressed: false
                onVolumeSliderMouseArea_isPressedChanged: root.updatePopupClose()
                function outsideBothRegions(x, y) {
                    return !contains(Qt.point(x, y)) && !root.contains(mapToItem(root, x, y))
                }
                anchors.fill: parent
                onPressed:{
                    volumeSliderMouseArea.volumeSliderMouseArea_isPressed=true
                }
                onReleased: function(mouse) {
                    volumeSliderMouseArea.volumeSliderMouseArea_isPressed=false
                    // 拖动独占鼠标时 HoverHandler 可能保留旧状态，松开后以实际坐标判断。
                    if (outsideBothRegions(mouse.x, mouse.y)) root.closePopup()
                }
                onCanceled: {
                    volumeSliderMouseArea_isPressed = false
                    if (outsideBothRegions(mouseX, mouseY)) root.closePopup()
                }
                onPositionChanged: (mouse) =>{
                    if(volumeSliderMouseArea.volumeSliderMouseArea_isPressed === false)return ;

                    var pos = mapToItem(volumeSlider,mouse.x, mouse.y)
                    var posY=pos.y
                    var progressRealValue=100 - (posY / volumeSlider.height) * 100

                    if(progressRealValue > 100 || progressRealValue < 0)return ;

                    //console.log(progressRealValue)
                    //volumeSlider.volumeSlider_progressValue = progressRealValue

                    Client.setVolume(Math.floor(progressRealValue))

                }
            }

            //volumeValue Label
            Label{
                id:volumeValue
                anchors.top:volumeSlider.bottom
                anchors.topMargin: 6
                anchors.horizontalCenter: volumeSlider.horizontalCenter
                font.pixelSize: 11
                font.bold: true
                color: "#f2f0f5"
                text:Math.floor(volumeSlider.volumeSlider_progressValue) + "%"
            }

        }

        //enter Animation
        enter: Transition {
            NumberAnimation {
                property: "opacity";
                from: 0.0;
                to: 1.0;
                duration: 100
                easing.type:Easing.OutCubic
            }
        }
        //exit Aniamtion
        exit: Transition {
            NumberAnimation {
                property: "opacity";
                from: 1.0;
                to: 0.0;
                duration: 100
                easing.type:Easing.OutCubic
            }
        }
    }
}
