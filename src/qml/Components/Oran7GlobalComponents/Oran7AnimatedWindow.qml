// EAnimatedWindow.qml
import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects
import "../../Basic"
import "../../Settings/GlobalSettings"

Item {
    id: animationWrapper
    z: 999
    visible: false
    state: "iconState"
    width: parent.width
    height: parent.height
    anchors.fill: parent
    focus: visible && state === "fullscreenState"
    opacity: 1.0

    onWidthChanged: {
        if(animationWrapper.state === "fullscreenState")
        {
            appContainer.width = width
        }
        requestContentGeometry()
    }
    onHeightChanged: {
        if(animationWrapper.state === "fullscreenState")
        {
            appContainer.height = height
        }
        requestContentGeometry()
    }

    // 记录是否已在主题计数中登记为“打开”
    property bool _lastOpenState: false

    // 聚合：根据当前状态更新 theme.openAnimatedWindowCount
    function _updateThemeOpenCount() {
        //if (!oran7MainUiSetting) return
        var nowOpen = (state === "fullscreenState")
        if (nowOpen === _lastOpenState) return
        _lastOpenState = nowOpen
        if (nowOpen) {
            Oran7MainUiSetting.openAnimatedWindowCount += 1
        } else {
            Oran7MainUiSetting.openAnimatedWindowCount -= 1
        }
    }

    // ===== 可配置属性  =====
    property int animDuration: 450
    property real segment1Progress: 0.8
    property real segment1DurationFactor: 0.3
    property real segment2DurationFactor: 0.7
    property real maxTiltAngle: 35
    property color textColor: "white"
    property color fullscreenColor: "white"
    property bool showCloseButton: true   // 是否显示内置关闭按钮
    // 为 true 时打开直接就位全屏（交给外部自定义全屏入场转场揭幕），关闭仍保留回缩动画。
    property bool instantOpen: false
    // 开关动画固定排版再缩放；普通窗口拉伸实时排版，不拉伸文字。
    // 默认关闭，保留其它宿主原有的几何与合成方式。
    property bool stableContentGeometry: false
    readonly property bool contentGeometryPending: contentGeometryTimer.running
    property size _contentViewport: Qt.size(1, 1)
    function commitContentGeometry() {
        contentGeometryTimer.stop()
        _contentViewport = Qt.size(Math.max(1, width), Math.max(1, height))
    }
    function requestContentGeometry() {
        if (!stableContentGeometry) return
        if (!visible) commitContentGeometry()
        else if (!isAnimating) {
            _contentViewport = Qt.size(Math.max(1, width), Math.max(1, height))
            // 防抖只约束背景采样，不再延迟歌词的可用宽高。
            contentGeometryTimer.restart()
        }
    }
    Timer {
        id: contentGeometryTimer
        interval: 120
        onTriggered: if (!animationWrapper.isAnimating) animationWrapper.commitContentGeometry()
    }
    onIsAnimatingChanged: {
        if (stableContentGeometry && !isAnimating && visible
                && (_contentViewport.width !== width || _contentViewport.height !== height))
            requestContentGeometry()
    }
    onVisibleChanged: if (stableContentGeometry && !visible) contentGeometryTimer.stop()

    default property alias contentData: contentArea.data  // 允许外部添加子项

    // 初始按钮颜色
    property color buttonColor: "white"

    // ===== 内部状态属性  =====
    property bool isAnimating: false
    property var startState: ({
        x: 0,
        y: 0,
        width: 100,
        height: 100,
        radius: 55,
        color: buttonColor,
        rotationX: 0,
        rotationY: 0,
        sourceItem: null
    })

    // ===== 对外接口函数  =====
    function open(source, txt = "") {
        if (isAnimating || state === "fullscreenState") return;

        if (stableContentGeometry) commitContentGeometry()
        isAnimating = true;
        startState.sourceItem = source;
        if (startState.sourceItem) startState.sourceItem.opacity = 0;

        // 1. 获取源控件的中心点坐标映射到 animationWrapper
        var map = startState.sourceItem.mapToItem(
            animationWrapper,
            startState.sourceItem.width / 2,
            startState.sourceItem.height / 2
        );

        // 2. 将左上角设置为中心对齐后的坐标
        startState.x = map.x - startState.sourceItem.width / 2;
        startState.y = map.y - startState.sourceItem.height / 2;

        // 3. 记录宽高、圆角、颜色
        startState.width = startState.sourceItem.width;
        startState.height = startState.sourceItem.height;
        startState.radius = startState.sourceItem.radius !== undefined ? startState.sourceItem.radius : 30;

        // 颜色穿透逻辑
        function findNonTransparentColor(item) {
            if (!item || !item.visible || item.opacity <= 0.01) return null;

            if (item.color && item.color !== "transparent" && item.color !== Qt.transparent) {
                return item.color;
            }

            if (item.textColor && item.textColor !== "transparent" && item.textColor !== Qt.transparent) {
                return item.textColor;
            }

            if (item.fill && item.fill !== "transparent" && item.fill !== Qt.transparent) {
                return item.fill;
            }

            for (var i = 0; i < item.children.length; ++i) {
                var child = item.children[i];
                var foundColor = findNonTransparentColor(child);
                if (foundColor) {
                    return foundColor;
                }
            }

            return null;
        }

        startState.color = findNonTransparentColor(startState.sourceItem);
        if (!startState.color || startState.color === "transparent" || startState.color === Qt.transparent) {
            startState.color = buttonColor;
        }

        // 4. 根据源控件位置计算初始3D倾斜角度
        var sourceCenterX = startState.x + startState.width / 2;
        var sourceCenterY = startState.y + startState.height / 2;
        var windowCenterX = width / 2;
        var windowCenterY = height / 2;
        var deltaX_norm = (sourceCenterX - windowCenterX) / windowCenterX;
        var deltaY_norm = (sourceCenterY - windowCenterY) / windowCenterY;
        startState.rotationX = -deltaY_norm * maxTiltAngle;
        startState.rotationY = deltaX_norm * maxTiltAngle;

        // 手动发射信号，通知绑定更新
        startStateChanged();

        // 5. 设置 appContainer 初始状态
        if (instantOpen) {
            appContainer.x = 0;
            appContainer.y = 0;
            appContainer.width = animationWrapper.width;
            appContainer.height = animationWrapper.height;
            appContainer.radius = 0;
            appContainer.color = fullscreenColor;
            rotationX.angle = 0;
            rotationY.angle = 0;
            windowContent.opacity = 1;
            visible = true;
            state = "fullscreenState";
            isAnimating = false;
            _updateThemeOpenCount();
            return;
        }

        appContainer.x = startState.x;
        appContainer.y = startState.y;
        appContainer.width = startState.width;
        appContainer.height = startState.height;
        appContainer.radius = startState.radius;
        appContainer.color = startState.color;
        rotationX.angle = startState.rotationX;
        rotationY.angle = startState.rotationY;

        // 6. 启动动画
        visible = true;
        state = "fullscreenState";
        _updateThemeOpenCount();
    }

    // ===== UI 元素 =====
    Rectangle {
        id: appContainer

        clip: true
        transform: [
            Rotation { id: rotationY; axis { x: 0; y: 1; z: 0 } origin.x: appContainer.width / 2; origin.y: appContainer.height / 2 },
            Rotation { id: rotationX; axis { x: 1; y: 0; z: 0 } origin.x: appContainer.width / 2; origin.y: appContainer.height / 2 }
        ]

        // 屏蔽底层点击的拦截层（仅在全屏状态启用）
        MouseArea {
            id: modalBlocker
            anchors.fill: parent
            z: 0
            enabled: animationWrapper.visible && animationWrapper.state === "fullscreenState"
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            preventStealing: true
        }

        Item {
            id: windowContent
            objectName: "animatedWindowContent"
            anchors.fill: parent
            clip: true
            opacity: 0
            layer.enabled: !animationWrapper.stableContentGeometry
            z: 1

            Item {
                id: contentArea
                objectName: "animatedWindowContentArea"
                width: animationWrapper.stableContentGeometry ? animationWrapper._contentViewport.width : parent.width
                height: animationWrapper.stableContentGeometry ? animationWrapper._contentViewport.height : parent.height
                transform: Scale {
                    xScale: animationWrapper.stableContentGeometry && animationWrapper.isAnimating
                        ? windowContent.width / contentArea.width : 1
                    yScale: animationWrapper.stableContentGeometry && animationWrapper.isAnimating
                        ? windowContent.height / contentArea.height : 1
                }
                // 外部的内容会自动加到这里
            }

            Rectangle {
                id:windowContentCloseBtnRectangle
                anchors.top: parent.top;
                anchors.left: parent.left
                anchors.margins: 20
                width: 40
                height: width
                radius: windowContentCloseBtnRectangle.width/2
                visible: windowContent.opacity === 1 && animationWrapper.showCloseButton;
                color:"#f8c7c7"
                layer.enabled: true
                layer.effect:DropShadow{
                    id:windowContentCloseBtnDropShadow
                    anchors.fill: windowContentCloseBtnRectangle
                    source: windowContentCloseBtnRectangle
                    z:windowContentCloseBtnRectangle.z
                    spread: 0.4
                    samples: 60
                    radius:windowContentCloseBtnRectangle.radius + windowContentCloseBtnRectangle.width*spread
                    horizontalOffset: 0
                    verticalOffset: 0
                    SequentialAnimation on color{
                        id: shadowAnimation
                        running: BasicConfig.runningInfinitePropertyAnimation
                        loops: Animation.Infinite
                        property real transDuration: 500

                        PropertyAnimation { to: "#FFA500"; duration: shadowAnimation.transDuration}
                        PropertyAnimation { to: "#FFFF00"; duration: shadowAnimation.transDuration }
                        PropertyAnimation { to: "#00FF00"; duration: shadowAnimation.transDuration }
                        PropertyAnimation { to: "#00FFFF"; duration: shadowAnimation.transDuration }
                        PropertyAnimation { to: "#0000FF"; duration: shadowAnimation.transDuration }
                        PropertyAnimation { to: "#800080"; duration: shadowAnimation.transDuration }
                        PropertyAnimation { to: "#FF0000"; duration: shadowAnimation.transDuration }
                    }
                }
                Image {
                    id: oran7IconImage
                    anchors.fill: parent
                    source: "qrc:/image/Oran7.png"
                    mipmap: true
                    antialiasing: true
                }
                MouseArea{
                    anchors.fill: parent
                    acceptedButtons: Qt.AllButtons
                    preventStealing: true
                    enabled: animationWrapper.visible && animationWrapper.state === "fullscreenState"
                    onClicked: {
                        if (animationWrapper.isAnimating) return;
                        animationWrapper.isAnimating = true;
                        animationWrapper.state = "iconState";
                    }
                }
            }
        }
    }

    // ==== 状态定义 (States) ====
    states: [
        State {
            name: "iconState"
            PropertyChanges { target: appContainer; x: startState.x; y: startState.y; width: startState.width; height: startState.height }
            PropertyChanges { target: appContainer; radius: startState.radius; color: startState.color }
            PropertyChanges { target: rotationX; angle: startState.rotationX }
            PropertyChanges { target: rotationY; angle: startState.rotationY }
            PropertyChanges { target: windowContent; opacity: 0 }
        },
        State {
            name: "fullscreenState"
            PropertyChanges { target: appContainer; x: 0; y: 0; width: animationWrapper.width; height: animationWrapper.height }
            PropertyChanges { target: appContainer; radius: 0; color: fullscreenColor }
            PropertyChanges { target: rotationX; angle: 0 }
            PropertyChanges { target: rotationY; angle: 0 }
            PropertyChanges { target: windowContent; opacity: 1 }
        }
    ]
    // ==== 动画过渡 (Transitions) ====
    transitions: [
        Transition {
            from: "iconState"; to: "fullscreenState"
            enabled: !animationWrapper.instantOpen
            onRunningChanged: if (!running) animationWrapper.isAnimating = false

            ParallelAnimation {
                SequentialAnimation {
                    ParallelAnimation {
                        PropertyAnimation { target: rotationX; property:"angle"; to: startState.rotationX * (1 - segment1Progress); duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: rotationY; property:"angle"; to: startState.rotationY * (1 - segment1Progress); duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"radius"; to: startState.radius; duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"width"; to: startState.width + (animationWrapper.width - startState.width) * segment1Progress; duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"height"; to: startState.height + (animationWrapper.height - startState.height) * segment1Progress; duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"x"; to: startState.x * (1 - segment1Progress); duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"y"; to: startState.y * (1 - segment1Progress); duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                    }
                    ParallelAnimation {
                        PropertyAnimation { target: rotationX; property:"angle"; to: 0; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: rotationY; property:"angle"; to: 0; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"radius"; to: 0; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"width"; to: animationWrapper.width; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"height"; to: animationWrapper.height; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"x"; to: 0; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"y"; to: 0; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                    }
                }
                ColorAnimation { target: appContainer; property:"color"; to: fullscreenColor; duration: animDuration }
                SequentialAnimation {
                    PauseAnimation { duration: animDuration * 0.5 }
                    NumberAnimation { target: windowContent; property:"opacity"; to: 1; duration: animDuration * 0.5 }
                }
            }
        },

        Transition {
            from: "fullscreenState"; to: "iconState"
            onRunningChanged: {
                if (!running) {
                    animationWrapper.isAnimating = false;
                    animationWrapper.visible = false;
                    if (startState.sourceItem) {
                        startState.sourceItem.opacity = 1;
                        startState.sourceItem = null;
                    }
                    // 在动画收尾完成时确保聚合状态为关闭
                    _updateThemeOpenCount();
                }
            }

            ParallelAnimation {
                SequentialAnimation {
                    ParallelAnimation {
                        PropertyAnimation { target: rotationX; property:"angle"; to: startState.rotationX * segment1Progress; duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: rotationY; property:"angle"; to: startState.rotationY * segment1Progress; duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"radius"; to: startState.radius * segment1Progress; duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"width"; to: startState.width + (animationWrapper.width - startState.width) * (1 - segment1Progress); duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"height"; to: startState.height + (animationWrapper.height - startState.height) * (1 - segment1Progress); duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"x"; to: startState.x * segment1Progress; duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                        PropertyAnimation { target: appContainer; property:"y"; to: startState.y * segment1Progress; duration: animDuration * segment1DurationFactor; easing.type: Easing.InQuad }
                    }
                    ParallelAnimation {
                        PropertyAnimation { target: rotationX; property:"angle"; to: 0; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: rotationY; property:"angle"; to: 0; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"radius"; to: startState.radius; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"width"; to: startState.width; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"height"; to: startState.height; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"x"; to: startState.x; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                        PropertyAnimation { target: appContainer; property:"y"; to: startState.y; duration: animDuration * segment2DurationFactor; easing.type: Easing.OutQuad }
                    }
                }

                ColorAnimation { target: appContainer; property:"color"; to: startState.color; duration: animDuration }
                NumberAnimation { target: windowContent; property:"opacity"; to: 0; duration: animDuration * 0.4 }
            }
        }
    ]

    // 绑定：只要状态变更，尝试更新聚合计数
    onStateChanged: _updateThemeOpenCount()

    // 初始化：确保初始状态与计数一致（通常为 iconState，不会更改计数）
    Component.onCompleted: _updateThemeOpenCount()

    // 防泄漏：组件销毁时如果仍标记为打开，主动减计数
    Component.onDestruction: {
        if (_lastOpenState && Oran7MainUiSetting) Oran7MainUiSetting.openAnimatedWindowCount -= 1
    }
}
