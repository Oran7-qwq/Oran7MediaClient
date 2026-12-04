import QtQuick
import QtQuick.Controls
import "../../Components/Oran7GlobalComponents"

StackView {
    id: root

    property string initialStackName: "VideoPlayerStack"
    property var pageInitialProperties: ({})
    property bool renderingActive: true
    property bool viewportTransitionRunning: false
    // 空闲预载的重页面：首次点击直接复用已孵化的实例，不在点击时创建整棵播放列表。
    property var preloadStacks: []
    property int preloadDelay: 1500
    property bool preloadEnabled: true
    readonly property string currentStackName: currentItem?.__stack__ ?? ""

    QtObject {
        id: navigation

        readonly property var sources: ({
            VideoPlayerStack: Qt.resolvedUrl("VideoPlayerStack.qml"),
            ScreenCaptureStack: Qt.resolvedUrl("ScreenCaptureStack.qml"),
            IntegratedMusicStack: Qt.resolvedUrl("Oran7IntegratedMusicStack.qml"),
            MusicTerminalStack: Qt.resolvedUrl("Oran7MusicTerminalStack.qml")
        })
        // 实例由主栈持有，出栈后继续保留页签和控件状态。
        readonly property var pages: Object.create(null)
        property var request: null
        property var pendingIncubator: null
        property string loadingStackName: ""
        property bool navigating: false
        property var preparedPages: Object.create(null)
        property var warmingInputState: null

        function restoreWarmupInput() {
            const state = warmingInputState
            warmingInputState = null
            if (state) state.page.enabled = state.enabled
        }
        function isPrepared(page) {
            return !!page && preparedPages[page.__stack__] === true
                && page.width === root.availableWidth && page.height === root.availableHeight
        }
        function markPrepared(page) {
            if (page && page.__stack__)
                preparedPages[page.__stack__] = true
        }
        function forgetPrepared(page) {
            if (page && page.__stack__)
                delete preparedPages[page.__stack__]
        }

        function sizePage(page) {
            if (!page) return
            page.width = root.availableWidth
            page.height = root.availableHeight
        }
        function updatePageGeometry() {
            if (!root.viewportTransitionRunning) {
                // 动画收尾统一补齐缓存页尺寸，已经预热过的页面可直接返回。
                for (const page of Object.values(pages)) sizePage(page)
                return
            }
            // 动画中只有当前页和正在预热的页需要逐帧更新布局。
            sizePage(root.currentItem)
            sizePage(pageWarmup?.target)
        }

        // 页面已按真实尺寸布局并隐藏绘制时，只预热材质；后续点击不再重复首帧编译。
        function warmPage(page) {
            sizePage(page)
            if (!warmingInputState) {
                warmingInputState = {page: page, enabled: page.enabled}
                page.enabled = false
            }
            page.visible = true
            pageWarmup.prepare(page)
        }

        function loadPage(stackName, preload = false) {
            loadingStackName = stackName
            const component = Qt.createComponent(sources[stackName], Component.Asynchronous, root)

            function complete(page, error) {
                pendingIncubator = null
                loadingStackName = ""
                if (page && page.__stack__ === stackName) {
                    pages[stackName] = page
                    // 预载只在没有新的导航请求时预热；有请求时交给 processRequest 决定目标。
                    if (preload && !request && !pageWarmup.warming && page !== root.currentItem)
                        warmPage(page)
                } else {
                    console.warn("无法创建主栈页面", stackName, error)
                    if (page)
                        page.destroy()
                    if (request?.stackName === stackName)
                        request = null
                }
                component.destroy()
                Qt.callLater(processRequest)
            }

            function beginIncubation() {
                if (component.status === Component.Loading)
                    return
                component.statusChanged.disconnect(beginIncubation)
                if (component.status !== Component.Ready) {
                    complete(null, component.errorString())
                    return
                }
                const properties = Object.assign({}, root.pageInitialProperties[stackName], {visible: false})
                const incubator = component.incubateObject(root, properties)
                if (!incubator) {
                    complete(null, component.errorString())
                    return
                }
                pendingIncubator = incubator
                function finishIncubation(status) {
                    if (status === Component.Loading)
                        return
                    incubator.onStatusChanged = null
                    complete(incubator.object, component.errorString())
                }
                incubator.onStatusChanged = finishIncubation
                finishIncubation(incubator.status)
            }
            component.statusChanged.connect(beginIncubation)
            beginIncubation()
        }

        function preloadStack(stackName) {
            if (!root.renderingActive || !Object.prototype.hasOwnProperty.call(sources, stackName))
                return false
            const page = pages[stackName]
            if (page) {
                if (page !== root.currentItem && !isPrepared(page) && !pageWarmup.warming
                        && !request && !navigating && !root.busy)
                    warmPage(page)
                return true
            }
            if (loadingStackName)
                return loadingStackName === stackName
            if (request || navigating || root.busy)
                return false
            loadPage(stackName, true)
            return true
        }

        function processRequest() {
            if (!request || navigating || root.busy || !root.renderingActive)
                return null
            const next = request
            const page = pages[next.stackName]
            if (pageWarmup.warming && pageWarmup.target !== page) {
                const old = pageWarmup.target
                pageWarmup.cancel()
                restoreWarmupInput()
                if (old && old !== root.currentItem) old.visible = false
            }
            if (!page) {
                if (!loadingStackName)
                    loadPage(next.stackName)
                return null
            }

            if (root.currentItem && root.currentItem !== page
                    && (!isPrepared(page) || page.presentationReady === false)) {
                forgetPrepared(page)
                if (!pageWarmup.warming)
                    warmPage(page)
                return null
            }

            const wasPrepared = isPrepared(page)
            request = null
            navigating = true
            try {
                if (root.currentItem !== page) {
                    sizePage(page)
                    if (wasPrepared && !page.visible)
                        page.visible = true
                    if (root.find(item => item === page, StackView.DontLoad))
                        root.pop(page, StackView.Immediate)
                    else
                        root.push(page, StackView.Immediate)
                }
                if (root.currentItem === page && !request && next.onActivated)
                    next.onActivated(page)
                return root.currentItem === page ? page : null
            } finally {
                navigating = false
                if (request)
                    Qt.callLater(processRequest)
            }
        }
    }

    Oran7PageWarmup {
        id: pageWarmup
        parent: root
        onReady: page => {
            navigation.restoreWarmupInput()
            navigation.markPrepared(page)
            // 预载预热完成后先隐藏页面，真正导航时直接 push，不再重复编译和布局。
            if (navigation.request?.stackName !== page.__stack__ && page !== root.currentItem)
                page.visible = false
            navigation.processRequest()
        }
    }
    onRenderingActiveChanged: {
        if (renderingActive) {
            Qt.callLater(navigation.processRequest)
            schedulePreload()
        } else {
            preloadTimer.stop()
            navigation.preparedPages = Object.create(null)
            if (pageWarmup.warming) {
                const page = pageWarmup.target
                pageWarmup.cancel()
                navigation.restoreWarmupInput()
                if (page && page !== currentItem) page.visible = false
            }
        }
    }

    function schedulePreload() {
        if (!preloadTimer)
            return
        if (!preloadEnabled || !preloadStacks || preloadStacks.length === 0 || !renderingActive) {
            preloadTimer.stop()
            return
        }
        preloadTimer.restart()
    }
    function preloadIdleStacks() {
        if (!preloadEnabled || !renderingActive || busy || navigation.request
                || navigation.loadingStackName || navigation.navigating || !currentItem
                || currentItem.width <= 0 || currentItem.height <= 0) {
            if (renderingActive && currentItem)
                preloadTimer.restart()
            return
        }
        for (const stackName of preloadStacks) {
            if (!Object.prototype.hasOwnProperty.call(navigation.sources, stackName)
                    || stackName === currentStackName)
                continue
            const page = navigation.pages[stackName]
            if (page && navigation.isPrepared(page))
                continue
            if (navigation.preloadStack(stackName)) {
                // 逐个预载：一个完成后再处理下一个，避免同时孵化两棵重页面。
                preloadTimer.restart()
                return
            }
        }
    }
    Timer {
        id: preloadTimer
        interval: root.preloadDelay
        repeat: false
        onTriggered: root.preloadIdleStacks()
    }
    onPreloadStacksChanged: schedulePreload()
    onAvailableWidthChanged: navigation?.updatePageGeometry()
    onAvailableHeightChanged: navigation?.updatePageGeometry()
    onViewportTransitionRunningChanged: if (!viewportTransitionRunning) navigation?.updatePageGeometry()
    onCurrentItemChanged: {
        navigation.sizePage(currentItem)
        schedulePreload()
    }

    function navigateTo(stackName, onActivated) {
        if (!Object.prototype.hasOwnProperty.call(navigation.sources, stackName))
            return null
        // 加载期间保留旧页。只提交最新请求，过期的页面完成后只进入缓存。
        const previous = navigation.request
        navigation.request = {stackName: stackName,
            onActivated: onActivated ?? (previous?.stackName === stackName ? previous.onActivated : null)}
        return navigation.processRequest()
    }
    function preloadStack(stackName) {
        return navigation.preloadStack(stackName)
    }

    onBusyChanged: if (!busy) Qt.callLater(navigation.processRequest)

    function goBack() {
        const previous = depth > 1 ? get(depth - 2, StackView.DontLoad) : null
        return previous ? navigateTo(previous.__stack__) : null
    }

    Component.onCompleted: {
        if (initialStackName)
            navigateTo(initialStackName)
    }

    background: Item {}
}
