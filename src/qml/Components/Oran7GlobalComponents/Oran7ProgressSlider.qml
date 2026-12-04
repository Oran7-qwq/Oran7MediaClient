import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects
import "../../Basic"

import Client 1.0
import Oran7UI.Impl 1.0

Rectangle{
    id:root
    width:parent.width * 0.8
    height: 10
    color:"transparent"
    visible: true

    // ===Api ===

    // --- config  ---

    property var sliderColor_themeItems : [
        {default_Color: "#00DDDD",sel_Color: "cyan"},
        {default_Color: "#c74054",sel_Color: "#fc3c55"}
    ]
    property int sliderColor_themeIndex: 1

    property bool visibleProgresTrack_GradientMaskEnabeld: false
    property int visibleProgresTrack_GradientMaskColorIndex: 0
    property bool visibleProgressTrack_DynamicGradientMaskEnabled:false
    property int visibleProgressTrack_DrnamicGradientMask_transitionDuration:Oran7Theme.Primary.durationVerySlow

    // --- signal ---

     signal positionChanged()
    signal seekCommitted(int seconds)
    property bool autoSeek: true
    property bool useNormalizedProgress: false

    //========

    property int progressHandleWidth: 12
    property color progressHandleColor: "white"
    property color trackColor: Oran7Theme.Oran7ProgressSlider.trackColor ?? "gray"
    property real trackOpacity: Oran7Theme.Oran7ProgressSlider.trackOpacity ?? 0.3
    property color trackBorderColor: "transparent"
    property real trackBorderWidth: 0
    readonly property bool hovered: progressRectanleMouseArea.containsMouse

    property real visibleProgressX: 0.0
    Behavior on visibleProgressX{
        NumberAnimation{
            duration:   200 //10ms
            easing.type: Easing.OutCubic
        }
    }
    property real progressHandleX: 0-progressHandle.width/2
    Behavior on progressHandleX {
        NumberAnimation{
            duration:200
            easing.type:Easing.OutCubic
        }
    }
    property string visibleColor:root.sliderColor_themeItems[root.sliderColor_themeIndex].default_Color

    property real ratio: 0
    property real displayedRatio: Math.max(0, Math.min(1, ratio))
    Behavior on displayedRatio {
        enabled: root.useNormalizedProgress && !root.isPressed
        NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
    }
    readonly property real fillWidth: useNormalizedProgress ? width * displayedRatio
        : Math.max(0, Math.min(width, visibleProgressX))
    property int allSecondTime:0          //单位s
    property int nowSecondTime: 0     //单位s

    readonly property string nowTimeText: String(Math.floor(Math.floor(root.nowSecondTime/60)/10))+String(Math.floor(root.nowSecondTime/60)%10)+": "
                                          +String(Math.floor((root.nowSecondTime%60/10)))+String((root.nowSecondTime%60%10))
    readonly property string allTimeText: String(Math.floor(Math.floor(root.allSecondTime/60)/10))+String(Math.floor(root.allSecondTime/60)%10)+": "
                                          +String(Math.floor((root.allSecondTime%60/10)))+String((root.allSecondTime%60%10))

    property int focusedPlayer: -1

    //Mouse
    property bool isPressed: false
    property bool isInOutSide: true
    function updateFromMouse(mouseX) {
        var position = Math.max(0, Math.min(root.width, mouseX))
        if (root.useNormalizedProgress) {
            root.ratio = root.width > 0 ? position / root.width : 0
        } else {
            root.progressHandleX = position - root.progressHandleWidth / 2
            root.visibleProgressX = position
        }
        root.nowSecondTime = root.width > 0 ? root.allSecondTime * position / root.width : 0
    }

    Slider{
        id:progressSlier
        anchors.verticalCenter: parent.verticalCenter
        from: 0
        to: BasicConfig.max_Slider_Value
        height: root.height
        width: root.width
        handle:Rectangle{
            id:progressHandle
            width:root.progressHandleWidth
            height: width
            radius: width/2
            color: root.progressHandleColor
            visible: false
            anchors.verticalCenter: parent.verticalCenter
            x: root.useNormalizedProgress ? root.fillWidth - width / 2 : root.progressHandleX
            z:visiableRectangle.z + 1
        }
        background:Rectangle{
            id:progressBackgroundRectangle
            anchors.fill: parent
            radius:parent.height/2
            color: root.trackColor
            opacity: root.trackOpacity
            border.color: root.trackBorderColor
            border.width: root.trackBorderWidth
            clip: true
        }
        Oran7GradientMask{
            id:trakGradientMaskArea
            // 进度色带直接绘制渐变，持续缩放时无需重建遮罩纹理。
            gradientMaskEnabled: false
            gradientColorIndex:root.visibleProgresTrack_GradientMaskColorIndex
            dynamicGradient: root.visibleProgressTrack_DynamicGradientMaskEnabled
            transitionDuration:root.visibleProgressTrack_DrnamicGradientMask_transitionDuration
            height:progressBackgroundRectangle.height
            width: root.fillWidth
            anchors.left: progressBackgroundRectangle.left
            anchors.top: progressBackgroundRectangle.top
            Rectangle{
                id:visiableRectangle
                height:parent.height
                width: root.fillWidth
                anchors.left: parent.left
                anchors.top: parent.top
                color: root.visibleColor
                radius: height / 2
                gradient: root.visibleProgresTrack_GradientMaskEnabeld ? progressGradient : null
            }
        }
        Gradient {
            id: progressGradient
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: trakGradientMaskArea.beginColor }
            GradientStop { position: 0.5; color: trakGradientMaskArea.middleColor }
            GradientStop { position: 1; color: trakGradientMaskArea.endColor }
        }
    }
    MouseArea{
        id:progressRectanleMouseArea
        anchors.fill: parent
        hoverEnabled: true
        onEntered: {
            progressHandle.visible = true
            root.isInOutSide=false
            root.visibleColor=root.sliderColor_themeItems[root.sliderColor_themeIndex].sel_Color
        }
        onExited: {
            if(root.isPressed===false)
            {
                progressHandle.visible = false
                root.visibleColor=root.sliderColor_themeItems[root.sliderColor_themeIndex].default_Color
            }
            root.isInOutSide=true
        }
        onPressed: (mouse)=>{
            root.isPressed=true
            root.updateFromMouse(mouse.x)
        }
        onReleased: {
            var seconds = root.nowSecondTime
            root.isPressed=false
            if(root.isInOutSide===true)
            {
                progressHandle.visible = false
                root.visibleColor=root.sliderColor_themeItems[root.sliderColor_themeIndex].default_Color
            }
            if(root.autoSeek && BasicConfig.globalPlayingFocus === root.focusedPlayer)
                Client.seekTo(seconds)
            root.seekCommitted(seconds)
        }
        onMouseXChanged: (mouse)=>{
            if(root.isPressed===true)
            {
                root.updateFromMouse(mouse.x)
            }
        }

        property point lastPos: Qt.point(-99999, -99999)
        property bool hasLast: false
        property real moveThreshold: Oran7Theme.Oran7ProgressSlider.moveThreshold
        onPositionChanged: mouse =>{
            if(root.isInOutSide && !root.isPressed){
                hasLast = false
                return;
            }

            const p = Qt.point(mouse.x,mouse.y)
            if(!hasLast){
                lastPos = p;
                hasLast = true
                return;
            }
            //console.log(p)
            const dx = p.x - lastPos.x
            const dy = p.y - lastPos.y
            const dist2 = dx * dx + dy * dy;
            if(dist2 >= moveThreshold  * moveThreshold){
                root.positionChanged()
            }
        }
    }
}
