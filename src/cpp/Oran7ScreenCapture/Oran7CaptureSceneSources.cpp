#include "Oran7CaptureSceneSources.h"
#include "D3d11Videoitem.h"
#include "Oran7DesktopCaptureWorker.h"
#include <QThread>
#include <QQmlEngine>
#include <QPointer>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <algorithm>
#include <type_traits>

Oran7CaptureSceneSources::Oran7CaptureSceneSources(std::function<void(int, const QString&)> reportError)
    : m_reportError(std::move(reportError))
{
    m_reapTimer.setSingleShot(true);
    m_reapTimer.setInterval(10);
    connect(&m_reapTimer, &QTimer::timeout, this, &Oran7CaptureSceneSources::reapSources);
    m_windowRetry.setInterval(1500);
    connect(&m_windowRetry, &QTimer::timeout, this, &Oran7CaptureSceneSources::retryWindows);
}

Oran7CaptureSceneSources::~Oran7CaptureSceneSources() { shutdown(); }

void Oran7CaptureSceneSources::setCompositions(std::vector<Composition> layers)
{
    m_compositions = std::move(layers);
    rebuildScene();
}

int Oran7CaptureSceneSources::addLayer(const QString& device, int outputIndex, int captureFps)
{
    return addSourceLayer(device, outputIndex, std::nullopt, {}, captureFps);
}

QString Oran7CaptureSceneSources::windowSourceKey(const QString& device, int captureFps) const
{
    // 显式值恰好等于全局值时也共用采集；全局变化后再按层保存的偏好重新分组。
    return !captureFps || captureFps == m_fps ? device : device + QChar(0x1f) + QString::number(captureFps);
}

int Oran7CaptureSceneSources::desktopFps(const QString& device, int baseFps) const
{
    int fps = baseFps;
    for (const auto& entry : m_layers)
    {
        const auto& layer = entry.second;
        if (!layer.image && layer.device == device)
            fps = qMax(fps, layer.captureFps ? layer.captureFps : (baseFps ? baseFps : m_fps));
    }
    return fps;
}

int Oran7CaptureSceneSources::primaryDesktopFps(int baseFps) const
{
    return desktopFps(m_primary, baseFps);
}

void Oran7CaptureSceneSources::setPrimaryControl(const std::shared_ptr<Oran7CaptureControl>& control, int baseFps)
{
    m_primaryControl = control;
    m_primaryBaseFps = baseFps;
}

void Oran7CaptureSceneSources::bindPreview(int id, const Layer& layer, Source& source)
{
    const auto& fanout = layer.device == m_primary ? m_primaryPreview : source.preview;
    fanout->setConsumer(id, layer.item->frameSubmitter(), source.isDisplay() ? layerFps(layer) : 0);
}

bool Oran7CaptureSceneSources::hasSourceLayers() const
{
    return std::any_of(m_layers.begin(), m_layers.end(),
                       [](const auto& entry) { return !entry.second.image; });
}

bool Oran7CaptureSceneSources::hasActiveCaptureLayers() const
{
    for (const auto& entry : m_compositions)
    {
        if (entry.second.removed)
            continue;
        if (entry.first == 0)
            return true; // 兼容旧的主显示器层。
        const auto layer = m_layers.find(entry.first);
        if (layer != m_layers.end() && !layer->second.image)
            return true;
    }
    return false;
}

int Oran7CaptureSceneSources::addImageLayer(std::shared_ptr<AVFrame> frame)
{
    if (m_closed)
        return 0;
    const int id = ++m_nextId;
    auto& layer = m_layers[id];
    layer.image = std::make_shared<Oran7SceneFrameMailbox>();
    layer.image->submit(std::move(frame));
    return id;
}

int Oran7CaptureSceneSources::addWindowLayer(Oran7CaptureWindowTarget target)
{
    return target.matches() ? addSourceLayer(QStringLiteral("window:") + target.token(), -1, target) : 0;
}

int Oran7CaptureSceneSources::addSavedWindowLayer(const QVariantMap& source, Oran7CaptureWindowTarget target,
                                                  int captureFps)
{
    const QVariantMap identity{{"name", source.value("name")},
                               {"windowClass", source.value("windowClass")},
                               {"executable", source.value("executable").toString().toCaseFolded()}};
    const auto stable = QJsonDocument::fromVariant(identity).toJson(QJsonDocument::Compact);
    auto key = QStringLiteral("saved-window:") +
               QString::fromLatin1(QCryptographicHash::hash(stable, QCryptographicHash::Sha256).toHex());
    const bool connected = target.matches();
    // 身份去重独立于帧率，避免两个同名应用窗口在更改帧率后被合并成同一个窗口。
    if (connected)
        for (const auto& entry : m_sources)
            if (entry.second.window && entry.second.window->token() == target.token() &&
                entry.second.windowIdentity == identity)
            {
                key = entry.second.device;
                break;
            }
    const auto existing =
        std::find_if(m_sources.begin(), m_sources.end(), [&](const auto& entry) { return entry.second.device == key; });
    if (connected && existing != m_sources.end() && existing->second.window &&
        existing->second.window->token() != target.token())
        key += QStringLiteral(":") + target.token();
    else if (!connected && existing != m_sources.end() && existing->second.window)
        key += QStringLiteral(":waiting");
    return addSourceLayer(key, -1, connected ? std::optional<Oran7CaptureWindowTarget>(target) : std::nullopt, identity,
                          captureFps);
}

