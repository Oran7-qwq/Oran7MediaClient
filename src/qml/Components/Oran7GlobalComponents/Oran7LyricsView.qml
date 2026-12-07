import QtQuick 2.15
import QtQuick.Controls
import QtQuick.Effects
import Qt5Compat.GraphicalEffects
import Client 1.0
import LyricsModel 1.0
import BasicConfig 1.0

import Oran7UI.Impl

Item {
    id: lyricsViewRoot

    // --- public ---
    property color hightLight_LyricsColor: "#fef2e8"
    property color deepLight_LyricsColor: "#8a8a8f"
    property int hightLight_LyricsFontSize: 25
    property int deepLight_LyricsFontSize: 20
    readonly property int lineTransitionDuration: 500
    // 全屏舞台独立排版，不改变其它宿主的默认外观。
    property bool stagePresentation: false
    property bool presentationActive: true
    property bool depthBlurEnabled: false
    property string mediaKey: ""
    onMediaKeyChanged: {
        scrollAnimation.stop()
        autoScrollResumeTimer.stop()
        notFoundResetTimer.stop()
        userInteracting = false
        _onlineSearchStatus = 0
        lyricsModel.clearLyrics()
    }
    readonly property int currentLine: lyricsModel.currentLine
    readonly property int lineCount: lyricsModel.count
    readonly property real focusPosition: stagePresentation ? 0.44 : 0.5
    // 响应式字号变化只缩放同一份字形，连续拉伸不反复生成字号纹理。
    readonly property int layoutFontPixelSize: stagePresentation
        ? Math.max(48, hightLight_LyricsFontSize, deepLight_LyricsFontSize)
        : Math.max(hightLight_LyricsFontSize, deepLight_LyricsFontSize)

    onPresentationActiveChanged: {
        scrollAnimation.stop()
        if (presentationActive) {
            userInteracting = false
            autoScrollResumeTimer.stop()
            lyricsModel.updateTime(Client.playback.positionMs / 1000)
            Qt.callLater(scrollToCurrentLine)
        }
    }

    // --- private ---

    // 用户是否正在手动滚动/交互
    property bool userInteracting: false
    // 用户停止交互后，延迟恢复自动滚动的定时器
    property int autoScrollResumeDelay: 1500

    // 在线歌词搜索状态：0=默认(纯音乐请欣赏) 1=正在拉取 2=未找到
    property int _onlineSearchStatus: 0

    LyricsModel {
        id: lyricsModel
    }

    // 公共方法：立即跳转到当前活跃歌词行（无动画，用于窗口打开时）
    function scrollToCurrentLine() {
        lyricsListView.centerCurrentLine(false)
    }

    // 无歌词时显示占位文字
    Label {
        objectName: "lyricsEmptyState"
        visible: !lyricsModel.hasLyrics
        text: {
            if (_onlineSearchStatus === 1) return qsTranslate("Oran7Ui", "正在拉取歌词......")
            if (_onlineSearchStatus === 2) return qsTranslate("Oran7Ui", "未找到歌词...")
            return qsTranslate("Oran7Ui", "纯音乐，请欣赏")
        }
        anchors.centerIn: parent
        color: lyricsViewRoot.hightLight_LyricsColor
        font.pixelSize: lyricsViewRoot.hightLight_LyricsFontSize
        font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
        font.bold: true
        opacity: 1

        Behavior on opacity { NumberAnimation { duration: Oran7Theme.Primary.durationFast } }
        layer.enabled: true
        layer.effect: DropShadow {
            horizontalOffset: 0
            verticalOffset: 1
            radius: 4
            samples: 9
            color: "#b3000000"
            transparentBorder: true
        }
    }

    // "未找到歌词" 显示 3 秒后恢复为 "纯音乐，请欣赏"
    Timer {
        id: notFoundResetTimer
        interval: 3000
        onTriggered: lyricsViewRoot._onlineSearchStatus = 0
    }

    // 歌词列表上下边缘淡出遮罩（仅全屏舞台 RHI 模式下启用，挂载在列表外层容器上避免干扰 Flickable）
    Item {
        id: listEdgeFadeMask
        anchors.fill: listStageContainer
        visible: false
        layer.enabled: lyricsViewRoot.stagePresentation && GraphicsInfo.api !== GraphicsInfo.Software
        layer.smooth: true

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#00ffffff" }
                GradientStop { position: 0.14; color: "#ffffffff" }
                GradientStop { position: 0.86; color: "#ffffffff" }
                GradientStop { position: 1.0; color: "#00ffffff" }
            }
        }
    }

    Item {
        id: listStageContainer
        anchors.fill: parent
        visible: lyricsModel.hasLyrics
        layer.enabled: lyricsViewRoot.stagePresentation && GraphicsInfo.api !== GraphicsInfo.Software
        layer.smooth: true
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: listEdgeFadeMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        // 歌词 ListView
        ListView {
            id: lyricsListView
            objectName: "lyricsStageList"
            anchors.fill: parent
            anchors.leftMargin: lyricsViewRoot.stagePresentation ? 0 : 60
            anchors.rightMargin: lyricsViewRoot.stagePresentation ? 0 : 60
            clip: true
            interactive: true
            flickDeceleration: 3000
            boundsBehavior: Flickable.StopAtBounds
            cacheBuffer: height

        model: lyricsModel

        // 行距与基线高度
        property real lineSpacing: lyricsViewRoot.stagePresentation ? 14 : 14
        property real baseLineHeight: lyricsViewRoot.stagePresentation
            ? Math.max(38, lyricsViewRoot.layoutFontPixelSize * 1.18) : 40
        // 活跃字号与排版基准字号的缩放比，用于把容器宽高换算回真实屏幕占用尺寸。
        readonly property real activeRenderScale: lyricsViewRoot.stagePresentation
            ? Math.max(0.25, lyricsViewRoot.hightLight_LyricsFontSize / Math.max(1, lyricsViewRoot.layoutFontPixelSize))
            : 1.0

        // 用 Flickable 的 margin 代替 header/footer 做上下留白
        // 让第一行和最后一行都能滚到 ListView 正中间
        topMargin: height * lyricsViewRoot.focusPosition
        bottomMargin: height * (1 - lyricsViewRoot.focusPosition)

        // ── 滚动定位：统一函数，避免三处公式各算各的 ──

        function targetYForCurrentLine() {
            // 长句换行后的高度不同，必须使用实际委托几何，不能以索引乘固定行高。
            var current = itemAtIndex(lyricsModel.currentLine)
            if (!current) {
                var previousY = contentY
                positionViewAtIndex(lyricsModel.currentLine, ListView.Center)
                forceLayout()
                current = itemAtIndex(lyricsModel.currentLine)
                var positionedY = contentY
                contentY = previousY
                if (!current) return positionedY
            }
            var targetY = current.y + current.height / 2 - height * lyricsViewRoot.focusPosition

            // 使用 topMargin 后，contentY 允许是负数，不能再从 0 开始 clamp
            var minY = -topMargin
            var maxY = Math.max(minY, contentHeight - height + bottomMargin)

            return Math.max(minY, Math.min(targetY, maxY))
        }

        function centerCurrentLine(animated) {
            if (!lyricsViewRoot.presentationActive || !lyricsModel.hasLyrics || lyricsModel.currentLine < 0) return
            if (height < 80 || width <= 0) return

            forceLayout()
            var targetY = targetYForCurrentLine()

            scrollAnimation.stop()

            if (animated && Math.abs(targetY - contentY) < height * 2) {
                scrollAnimation.from = contentY
                scrollAnimation.to = targetY
                scrollAnimation.start()
            } else {
                contentY = targetY
            }
        }

        // 窗口展开/折叠时 height 变化，利用此时机定位到当前行
        onHeightChanged: {
            if (height > 200 && lyricsModel.hasLyrics && lyricsModel.currentLine >= 0 && !lyricsViewRoot.userInteracting) {
                centerCurrentLine(false)
            }
        }
        onWidthChanged: if (!lyricsViewRoot.userInteracting) Qt.callLater(lyricsViewRoot.scrollToCurrentLine)

        // 平滑滚动动画
        NumberAnimation {
            id: scrollAnimation
            target: lyricsListView
            property: "contentY"
            duration: lyricsViewRoot.lineTransitionDuration
            easing.type: Easing.InOutCubic
        }

        // 用户开始拖拽/滑动 → 禁止自动滚动
        onMovementStarted: {
            if (dragging || flicking) {
                lyricsViewRoot.userInteracting = true
                scrollAnimation.stop()
                autoScrollResumeTimer.stop()
            }
        }

        // 用户停止拖拽/惯性滚动结束 → 延迟恢复自动滚动
        onMovementEnded: {
            if (lyricsViewRoot.userInteracting) {
                autoScrollResumeTimer.restart()
            }
        }

        // 监听当前行变化，自动滚动居中
        Connections {
            target: lyricsModel
            function onCurrentLineChanged() {
                if (lyricsViewRoot.userInteracting) return
                lyricsListView.centerCurrentLine(true)
            }
        }



        delegate: Item {
            id: lyricDelegate
            objectName: "stageLyricRow"
            width: lyricsListView.width
            readonly property int lyricIndex: model.lineIndex

            property int normalHeight: lyricsListView.baseLineHeight + lyricsListView.lineSpacing
            height: lyricsViewRoot.stagePresentation
                ? Math.ceil(lyricTextContainer.height * lyricsListView.activeRenderScale) + lyricsListView.lineSpacing
                : (isActive ? normalHeight*1.5 : normalHeight)

            Behavior on height {
                enabled: !lyricsViewRoot.stagePresentation
                NumberAnimation {
                    duration: lyricsViewRoot.lineTransitionDuration
                    easing.type: Easing.InOutCubic
                }
            }
            onHeightChanged: {
                if (lyricsViewRoot.stagePresentation && isActive && !lyricsViewRoot.userInteracting)
                    Qt.callLater(lyricsViewRoot.scrollToCurrentLine)
            }

            property bool isActive: (model.lineIndex === lyricsModel.currentLine)
            // 字体只在活跃状态切换时排版一次，连续缩放使用浮点数驱动。
            property real displayedFontPixelSize: isActive
                ? lyricsViewRoot.hightLight_LyricsFontSize : lyricsViewRoot.deepLight_LyricsFontSize
            Behavior on displayedFontPixelSize {
                NumberAnimation {
                    duration: lyricsViewRoot.lineTransitionDuration
                    easing.type: Easing.InOutCubic
                }
            }

            // ── 根据到可视区域中心的距离自动调整透明度 ──
            readonly property real _viewCenterY: lyricsListView.contentY + lyricsListView.height / 2
            readonly property real _delegateCenterY: y + height / 2
            readonly property real _distFromCenter: Math.abs(_delegateCenterY - _viewCenterY)
            readonly property real _halfViewHeight: lyricsListView.height / 2
            // 归一化距离 0(中心)→1(边缘)，夹到 [0,1]；不对其挂 Behavior，避免滚动时每帧重启补间动画。
            readonly property real _normDist: Math.min(_distFromCenter / Math.max(_halfViewHeight, 1), 1.0)
            property real activeProgress: isActive ? 1.0 : 0.0
            Behavior on activeProgress {
                NumberAnimation { duration: lyricsViewRoot.lineTransitionDuration; easing.type: Easing.InOutCubic }
            }
            // 非当前行提亮至 0.48 并随距离平滑渐变到 0.25，当前行平滑过渡至 1.0
            readonly property real _restingOpacity: Math.max(0.25, 0.48 - 0.23 * Math.pow(_normDist, 1.15))
            opacity: lyricsViewRoot.stagePresentation
                ? (_restingOpacity + (1.0 - _restingOpacity) * activeProgress)
                : 1.0 - 0.6 * _normDist

            // 平滑缩放字号（仿灵动胶囊）：焦点值 0(边缘)→1(中心)，距中心越近字越大、越远越小，连续过渡
            readonly property real _focus: 1.0 - _normDist
            scale: lyricsViewRoot.stagePresentation ? 1 : 0.85 + 0.15 * _focus
            transformOrigin: lyricsViewRoot.stagePresentation ? Item.Left : Item.Center

            // 常规与粗体保留固定字重，通过透明度交叉过渡。
            TextMetrics {
                id: lyricInkMetrics
                font: lyricBoldTextLabel.font
                text: model.text
            }
            // 当前行左侧白色圆角竖条指示器：直接与当前行文本垂直居中对齐，绝不漂浮在两行之间。
            Rectangle {
                id: activeIndicator
                objectName: "lyricsActiveIndicator"
                visible: lyricsViewRoot.stagePresentation
                x: 0
                anchors.verticalCenter: lyricScaleBox.verticalCenter
                width: 4
                height: Math.max(24, Math.round(lyricsViewRoot.hightLight_LyricsFontSize * 0.85))
                radius: 2
                color: lyricsViewRoot.hightLight_LyricsColor
                opacity: lyricDelegate.activeProgress
            }
            readonly property bool useEffectPipeline: GraphicsInfo.api !== GraphicsInfo.Software
            property real blurToggleProgress: (lyricsViewRoot.stagePresentation
                && lyricsViewRoot.depthBlurEnabled
                && !lyricDelegate.isActive) ? 1.0 : 0.0
            Behavior on blurToggleProgress {
                NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
            }
            readonly property real depthBlurAmount: blurToggleProgress * Math.min(0.38, 0.14 + _normDist * 0.24)

            // 缩放仅施加在外层容器一次，内部源文本与 MultiEffect 均保持 scale=1，彻底避免双重缩放与锚点偏移。
            Item {
                id: lyricScaleBox
                x: lyricsViewRoot.stagePresentation ? 18 : 0
                width: lyricTextContainer.width
                height: lyricTextContainer.height
                anchors.verticalCenter: parent.verticalCenter
                scale: lyricDelegate.displayedFontPixelSize / Math.max(1, lyricsViewRoot.layoutFontPixelSize)
                transformOrigin: lyricsViewRoot.stagePresentation ? Item.Left : Item.Center

                Item {
                    id: lyricTextContainer
                    objectName: "stageLyricTextContainer"
                    // 按活跃缩放比反算未缩放排版宽度，让歌词铺满整条可视列宽后再换行，不再被提前折行。
                    readonly property real maxLayoutWidth: Math.max(1, (lyricDelegate.width - lyricScaleBox.x) / lyricsListView.activeRenderScale)
                    width: lyricsViewRoot.stagePresentation
                        ? Math.min(maxLayoutWidth, Math.ceil(lyricInkMetrics.advanceWidth) + 4)
                        : lyricDelegate.width
                    height: lyricsViewRoot.stagePresentation
                        // 两种字重可能在同一宽度下换成不同的行数，容器必须包住较高的一层。
                        ? Math.ceil(Math.max(lyricsListView.baseLineHeight, lyricTextLabel.implicitHeight,
                                             lyricBoldTextLabel.implicitHeight)) : lyricsListView.baseLineHeight
                    // 使用 MultiEffect 渲染时必须隐藏源节点，仅显示 MultiEffect 输出，避免原文字与模糊层叠加重影。
                    visible: !lyricDelegate.useEffectPipeline
                    // 固定最高字号的纹理，只动画缩放与混合，切行不重新排版文字。
                    readonly property int renderFontPixelSize: lyricsViewRoot.layoutFontPixelSize
                    property real boldProgress: lyricDelegate.activeProgress
                    property color textColor: (lyricDelegate.isActive || lyricsViewRoot.stagePresentation)
                        ? lyricsViewRoot.hightLight_LyricsColor
                        : lyricsViewRoot.deepLight_LyricsColor
                    Behavior on textColor {
                        ColorAnimation { duration: lyricsViewRoot.lineTransitionDuration; easing.type: Easing.InOutCubic }
                    }
                    Label {
                        id: lyricTextLabel
                        objectName: "stageLyricText"
                        width: parent.width
                        anchors.verticalCenter: parent.verticalCenter
                        text: model.text
                        horizontalAlignment: lyricsViewRoot.stagePresentation ? Text.AlignLeft : Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: lyricTextContainer.textColor
                        font.pixelSize: lyricTextContainer.renderFontPixelSize
                        font.bold: false
                        font.family: (typeof Oran7UiPreferences !== "undefined" ? Oran7UiPreferences.font : Qt.application.font).family
                        wrapMode: lyricsViewRoot.stagePresentation ? Text.Wrap : Text.NoWrap
                        elide: lyricsViewRoot.stagePresentation ? Text.ElideNone : Text.ElideRight
                        opacity: 1 - lyricTextContainer.boldProgress
                    }
                    Label {
                        id: lyricBoldTextLabel
                        objectName: "stageLyricBoldText"
                        width: parent.width
                        anchors.verticalCenter: parent.verticalCenter
                        text: lyricTextLabel.text
                        horizontalAlignment: lyricTextLabel.horizontalAlignment
                        verticalAlignment: Text.AlignVCenter
                        color: lyricTextContainer.textColor
                        font.pixelSize: lyricTextContainer.renderFontPixelSize
                        font.bold: true
                        font.family: lyricTextLabel.font.family
                        wrapMode: lyricTextLabel.wrapMode
                        elide: lyricTextLabel.elide
                        opacity: lyricTextContainer.boldProgress
                    }
                }
                MultiEffect {
                    id: lyricTextEffect
                    anchors.fill: lyricTextContainer
                    source: lyricTextContainer
                    visible: lyricDelegate.useEffectPipeline
                    autoPaddingEnabled: true
                    // blurEnabled 仅随用户开关变化，滚动切行时只平滑插值 blur 数值，避免行内频繁重建 FBO 与着色器。
                    blurEnabled: lyricsViewRoot.stagePresentation && lyricsViewRoot.depthBlurEnabled
                    blurMax: 16
                    blur: lyricDelegate.depthBlurAmount
                    shadowEnabled: !blurEnabled
                    shadowHorizontalOffset: 0
                    shadowVerticalOffset: 2
                    shadowBlur: lyricDelegate.isActive ? 0.45 : 0.3
                    shadowColor: lyricDelegate.isActive ? "#b8000000" : "#88000000"
                }
            }
        }
        }
    }

    // 用户停止交互后，延迟恢复自动滚动
    Timer {
        id: autoScrollResumeTimer
        interval: lyricsViewRoot.autoScrollResumeDelay
        onTriggered: {
            lyricsViewRoot.userInteracting = false
            lyricsListView.centerCurrentLine(true)
        }
    }

    // 连接 Client 信号 - 加载/清空歌词
    Connections {
        target: Client
        function onLyricsAvailable(lrcFilePath) {
            _onlineSearchStatus = 0
            notFoundResetTimer.stop()
            lyricsModel.loadFromFile(lrcFilePath)
            lyricsModel.updateTime(Client.playback.positionMs / 1000)
            Qt.callLater(lyricsViewRoot.scrollToCurrentLine)
        }
        function onLyricsUnavailable() {
            _onlineSearchStatus = 0
            notFoundResetTimer.stop()
            lyricsModel.clearLyrics()
        }
        function onOnlineLyricsSearching() {
            _onlineSearchStatus = 1
            notFoundResetTimer.stop()
            lyricsModel.clearLyrics()
        }
        function onOnlineLyricsNotFound() {
            _onlineSearchStatus = 2
            notFoundResetTimer.start()
        }
        function onPlayProgressUpdated(CurPos, CurTime) {
            if (BasicConfig.globalPlayingFocus === BasicConfig.globalPlayer_MusicPlayerIndex) {
                lyricsModel.updateTime(CurTime)
            }
        }
    }
}
