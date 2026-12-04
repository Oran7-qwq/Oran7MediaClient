//Oran7ScreenCaptureComponent.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Client 1.0

Rectangle {
    id:root
    color: "black"
    property var screenCapture: null
    property alias renderHost: renderHost
    property int renderObject: Client.ScreenCaptureRender
    property bool firstOpen: true
    readonly property var previewFrameInfo: screenInfo
    property size sourceSizeHint: Qt.size(0, 0)
    readonly property size previewSourceSize: screenInfo.srcWidth > 0 && screenInfo.srcHeight > 0
        ? Qt.size(screenInfo.srcWidth, screenInfo.srcHeight) : sourceSizeHint
    readonly property real previewSourceAspect: previewSourceSize.height > 0
        ? previewSourceSize.width / previewSourceSize.height : 0

    // ========= 抓屏信息面板 =========
    Connections{
        target:Client
        function onVideoRenderInfoUpdated(info)
        {
            if (info.sourceTag === "screen")
                root.screenInfo = info
        }
    }
    property var screenInfo: ({})

    // =================================

    Rectangle{
        id:renderHost
        width: root.width
        height: root.height
        color:"transparent"
    }
    // Row{
    //     Button{
    //         text: "Preview"
    //         onClicked: {
    //             root.tryAttachDelayed()
    //             root.screenCapture.start()
    //         }
    //     }
    //     Button{
    //         text: "Stop"
    //         onClicked: {
    //             root.screenCapture.stop()
    //         }
    //     }
    // }

    // =============== ATTACH() ================
    function tryAttach() {
        if (!renderHost || !screenCapture) return false
        return Client.attachVideoItem(root.renderObject, renderHost)
    }
    //在onVisibleChanged或外部beagining of play video 时调用
    function tryAttachDelayed() {
        if (!root.visible) return
        if (attachTimer)
            attachTimer.restart()
        else
            Qt.callLater(tryAttachDelayed)
        console.log("tryAttachDelayed()")
    }
    Timer {
        id: attachTimer
        interval: 0
        onTriggered: {
            if (!tryAttach())
                retryTimer.start()
            else{
                if(root.firstOpen){
                    root.screenCapture.start()//自动打开预览Qt.callLater
                    root.firstOpen = false
                }
            }
        }
    }
    Timer {
        id: retryTimer
        interval: 1000
        repeat: true
        onTriggered: {
            if (tryAttach()){
                retryTimer.stop()
                if(root.firstOpen){
                    root.screenCapture.start()//自动打开预览Qt.callLater
                    root.firstOpen = false
                }
            }
        }
    }

    // ================== Component ===============//

    Component.onCompleted: {
        console.log("Oran7ScreenCaptureComponent onCompleted")
        if (!renderHost) return false
        root.screenCapture = Client.screenCapture()

        root.tryAttachDelayed()
    }
    Component.onDestruction: {
        if (attachTimer) attachTimer.stop()
        if (retryTimer) retryTimer.stop()
    }
    onVisibleChanged: {
        if (visible) {
            root.tryAttachDelayed()
        } else {
            attachTimer?.stop()
            retryTimer?.stop()
        }
    }
}