int Oran7CaptureSceneSources::addSourceLayer(const QString& device, int outputIndex,
                                             std::optional<Oran7CaptureWindowTarget> window,
                                             const QVariantMap& identity, int captureFps)
{
    if (m_closed || device.isEmpty() || captureFps < 0 || captureFps > 240)
        return 0;
    const int id = ++m_nextId;
    auto& layer = m_layers[id];
    // DXGI 在同一进程只允许打开一份显示器复制会话，按帧率区分仅用于窗口源。
    const auto key = window || !identity.isEmpty() ? windowSourceKey(device, captureFps) : device;
    layer.device = key;
    layer.captureFps = captureFps;
    layer.item = std::make_unique<D3D11VideoItem>();
    QQmlEngine::setObjectOwnership(layer.item.get(), QQmlEngine::CppOwnership);
    auto& source = m_sources[key];
    source.device = device;
    source.captureFps = key == device ? 0 : captureFps;
    source.outputIndex = outputIndex;
    if (!source.thread && (window || !source.window))
        source.window = window;
    source.windowIdentity = identity;
    if (source.failed && !source.thread && (window || identity.isEmpty()))
        source.failed = false;
    bindPreview(id, layer, source);
    reconcileSources();
    return id;
}

bool Oran7CaptureSceneSources::setLayerFrameRate(int id, int captureFps)
{
    const auto found = m_layers.find(id);
    if (m_closed || found == m_layers.end() || found->second.image || captureFps < 0 || captureFps > 240)
        return false;
    auto& layer = found->second;
    const auto old = m_sources.find(layer.device);
    if (old == m_sources.end())
        return false;
    layer.captureFps = captureFps;
    if (old->second.isDisplay())
    {
        bindPreview(id, layer, old->second);
        if (old->second.failed && !old->second.thread)
            old->second.failed = false; // 用户更改参数时允许重新尝试。
        reconcileSources();
        return true;
    }
    const auto key = windowSourceKey(old->second.device, captureFps);
    if (key == layer.device)
        return true;

    auto& source = m_sources[key];
    source.device = old->second.device;
    source.captureFps = key == source.device ? 0 : captureFps;
    source.outputIndex = old->second.outputIndex;
    if (!source.thread)
    {
        source.window = old->second.window;
        source.windowIdentity = old->second.windowIdentity;
        source.failed = false;
    }
    m_primaryPreview->setConsumer(id, {});
    old->second.preview->setConsumer(id, {});
    layer.device = key;
    bindPreview(id, layer, source);
    // 不销毁预览项或重建编辑器，保留原来的几何、选择和最后有效画面。
    reconcileSources();
    return true;
}

void Oran7CaptureSceneSources::removeLayer(int id)
{
    const auto layer = m_layers.find(id);
    if (layer == m_layers.end())
        return;
    m_primaryPreview->setConsumer(id, {});
    if (const auto source = m_sources.find(layer->second.device); source != m_sources.end())
        source->second.preview->setConsumer(id, {});
    m_layers.erase(layer);
    reconcileSources();
}

QObject* Oran7CaptureSceneSources::attachLayer(int id, QQuickItem* host)
{
    const auto found = m_layers.find(id);
    if (m_closed || found == m_layers.end() || !found->second.item || !host)
        return nullptr;
    auto& layer = found->second;
    auto* item = layer.item.get();
    if (item->parentItem() == host)
        return item;
    disconnect(layer.widthChanged);
    disconnect(layer.heightChanged);
    item->setParentItem(host);
    const auto fit = [item, host] {
        const QSizeF size(host->width(), host->height());
        item->setSize(size);
        item->setContentRect(QRectF(QPointF(), size));
    };
    layer.widthChanged = connect(host, &QQuickItem::widthChanged, item, fit);
    layer.heightChanged = connect(host, &QQuickItem::heightChanged, item, fit);
    fit();
    return item;
}

bool Oran7CaptureSceneSources::preparePrimary(const QString& device)
{
    if (device != m_primary)
    {
        m_primary = device;
        for (const auto& entry : m_layers)
        {
            const auto& layer = entry.second;
            if (layer.image)
                continue;
            auto& source = m_sources.at(layer.device);
            const bool primary = layer.device == m_primary;
            if (primary)
                source.preview->setConsumer(entry.first, {});
            else
                m_primaryPreview->setConsumer(entry.first, {});
            bindPreview(entry.first, layer, source);
            layer.item->renderBlackFrame();
        }
        reconcileSources();
    }
    const auto candidate = m_sources.find(device);
    return candidate == m_sources.end() || !candidate->second.thread;
}

void Oran7CaptureSceneSources::start(int fps, bool drawMouse, const std::map<QString, int>& outputs)
{
    m_fps = fps;
    m_drawMouse = drawMouse;
    // 显式帧率与“跟随全局”即使曾经同组，也保留各自的偏好。
    // 先完成全部重分组，再启动会话，避免恢复时短暂以错误帧率启动。
    m_running = false;
    for (auto& entry : m_layers)
        if (!entry.second.image)
            setLayerFrameRate(entry.first, entry.second.captureFps);
    m_running = true;
    for (auto& entry : m_sources)
    {
        auto& source = entry.second;
        source.failed = false;
        if (source.window || !source.windowIdentity.isEmpty())
            continue;
        const auto output = outputs.find(source.device);
        source.outputIndex = output != outputs.end() ? output->second : -1;
        if (source.outputIndex < 0 && entry.first != m_primary)
            reportFailure(entry.first, QStringLiteral("显示器已断开"));
    }
    reconcileSources();
}

void Oran7CaptureSceneSources::stop()
{
    m_running = false;
    m_primaryControl.reset();
    m_windowRetry.stop();
    for (auto& entry : m_sources)
        stopSource(entry.second);
    for (const auto& entry : m_layers)
        if (entry.second.item)
            entry.second.item->renderBlackFrame();
    rebuildScene();
}

void Oran7CaptureSceneSources::shutdown()
{
    if (m_closed)
        return;
    m_closed = true;
    m_reapTimer.stop();
    stop();
    for (auto& entry : m_sources)
        if (entry.second.thread)
            entry.second.thread->wait();
    for (const auto& entry : m_layers)
        m_primaryPreview->setConsumer(entry.first, {});
    m_sources.clear();
    m_layers.clear();
}

void Oran7CaptureSceneSources::rebuildScene()
{
    std::vector<Oran7CaptureScene::Layer> scene;
    for (const auto& entry : m_compositions)
    {
        if (entry.first == 0)
        {
            const int fps = primaryDesktopFps(m_primaryBaseFps) > m_primaryBaseFps ? m_primaryBaseFps : 0;
            scene.push_back({entry.second, {}, true, false, 0, fps});
            continue;
        }
        const auto layer = m_layers.find(entry.first);
        if (layer == m_layers.end())
            continue;
        if (layer->second.image)
        {
            scene.push_back({entry.second, layer->second.image, false, true});
            continue;
        }
        const auto& device = layer->second.device;
        auto& source = m_sources.at(device);
        const bool primary = device == m_primary;
        const int fps = layerFps(layer->second);
        const int sourceFps = !source.isDisplay() ? fps
                              : primary ? primaryDesktopFps(m_primaryBaseFps) : desktopFps(device, 0);
        scene.push_back({entry.second, source.frames, primary, false, entry.first, fps < sourceFps ? fps : 0});
    }
    m_scene->setLayers(std::move(scene));
}

void Oran7CaptureSceneSources::reconcileSources()
{
    if (const auto control = m_primaryControl.lock())
        control->desktopFps.store(primaryDesktopFps(m_primaryBaseFps));
    bool waitingForWindow = false;
    for (auto it = m_sources.begin(); it != m_sources.end();)
    {
        auto& [name, source] = *it;
        const bool used = std::any_of(m_layers.begin(), m_layers.end(), [&](const auto& layer) {
            return layer.second.device == name;
        });
        waitingForWindow |= m_running && used && !source.window && !source.windowIdentity.isEmpty();
        if (m_running && used && name != m_primary && (source.window || source.outputIndex >= 0) && !source.failed)
        {
            if (!source.thread)
                startSource(name, source);
            else if (source.isDisplay() && !source.retiring)
                source.control->desktopFps.store(desktopFps(name, 0));
        }
        else
            stopSource(source);
        if (!used && !source.thread)
            it = m_sources.erase(it);
        else
            ++it;
    }
    if (waitingForWindow && !m_windowRetry.isActive())
        m_windowRetry.start();
    else if (!waitingForWindow)
        m_windowRetry.stop();
    rebuildScene();
}

void Oran7CaptureSceneSources::retryWindows()
{
    const auto windows = oran7CaptureWindows();
    for (auto& entry : m_sources)
    {
        auto& source = entry.second;
        if (source.thread || source.window || source.windowIdentity.isEmpty())
            continue;
        const auto match = oran7FindCaptureWindow(oran7MatchCaptureWindow(source.windowIdentity, windows));
        if (match.window)
        {
            source.window = match;
            source.failed = false;
        }
    }
    reconcileSources();
}

void Oran7CaptureSceneSources::startSource(const QString& name, Source& source)
{
    source.retiring = false;
    source.finishedNotified = false;
    source.frames = std::make_shared<Oran7SceneFrameMailbox>();
    source.thread = std::make_unique<QThread>();
    auto* thread = source.thread.get();
    const QPointer<QThread> generation(thread);
    const auto preview = source.preview;
    const int fps = source.isDisplay() ? desktopFps(name, 0) : (source.captureFps ? source.captureFps : m_fps);
    const auto current = [this, name, generation]() -> Source* {
        const auto it = m_sources.find(name);
        if (!generation || it == m_sources.end() || it->second.thread.get() != generation.data() ||
            it->second.retiring)
            return nullptr;
        return &it->second;
    };
    const auto failed = [this, name, current](const QString& error) {
        if (auto* active = current())
        {
            active->failed = true;
            if (!active->windowIdentity.isEmpty() && active->window &&
                (!active->window->matches() || error == QStringLiteral("采集窗口已关闭")))
            {
                active->window.reset();
                reportFailure(name, QStringLiteral("等待窗口重新打开"));
            }
            else
                reportFailure(name, error);
        }
    };
    const auto connectWorker = [&](auto* worker) {
        using Worker = std::remove_pointer_t<decltype(worker)>;
        source.control = worker->control();
        worker->moveToThread(thread);
        connect(thread, &QThread::started, worker, &Worker::start);
        connect(worker, &Worker::stopped, thread, &QThread::quit, Qt::DirectConnection);
        connect(worker, &Worker::errorOccurred, thread, &QThread::quit, Qt::DirectConnection);
        connect(worker, &Worker::errorOccurred, this, failed, Qt::QueuedConnection);
        connect(worker, &Worker::firstFrameReady, this, [this, name, current] {
            if (!current())
                return;
            for (const auto& entry : m_layers)
                if (entry.second.device == name)
                    m_reportError(entry.first, {});
        });
        connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    };
    if (source.window)
    {
        auto* worker = new Oran7WindowCaptureWorker(*source.window, m_drawMouse, fps, preview, m_scene, source.frames);
        connectWorker(worker);
        connect(worker, &Oran7WindowCaptureWorker::temporarilyUnavailable, this,
                [this, name, current](const QString& message)
                {
                    if (current())
                        reportFailure(name, message);
                });
    }
    else
    {
        auto* worker = new Oran7DesktopCaptureWorker([preview](AVFrame* frame) { preview->submit(frame); },
                                                     source.outputIndex, m_drawMouse, fps);
        worker->setAuxiliaryOutput(m_scene, source.frames);
        connectWorker(worker);
        connect(worker, &Oran7DesktopCaptureWorker::captureInvalidated, this, failed, Qt::QueuedConnection);
    }
    connect(thread, &QThread::finished, this, [this, name, generation] {
        const auto found = m_sources.find(name);
        if (generation && found != m_sources.end() && found->second.thread.get() == generation.data())
        {
            // 同一线程的失败信号先到达 GUI，再允许回收并决定是否启动下一轮。
            found->second.finishedNotified = true;
            reapSources();
        }
    }, Qt::QueuedConnection);
    thread->start();
}

void Oran7CaptureSceneSources::stopSource(Source& source)
{
    source.retiring = true;
    if (source.frames)
        source.frames->close();
    if (source.control)
        source.control->stopRequested.store(true);
    if (source.thread)
        source.thread->quit();
}

void Oran7CaptureSceneSources::reapSources()
{
    if (m_closed)
        return;
    for (auto& entry : m_sources)
    {
        auto& source = entry.second;
        if (!source.thread || !source.finishedNotified)
            continue;
        if (!source.thread->wait(0))
        {
            m_reapTimer.start();
            continue;
        }
        source.thread.reset();
        source.frames.reset();
        source.control.reset();
    }
    reconcileSources();
}

void Oran7CaptureSceneSources::reportFailure(const QString& device, const QString& error)
{
    for (const auto& entry : m_layers)
        if (entry.second.device == device)
        {
            entry.second.item->renderBlackFrame();
            m_reportError(entry.first, error);
        }
}
