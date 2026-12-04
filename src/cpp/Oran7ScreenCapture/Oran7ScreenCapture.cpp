#include "Oran7ScreenCapture.h"
#include "Oran7DesktopCaptureWorker.h"
#include "Oran7CaptureSceneSources.h"
#include "Oran7CaptureSceneStore.h"
#include "D3d11DeviceProvider.h"
#include "Oran7AppConfigManager.h"
#include "Oran7RecordingBackend.h"
#include "Oran7AudioCaptureBackend.h"
#include <QMetaEnum>
#include <QQmlEngine>
#include <algorithm>
#include <cmath>
#include <QHash>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonValue>
#include <QUrl>
#include <cstring>
#include <set>

#include <dxgi.h>
#include <libavutil/log.h>

namespace
{
QString ffErrStr(int err)
{
    char buf[256];
    av_strerror(err, buf, sizeof(buf));
    return QString::fromUtf8(buf);
}

std::optional<Oran7CaptureComposition> captureComposition(bool enabled, bool fit, const QRectF& geometry, double scale,
                                                          const QRectF& crop, int quarterTurns, bool mirrored, bool removed)
{
    const auto valid = [](const QRectF& rect) {
        return std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) &&
               std::isfinite(rect.height()) && !rect.isEmpty();
    };
    if (!valid(geometry) || !valid(crop) || !std::isfinite(scale) || scale <= 0 || quarterTurns < 0 || quarterTurns > 3)
        return std::nullopt;
    const QRectF clippedCrop = crop.intersected(QRectF(0, 0, 1, 1));
    if (clippedCrop.width() < 0.001 || clippedCrop.height() < 0.001)
        return std::nullopt;
    return Oran7CaptureComposition{enabled, fit, std::clamp(geometry.x(), -4.0, 5.0), std::clamp(geometry.y(), -4.0, 5.0),
        std::min(geometry.width(), 8.0), std::min(geometry.height(), 8.0), std::min(scale, 8.0),
        clippedCrop, quarterTurns, mirrored, removed};
}
} // namespace

// ================= Controller (lives in main/GUI thread) =================
Oran7ScreenCaptureController::Oran7ScreenCaptureController(QObject* parent)
    : QObject(parent),
      m_sceneSources(std::make_unique<Oran7CaptureSceneSources>([this](int id, const QString& message) {
          emit sceneLayerError(id, message);
      })),
      m_live(std::make_unique<Oran7LiveSession>()), m_recording(std::make_unique<Oran7RecordingSession>())
{
    av_log_set_level(AV_LOG_INFO);
    const auto audio = Oran7AppConfigManager::ins().snapshot().live;
    m_audioCaptureControl->set({audio.audioEnabled,audio.microphoneEnabled,audio.systemVolume,audio.microphoneVolume});
    connect(m_audioCapture.get(),&Oran7RecordingSession::changed,this,[this] {
        if (m_audioCapture->state()==Oran7RecordingSession::Oran7RecordingState::Error && m_runningAudioCaptureFeed==m_audioCaptureFeed)
            m_audioCaptureFailed=true;
        updateAudioMeterPolling();scheduleAudioCapture();
    });
    connect(this,&Oran7ScreenCaptureController::recordingStateChanged,this,&Oran7ScreenCaptureController::scheduleAudioCapture);
    connect(this,&Oran7ScreenCaptureController::liveChanged,this,&Oran7ScreenCaptureController::scheduleAudioCapture);
    m_audioMeterTimer.setInterval(50);
    connect(&m_audioMeterTimer,&QTimer::timeout,this,&Oran7ScreenCaptureController::pollAudioLevels);
    connect(this,&Oran7ScreenCaptureController::recordingStateChanged,this,&Oran7ScreenCaptureController::updateAudioMeterPolling);
    connect(this,&Oran7ScreenCaptureController::liveChanged,this,&Oran7ScreenCaptureController::updateAudioMeterPolling);
    m_recoveryTimer.setSingleShot(true);
    m_recoveryTimer.setInterval(300);
    m_recoveryTimer.setParent(this);
    m_recoveryTimer.setObjectName(QStringLiteral("captureRecoveryDelay"));
    connect(&m_recoveryTimer, &QTimer::timeout, this,
            [this]
            {
                m_retryDelay = false;
                schedulePreview();
            });
    m_reapTimer.setSingleShot(true);
    m_reapTimer.setInterval(10);
    connect(&m_reapTimer, &QTimer::timeout, this, &Oran7ScreenCaptureController::reapWorker);
    m_startTimer.setParent(this);
    m_startTimer.setObjectName(QStringLiteral("captureFirstFrameTimeout"));
    m_startTimer.setSingleShot(true);
    m_startTimer.setInterval(5000);
    connect(&m_startTimer, &QTimer::timeout, this,
            [this]
            {
                if (!m_previewRequested || m_previewState != Oran7PreviewState::Starting)
                    return;
                const auto reason = QStringLiteral("抓屏预览等待首帧超时");
                if (m_pendingCapture)
                    rollbackCaptureSettings(reason);
                else
                    recoverCapture(reason);
            });
    QQmlEngine::setObjectOwnership(m_live.get(), QQmlEngine::CppOwnership);
    connect(m_live.get(), &Oran7LiveSession::changed, this, [this] {
        emit liveChanged(); if(!liveBusy()) schedulePreview();
    });
    connect(m_recording.get(), &Oran7RecordingSession::changed, this,
            [this]
            {
                emit recordingStateChanged();
                if (!recordingBusy())
                    schedulePreview();
            });
    connect(m_recording.get(), &Oran7RecordingSession::started, this,
            [this](const QVariantMap& details)
            {
                m_recordingOutputPath = details.value("outputPath").toString();
                const auto options = Oran7AppConfigManager::ins().snapshot().recording;
                if (options.mode == 1 && !options.signalingUrl.isEmpty())
                {
                    m_signaling = std::make_unique<Oran7SignalingClient>();
                    m_signaling->start(options.signalingUrl.toStdString(), options.signalingUser.toStdString(),
                                       options.roomId.toStdString(), options.signalingPassword.toStdString());
                    m_signaling->notifyStreamPublished(details.value("streamId").toString().toStdString());
                }
                emit recordingStateChanged();
                emit recordingStarted();
            });
    connect(m_recording.get(), &Oran7RecordingSession::finished, this,
            [this](bool ok, const QString& error)
            {
                if (m_signaling)
                    m_signaling->stop();
                if (!ok)
                    emit errorOccurred(error);
                emit recordingStopped();
            });

#ifdef _WIN32
    auto* p = D3D11DeviceProvider::instance();

    connect(p, &D3D11DeviceProvider::deviceReady, this, &Oran7ScreenCaptureController::onProviderReady,
            Qt::UniqueConnection);

    connect(p, &D3D11DeviceProvider::deviceLost, this, &Oran7ScreenCaptureController::onProviderLost,
            Qt::UniqueConnection);
#endif
}

Oran7ScreenCaptureController::~Oran7ScreenCaptureController()
{
    shutdown();
}

void Oran7ScreenCaptureController::setVideoItem(QObject* item)
{
    auto* video = qobject_cast<D3D11VideoItem*>(item);
    if (!video || m_shuttingDown)
        return;
    if (m_item == video)
        return;
    stop();
    QObject::disconnect(m_itemDestroyed);
    m_item = video;
    m_itemDestroyed = connect(video, &QObject::destroyed, this,
                              [this]
                              {
                                  if (!m_shuttingDown && (m_previewRequested || m_thread))
                                      failCapture(QStringLiteral("预览渲染项已释放"));
                              });
    video->setDebugLog(m_debugLog);
}
QString Oran7ScreenCaptureController::previewStateName() const
{
    return QString::fromLatin1(QMetaEnum::fromType<Oran7PreviewState>().valueToKey(int(m_previewState)));
}
bool Oran7ScreenCaptureController::previewBusy() const
{
    return m_previewState == Oran7PreviewState::Starting || m_previewState == Oran7PreviewState::Stopping ||
           m_previewState == Oran7PreviewState::Recovering;
}
void Oran7ScreenCaptureController::setPreviewState(Oran7PreviewState state)
{
    if (m_previewState == state)
        return;
    m_previewState = state;
    emit previewStateChanged();
}
bool Oran7ScreenCaptureController::start()
{
    if (m_shuttingDown || !m_item)
        return false;
    if (m_previewRequested)
        return true;
    m_previewRequested = true;
    m_previewError.clear();
    m_recoveryAttempts = 0;
    setPreviewState(m_thread ? Oran7PreviewState::Stopping : Oran7PreviewState::Starting);
    schedulePreview();
    return true;
}
bool Oran7ScreenCaptureController::restartPreview()
{
    if (m_shuttingDown || !m_item || recordingBusy() || liveBusy())
        return false;
    m_previewRequested = true;
    m_previewError.clear();
    m_recoveryAttempts = 0;
    m_recoveryTimer.stop();
    m_retryDelay = false;
    teardownWorker();
    setPreviewState(m_thread ? Oran7PreviewState::Stopping : Oran7PreviewState::Starting);
    schedulePreview();
    return true;
}
void Oran7ScreenCaptureController::stop()
{
    if (m_shuttingDown)
        return;
    m_previewRequested = false;
    m_previewError.clear();
    m_restoreTarget.reset();
    m_recoveryTimer.stop();
    m_retryDelay = false;
    m_recoveryAttempts = 0;
    stopRecording();
    stopLive();
    teardownWorker();
    cancelPending(QStringLiteral("预览已停止，参数应用已取消"));
    schedulePreview();
}
void Oran7ScreenCaptureController::shutdown()
{
    if (m_shuttingDown || m_flushingShutdownSettings)
        return;
    m_flushingShutdownSettings = true;
    emit settingsFlushRequested(); // 配置接口此时仍可用；先落盘，再冻结/停止输出。
    m_shuttingDown = true;
    cancelPendingOutputs();
    updateAudioMeterPolling();
    m_reapTimer.stop();
    m_previewRequested = false;
    m_recoveryTimer.stop();
    m_startTimer.stop();
    cancelPending(QStringLiteral("录屏服务已关闭"));
    // 必须先取消两路，再等待任何一路。网络收尾不能延迟文件的停止时刻。
    // 输出完成前保留源：文件仍需领取混音等待区中的尾段并写完容器。
    m_recording->stop();
    m_live->stop();
    m_live->shutdown();
    m_recording->shutdown();
    if (m_signaling)
        m_signaling->stop();
    m_audioCapture->shutdown();
    teardownWorker();
    // 唯一允许等待的入口：退出时必须保证设备/渲染依赖覆盖所有 worker。
    if (m_thread)
    {
        m_thread->wait();
        m_thread.reset();
    }
    m_control.reset();
    m_feed.reset();
    m_sceneSources->shutdown();
    if (m_item)
        m_item->renderBlackFrame();
    setPreviewState(Oran7PreviewState::Idle);
}

/**
 * @brief 枚举抓屏源（显示器）
 *
 * @note 必须从「抓屏 D3D11 设备所属 adapter」枚举：ddagrab 的 output_idx 就是它内部
 *       那次 EnumOutputs(i) 的 i。用 QScreen / EnumAdapters 自己另起一套坐标系，
 *       在多显卡机器上会和 ddagrab 实际看到的输出对不上。
 * @note 默认 D3D11 硬件设备使用 DXGI 第0个 adapter。直接枚举同一 adapter，
 *       不为显示器列表临时创建 D3D11 设备/FFmpeg 硬件上下文。
 */
// 以 GDI 设备名关联 Windows 显示路径与 DXGI 输出，不能按两套枚举的顺序对齐。
static QHash<QString, QPair<QString, QString>> captureMonitorNames()
{
    QHash<QString, QPair<QString, QString>> names;
#ifdef _WIN32
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
            break;
        QVector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        QVector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const LONG result =
            QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        if (result == ERROR_INSUFFICIENT_BUFFER)
            continue; // 查询期间插拔显示器，重新获取容量。
        if (result != ERROR_SUCCESS)
            break;
        for (UINT32 i = 0; i < pathCount; ++i)
        {
            const auto& path = paths[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            source.header.size = sizeof(source);
            source.header.adapterId = path.sourceInfo.adapterId;
            source.header.id = path.sourceInfo.id;
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            target.header.size = sizeof(target);
            target.header.adapterId = path.targetInfo.adapterId;
            target.header.id = path.targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
                DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS)
                continue;
            const QString name = QString::fromWCharArray(target.monitorFriendlyDeviceName).trimmed();
            const QString key = QString::fromWCharArray(source.viewGdiDeviceName).toUpper();
            // 镜像模式下一个采集源可能连接多个物理显示器，保留各个名称。
            auto& entry = names[key];
            auto list = entry.first.split(QStringLiteral(" / "), Qt::SkipEmptyParts);
            if (!name.isEmpty() && !list.contains(name))
                list.push_back(name);
            entry.first = list.join(QStringLiteral(" / "));
            if (entry.second.isEmpty())
                entry.second = QString::fromWCharArray(target.monitorDevicePath);
        }
        break;
    }
#endif
    return names;
}

static QVector<CaptureOutputInfo> enumerateCaptureOutputs(QString* err = nullptr)
{
    QVector<CaptureOutputInfo> list;
#ifdef _WIN32
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters(0, &adapter)))
    {
        if (err)
            *err = "query IDXGIAdapter failed";
        return list;
    }

    DXGI_ADAPTER_DESC adesc{};
    const QString adapterName =
        SUCCEEDED(adapter->GetDesc(&adesc)) ? QString::fromWCharArray(adesc.Description) : QString();

    const auto monitorNames = captureMonitorNames();
    for (UINT i = 0; i < 16; ++i)
    {
        ComPtr<IDXGIOutput> out;
        if (FAILED(adapter->EnumOutputs(i, &out)))
            break; // 序号不连续即到末尾

        DXGI_OUTPUT_DESC odesc{};
        if (FAILED(out->GetDesc(&odesc)))
            continue;

        CaptureOutputInfo info;
        info.outputIndex = static_cast<int>(i); // 原始序号原样透传，不做任何压缩
        info.attached = odesc.AttachedToDesktop;
        info.deviceName = QString::fromWCharArray(odesc.DeviceName);
        const auto monitor = monitorNames.value(info.deviceName.toUpper());
        info.monitorName = monitor.first;
        info.monitorPath = monitor.second;
        info.adapterName = adapterName;
        const RECT& r = odesc.DesktopCoordinates;
        info.width = r.right - r.left;
        info.height = r.bottom - r.top;
        info.primary = (r.left == 0 && r.top == 0);
        list.push_back(info);
    }

#else
    if (err)
        *err = "screen capture is Windows only";
#endif
    return list;
}

QVariantList Oran7ScreenCaptureController::monitors() const
{
    QVariantList out;
    QString err;
    const auto list = enumerateCaptureOutputs(&err);
    if (!err.isEmpty())
        WARNING_LOG << "[CaptureDiag] enumerateCaptureOutputs: " << err;

    for (const auto& m : list)
    {
        QVariantMap item;
        item["outputIndex"] = m.outputIndex;
        item["attached"] = m.attached;
        item["primary"] = m.primary;
        item["width"] = m.width;
        item["height"] = m.height;
        item["deviceName"] = m.deviceName;
        item["monitorName"] = m.monitorName;
        item["monitorPath"] = m.monitorPath;
        item["adapterName"] = m.adapterName;
        out.push_back(item);
    }
    return out;
}

QVariantMap Oran7ScreenCaptureController::captureSettings() const
{
    return {{"outputIndex", m_capSettings.outputIndex},
            {"fps", m_capSettings.fps},
            {"drawMouse", m_capSettings.drawMouse},
            {"debugLog", m_debugLog}};
}
bool Oran7ScreenCaptureController::recordingBusy() const
{
    return m_recordingStartPending || m_recording->busy();
}
void Oran7ScreenCaptureController::setDebugLog(bool on)
{
    m_debugLog = on;
    if (m_control)
        m_control->debugLog.store(on);
    if (m_item)
        m_item->setDebugLog(on);
}
Oran7ScreenCaptureController::Oran7CaptureTarget Oran7ScreenCaptureController::committedTarget() const
{
    return {m_capSettings, m_captureDeviceName, m_debugLog};
}
void Oran7ScreenCaptureController::loadCaptureSettings()
{
    if (m_shuttingDown || m_thread || m_pendingCapture)
        return;
    const auto saved = Oran7AppConfigManager::ins().snapshot().capture;
    m_capSettings = {saved.outputIndex, saved.fps, saved.drawMouse};
    m_captureDeviceName.clear();
    m_lastUsableTarget.reset();
    setDebugLog(saved.debugLog);
    emit captureSettingsChanged();
}
bool Oran7ScreenCaptureController::refreshCaptureSource(Oran7CaptureTarget& target)
{
    QVariantMap selected, fallback;
    for (const auto& value : monitors())
    {
        const auto output = value.toMap();
        if (!output.value("attached").toBool())
            continue;
        if (fallback.isEmpty())
            fallback = output;
        const bool matches = target.deviceName.isEmpty()
                                 ? output.value("outputIndex").toInt() == target.settings.outputIndex
                                 : output.value("deviceName").toString() == target.deviceName;
        if (matches)
            selected = output;
    }
    if (selected.isEmpty())
        selected = fallback;
    if (selected.isEmpty())
        return false;
    target.settings.outputIndex = selected.value("outputIndex").toInt();
    target.deviceName = selected.value("deviceName").toString();
    return true;
}
bool Oran7ScreenCaptureController::saveCaptureSettings(const Oran7CaptureTarget& target, QString* error)
{
    auto& config = Oran7AppConfigManager::ins();
    auto current = config.snapshot();
    const auto previous = current.capture;
    const auto& s = target.settings;
    const bool changed = previous.outputIndex != s.outputIndex || previous.fps != s.fps ||
                         previous.drawMouse != s.drawMouse || previous.debugLog != target.debugLog;
    if (changed)
    {
        if (!config.isWritable())
        {
            *error = config.lastError();
            return false;
        }
        current.capture = {s.outputIndex, s.fps, s.drawMouse, target.debugLog};
        config.updateConfig(current);
        if (!config.saveConfig())
        {
            *error = config.lastError();
            // 仅恢复自己的分组；不写回异步操作开始前的整份快照。
            auto latest = config.snapshot();
            latest.capture = previous;
            config.updateConfig(latest);
            return false;
        }
    }
    m_capSettings = s;
    m_captureDeviceName = target.deviceName;
    setDebugLog(target.debugLog);
    return true;
}
QVariantMap Oran7ScreenCaptureController::applyCaptureSettings(int outputIndex, int fps, bool drawMouse, bool debugLog)
{
    const auto rejected = [](const QString& message) {
        return QVariantMap{{"ok", false}, {"pending", false}, {"msg", message}};
    };
    if (m_shuttingDown)
        return rejected(QStringLiteral("录屏服务已关闭"));
    if (recordingBusy() || liveBusy())
        return rejected(QStringLiteral("录制中不可修改抓屏参数，请先停止录制"));
    auto& config = Oran7AppConfigManager::ins();
    if (!config.isWritable())
        return rejected(config.lastError());
    fps = qBound(kCaptureFpsMin, fps, kCaptureFpsMax);
    if (fps < config.snapshot().recording.fps)
        return rejected(QStringLiteral("采集帧率不能低于已保存的录制帧率，请先降低并保存录制帧率"));
    Oran7CaptureTarget target{{outputIndex, fps, drawMouse}, {}, debugLog};
    for (const auto& value : monitors())
    {
        const auto output = value.toMap();
        if (output.value("outputIndex").toInt() == outputIndex && output.value("attached").toBool())
        {
            target.deviceName = output.value("deviceName").toString();
            break;
        }
    }
    if (target.deviceName.isEmpty())
        return rejected(QStringLiteral("抓屏源已断开或不可用，请刷新显示器列表后重新选择"));
    const quint64 id = ++m_requestCounter;
    const bool unchanged = m_capSettings.outputIndex == outputIndex && m_capSettings.fps == fps &&
                           m_capSettings.drawMouse == drawMouse && m_captureDeviceName == target.deviceName;
    if (captureFreeScene() || !m_item || (unchanged && m_previewState == Oran7PreviewState::Running && !m_pendingCapture))
    {
        QString error;
        if (!saveCaptureSettings(target, &error))
            return rejected(error);
        if (captureFreeScene())
        {
            // 空场景或纯图片预览只保存下次采集的参数，不能为验证首帧而创建设备。
            // 旧会话可能仍在异步退出；作废旧通知，避免它覆盖刚保存的设置。
            m_restoreTarget.reset();
            m_lastUsableTarget.reset();
            m_previewError.clear();
            m_recoveryAttempts = 0;
            m_recoveryTimer.stop();
            m_retryDelay = false;
            teardownWorker();
            schedulePreview();
        }
        else if (m_previewState == Oran7PreviewState::Running)
            m_lastUsableTarget = target; // 热更新日志参数也属于最新已提交配置。
        cancelPending(QStringLiteral("参数已被较新的设置替代"), true);
        emit captureSettingsChanged();
        return {{"ok", true}, {"pending", false}, {"requestId", id}, {"msg", QStringLiteral("抓屏参数已保存")}};
    }
    const auto previous = m_pendingCapture;
    m_pendingCapture = Oran7CaptureRequest{id, target};
    m_restoreTarget.reset();
    m_previewRequested = true;
    m_previewError.clear();
    m_recoveryAttempts = 0;
    m_recoveryTimer.stop();
    m_retryDelay = false;
    teardownWorker();
    setPreviewState(m_thread ? Oran7PreviewState::Stopping : Oran7PreviewState::Starting);
    if (previous)
        finishRequest(previous->id, false, QStringLiteral("参数已被较新的设置替代"), true);
    schedulePreview();
    return {{"ok", true}, {"pending", true}, {"requestId", id}, {"msg", QStringLiteral("正在应用…")}};
}
void Oran7ScreenCaptureController::finishRequest(quint64 id, bool ok, const QString& message, bool superseded)
{
    emit captureRequestFinished({{"requestId", id}, {"ok", ok}, {"msg", message}, {"superseded", superseded}});
    // 兼容旧的单请求消费者；被替代请求只走带编号的终态，不结束新请求的等待。
    if (!superseded && id == m_requestCounter)
        emit captureApplyFinished(ok, message);
}
void Oran7ScreenCaptureController::cancelPending(const QString& message, bool superseded)
{
    const auto request = m_pendingCapture;
    m_pendingCapture.reset();
    if (request)
        finishRequest(request->id, false, message, superseded);
}
void Oran7ScreenCaptureController::rollbackCaptureSettings(const QString& reason)
{
    const auto request = m_pendingCapture;
    m_pendingCapture.reset();
    m_previewError = reason;
    m_restoreTarget = m_lastUsableTarget.value_or(committedTarget());
    if (m_restoreTarget->settings.fps < Oran7AppConfigManager::ins().snapshot().recording.fps)
        m_restoreTarget = committedTarget(); // 不能恢复到低于当前录制上限的历史采集值。
    m_recoveryAttempts = 0;
    m_retryDelay = false;
    m_recoveryTimer.stop();
    teardownWorker();
    schedulePreview();
    if (request)
        finishRequest(request->id, false, QStringLiteral("参数应用失败，正在恢复上次设置"));
    emit errorOccurred(reason);
}
void Oran7ScreenCaptureController::failCapture(const QString& reason)
{
    cancelPendingOutputs();
    m_previewRequested = false;
    m_restoreTarget.reset();
    m_previewError = reason;
    m_retryDelay = false;
    m_recoveryTimer.stop();
    teardownWorker();
    cancelPending(reason);
    emit previewStateChanged();
    emit errorOccurred(reason);
    schedulePreview();
}
void Oran7ScreenCaptureController::recoverCapture(const QString& reason)
{
    if (!m_previewRequested || m_shuttingDown)
        return;
    m_previewError = reason;
    emit previewStateChanged();
    if (m_recording->busy())
    {
        stopRecording();
        emit errorOccurred(QStringLiteral("显示模式变化，已停止录制并保存已有内容，正在恢复预览"));
    }
    if (m_live->busy())
    {
        stopLive();
        emit errorOccurred(QStringLiteral("采集画面发生变化，直播已停止，请重新开始推流"));
    }
    teardownWorker();
    if (++m_recoveryAttempts > 8)
    {
        if (m_pendingCapture)
            rollbackCaptureSettings(reason);
        else
            failCapture(QStringLiteral("抓屏预览恢复失败，请重新开启预览：") + reason);
        return;
    }
    m_retryDelay = true;
    schedulePreview();
}
void Oran7ScreenCaptureController::onProviderReady()
{
    ComPtr<ID3D11Device> device;
    device.Attach(D3D11DeviceProvider::instance()->acquireDevice());
    if (!device)
        return;
    const bool changed = m_d3dqtDev && m_d3dqtDev.Get() != device.Get();
    m_d3dqtDev = std::move(device);
    if (changed && m_previewRequested)
        recoverCapture(QStringLiteral("预览宿主设备已变化"));
}
void Oran7ScreenCaptureController::onProviderLost()
{
    m_d3dqtDev.Reset();
    if (m_previewRequested)
        recoverCapture(QStringLiteral("预览宿主设备已丢失"));
}
void Oran7ScreenCaptureController::setD3D11Device(ID3D11Device* device)
{
    m_d3dqtDev = device;
}

bool Oran7ScreenCaptureController::startRecording()
{
    if (m_shuttingDown || recordingBusy() || m_pendingCapture || (previewBusy() && !captureFreeScene()))
        return false;
    const auto snapshot = Oran7AppConfigManager::ins().snapshot();
    auto options = snapshot.recording;
    if (liveBusy() && options.mode!=0) return false;
    if (options.fps > m_capSettings.fps)
    {
        emit errorOccurred(QStringLiteral("录制帧率不能超过采集帧率，请先应用更高的采集帧率或降低录制帧率"));
        return false;
    }
    if (m_previewState != Oran7PreviewState::Running || !m_feed)
    {
        if (!captureFreeScene() || !m_previewRequested || !m_item)
            return false;
        // 空画布/图片预览不占采集设备；输出请求按需唤醒合成时钟，首帧后创建编码器。
        m_recordingStartPending = true;
        emit recordingStateChanged();
        schedulePreview();
        return true;
    }
    if (options.mode == 0) {
        options.audioEnabled = snapshot.live.audioEnabled;
        m_recordingAudioControl = m_audioCaptureControl;

    }
    const auto audioSource = options.mode==0 ? prepareAudioCapture() : nullptr;
    const auto feed = m_feed;
    m_recordingOutputPath.clear();
    return m_recording->start(
        [options, feed, audioControl = m_recordingAudioControl, audioSource](const std::atomic_bool& cancelled, const Oran7RecordingCallbacks& callbacks)
        { return Oran7RecordingBackend::run(options, feed, cancelled, callbacks, audioControl, audioSource); });
}
void Oran7ScreenCaptureController::stopRecording()
{
    if (m_recordingStartPending)
    {
        m_recordingStartPending = false;
        emit recordingStateChanged();
        schedulePreview();
    }
    m_recording->stop();
}
bool Oran7ScreenCaptureController::isRecording() const
{
    return m_recording->state() == Oran7RecordingSession::Oran7RecordingState::Recording;
}
QString Oran7ScreenCaptureController::recordingStateName() const
{
    if (m_recordingStartPending)
        return QStringLiteral("Preparing");
    return QString::fromLatin1(
        QMetaEnum::fromType<Oran7RecordingSession::Oran7RecordingState>().valueToKey(int(m_recording->state())));
}
QVariantMap Oran7ScreenCaptureController::recordingSettings() const
{
    return Oran7RecordingBackend::settings(Oran7AppConfigManager::ins().snapshot().recording);
}
QVariantMap Oran7ScreenCaptureController::applyRecordingSettings(const QVariantMap& values)
{
    if (m_shuttingDown || recordingBusy() || previewBusy())
        return {{"ok", false}, {"msg", QStringLiteral("预览切换或录制忙碌期间不可修改参数")}};
    auto& config = Oran7AppConfigManager::ins();
    if (!config.isWritable())
        return {{"ok", false}, {"msg", config.lastError()}};
    const auto previous = config.snapshot();
    auto saved = previous;
    const auto error = Oran7RecordingBackend::apply(values, &saved.recording);
    if (!error.isEmpty())
        return {{"ok", false}, {"msg", error}};
    if (liveBusy() && saved.recording.mode!=0) return {{"ok",false},{"msg",QStringLiteral("预览切换或录制忙碌期间不可修改参数")}};
    if (saved.recording.fps > m_capSettings.fps)
        return {{"ok", false}, {"msg", QStringLiteral("录制帧率不能超过已应用的采集帧率，请先提高并应用采集帧率")}};
    if (values.contains("audioEnabled")) saved.live.audioEnabled = saved.recording.audioEnabled;
    config.updateConfig(saved);
    if (!config.saveConfig())
    {
        const auto failure = config.lastError();
        config.updateConfig(previous);
        return {{"ok", false}, {"msg", failure}};
    }
    if (saved.live.audioEnabled!=previous.live.audioEnabled) {
        setRuntimeAudio(saved.live);emit liveSettingsChanged();
    }
    emit recordingSettingsChanged();
    return {{"ok", true}, {"msg", QStringLiteral("录制参数已保存")}};
}
void Oran7ScreenCaptureController::setRecordMode(RecordMode mode)
{
    applyRecordingSettings({{"mode", int(mode)}});
}
Oran7ScreenCaptureController::RecordMode Oran7ScreenCaptureController::recordMode() const
{
    return RecordMode(Oran7AppConfigManager::ins().snapshot().recording.mode);
}

void Oran7ScreenCaptureController::schedulePreview()
{
    if (m_shuttingDown || m_driveScheduled)
        return;
    m_driveScheduled = true;
    QTimer::singleShot(0, this,
                       [this]
                       {
                           m_driveScheduled = false;
                           drivePreview();
                       });
}
bool Oran7ScreenCaptureController::captureFreeScene() const
{
    return m_sceneConfigured && !m_sceneSources->hasActiveCaptureLayers();
}

void Oran7ScreenCaptureController::drivePreview()
{
    if (m_shuttingDown)
        return;
    // 图片由 QML Image 使用 Qt 已有设备显示，无需启动主显示器采集。
    // 输出准备/运行/收尾仍保留原有合成时钟，最后一路输出结束后再退役。
    if (captureFreeScene() && !recordingBusy() && !liveBusy() && m_previewRequested)
    {
        cancelPending(QStringLiteral("场景已切换，参数应用已取消"));
        m_recoveryTimer.stop();
        m_retryDelay = false;
        m_restoreTarget.reset();
        if (m_thread)
        {
            if (m_control && !m_control->stopRequested.load())
                teardownWorker();
            return;
        }
        if (m_item)
            m_item->renderBlackFrame();
        m_sceneSources->stop();
        m_previewError.clear();
        const auto state = emptyScene() ? Oran7PreviewState::Idle : Oran7PreviewState::Running;
        const bool changed = m_previewState != state;
        setPreviewState(state);
        if (changed)
        {
            if (state == Oran7PreviewState::Running)
                emit started();
            else
                emit stopped();
        }
        return;
    }
    if (m_thread)
        return;
    if (!m_previewRequested)
    {
        if (m_item)
            m_item->renderBlackFrame();
        const bool wasActive = m_previewState != Oran7PreviewState::Idle && m_previewState != Oran7PreviewState::Error;
        setPreviewState(m_previewError.isEmpty() ? Oran7PreviewState::Idle : Oran7PreviewState::Error);
        if (wasActive)
            emit stopped();
        return;
    }
    if (m_recording->busy() || m_live->busy())
    {
        setPreviewState(Oran7PreviewState::Stopping);
        return;
    }
    if (m_retryDelay)
    {
        setPreviewState(Oran7PreviewState::Recovering);
        if (!m_recoveryTimer.isActive())
            m_recoveryTimer.start();
        return;
    }
    if (!m_item)
    {
        failCapture(QStringLiteral("预览渲染项已释放"));
        return;
    }
    auto target = m_pendingCapture ? m_pendingCapture->target : m_restoreTarget.value_or(committedTarget());
    if (!refreshCaptureSource(target))
    {
        recoverCapture(QStringLiteral("当前没有可用的显示输出，请连接显示器后重连预览"));
        return;
    }
    if (!m_sceneSources->preparePrimary(target.deviceName))
    {
        // 目标显示器若曾是辅助源，等旧 DDA 会话退出再作为主源打开。
        QTimer::singleShot(10, this, &Oran7ScreenCaptureController::schedulePreview);
        return;
    }
    startWorker(std::move(target));
}
void Oran7ScreenCaptureController::setPreviewComposition(bool enabled, bool fit, const QRectF& geometry, double scale,
                                                         const QRectF& crop, int quarterTurns, bool mirrored, bool removed)
{
    const auto composition = captureComposition(enabled, fit, geometry, scale, crop, quarterTurns, mirrored, removed);
    if (!composition)
        return;
    m_composition = *composition;
    if (m_feed)
        m_feed->setComposition(m_composition);
}

int Oran7ScreenCaptureController::addSceneLayer(int outputIndex)
{
    if (m_shuttingDown)
        return 0;
    for (const auto& value : monitors())
    {
        const auto monitor = value.toMap();
        if (monitor.value("attached").toBool() && monitor.value("outputIndex").toInt() == outputIndex)
            return m_sceneSources->addLayer(monitor.value("deviceName").toString(), outputIndex);
    }
    return 0;
}

QVariantList Oran7ScreenCaptureController::sceneWindows() const { return oran7CaptureWindows(); }

int Oran7ScreenCaptureController::addWindowSceneLayer(const QString& token)
{
    return m_shuttingDown ? 0 : m_sceneSources->addWindowLayer(oran7FindCaptureWindow(token));
}

QVariantMap Oran7ScreenCaptureController::openSceneImage(const QUrl& url)
{
    const QString error = QStringLiteral("无法读取图片文件");
    const QFileInfo file(url.toLocalFile());
    if (m_shuttingDown || !url.isLocalFile() || !file.isFile())
        return {{"error", error}};
    QImageReader reader(file.absoluteFilePath());
    reader.setAutoTransform(true);
    const auto image = reader.read();
    if (image.isNull())
        return {{"error", error}};

    // 预乘 Alpha 后再缩放，透明像素的颜色不会渗到可见边缘。
    const auto pixels = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (pixels.isNull())
        return {{"error", error}};
    std::shared_ptr<AVFrame> frame(av_frame_alloc(), [](AVFrame* value) { av_frame_free(&value); });
    if (!frame)
        return {{"error", error}};
    frame->format = AV_PIX_FMT_BGRA;
    frame->width = pixels.width();
    frame->height = pixels.height();
    if (av_frame_get_buffer(frame.get(), 32) < 0)
        return {{"error", error}};
    for (int y = 0; y < frame->height; ++y)
        std::memcpy(frame->data[0] + y * frame->linesize[0], pixels.constScanLine(y), std::size_t(frame->width) * 4);

    const int id = m_sceneSources->addImageLayer(std::move(frame));
    return {{"id", id}, {"name", file.fileName()}, {"file", file.absoluteFilePath()}, {"url", url},
            {"width", pixels.width()}, {"height", pixels.height()}};
}

QVariantMap Oran7ScreenCaptureController::restoreSceneSource(const QVariantMap& source, const QString& token)
{
    if (m_shuttingDown)
        return {};
    const auto rate = QJsonValue::fromVariant(source.value("captureFps", 0));
    const double value = rate.toDouble(-1);
    if (!rate.isDouble() || !std::isfinite(value) || value < 0 || value > 240 || value != std::floor(value))
        return {};
    const int captureFps = int(value);
    const auto kind = source.value("kind").toString();
    if (kind == "image")
    {
        auto image = openSceneImage(QUrl::fromLocalFile(source.value("file").toString()));
        if (!image.contains("id"))
            image.insert("id", m_sceneSources->addImageLayer({}));
        return image;
    }
    if (kind == "window")
    {
        if (source.value("name").toString().isEmpty() || source.value("windowClass").toString().isEmpty())
            return {};
        const auto target = oran7FindCaptureWindow(token.isEmpty() ? oran7MatchCaptureWindow(source, oran7CaptureWindows()) : token);
        if (!token.isEmpty() && !target.window)
            return {};
        return {{"id", m_sceneSources->addSavedWindowLayer(source, target, captureFps)},
                {"error", target.window ? QString() : QStringLiteral("等待窗口重新打开")}};
    }
    if (kind != "display")
        return {};
    const auto path = source.value("monitorPath").toString();
    const auto device = source.value("deviceName").toString();
    if (path.isEmpty() && device.isEmpty())
        return {};
    for (const auto& value : monitors())
    {
        const auto options = value.toMap();
        if (!options.value("attached").toBool())
            continue;
        const auto match = path.isEmpty() ? options.value("deviceName").toString() : options.value("monitorPath").toString();
        if (match.compare(path.isEmpty() ? device : path, Qt::CaseInsensitive) == 0)
            return {{"id", m_sceneSources->addLayer(options.value("deviceName").toString(), options.value("outputIndex").toInt(), captureFps)}};
    }
    return {{"id", m_sceneSources->addLayer(QStringLiteral("missing-display:") + (path.isEmpty() ? device : path), -1,
                                            captureFps)},
            {"error", QStringLiteral("显示器已断开")}};
}

bool Oran7ScreenCaptureController::setSceneSourceFrameRate(int layerId, int captureFps)
{
    return !m_shuttingDown && m_sceneSources->setLayerFrameRate(layerId, captureFps);
}

QVariantMap Oran7ScreenCaptureController::loadSceneLibrary()
{
    if (!m_sceneStore)
        m_sceneStore = std::make_unique<Oran7CaptureSceneStore>(
            QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("../Config/capture-scenes.json")));
    return m_sceneStore->load();
}

QVariantMap Oran7ScreenCaptureController::saveSceneLibrary(const QVariantMap& library)
{
    return m_sceneStore ? m_sceneStore->save(library) : QVariantMap{{"ok", false}, {"message", QStringLiteral("场景文件不可写")}};
}

void Oran7ScreenCaptureController::removeSceneLayer(int layerId)
{
    m_sceneSources->removeLayer(layerId);
    // 主预览项是 primaryPreview 的 0 号消费者，会保留最后一帧的共享纹理；
    // 没有采集源层时主动清屏，释放纹理引用的采集 D3D11 设备。
    if (m_item && !m_sceneSources->hasSourceLayers())
    {
        m_item->renderBlackFrame();
        INFO_LOG << "[CaptureDiag] last source layer removed, preview frame cleared.";
    }
}

QObject* Oran7ScreenCaptureController::attachSceneLayer(int layerId, QQuickItem* host)
{
    return m_sceneSources->attachLayer(layerId, host);
}

void Oran7ScreenCaptureController::setSceneLayers(const QVariantList& layers)
{
    if (m_shuttingDown)
        return;
    std::set<int> ids;
    std::vector<Oran7CaptureSceneSources::Composition> result;
    result.reserve(layers.size());
    for (const auto& value : layers)
    {
        const auto item = value.toMap();
        const int id = item.value("id", -1).toInt();
        const auto composition = captureComposition(true, item.value("fit").toBool(), item.value("geometry").toRectF(),
            item.value("scale").toDouble(), item.value("crop").toRectF(), item.value("quarterTurns").toInt(),
            item.value("mirrored").toBool(), item.value("removed").toBool());
        if (id < 0 || !ids.insert(id).second || !composition)
            return;
        result.emplace_back(id, *composition);
    }
    if (ids.count(0))
    {
        m_sceneConfigured = true;
        m_sceneHasContent = std::any_of(result.begin(), result.end(), [](const auto& layer) {
            return !layer.second.removed;
        });
        m_sceneSources->setCompositions(std::move(result));
        schedulePreview();
    }
}

void Oran7ScreenCaptureController::startWorker(Oran7CaptureTarget target)
{
    m_activeTarget = std::move(target);
    m_activeRequest = m_pendingCapture ? m_pendingCapture->id : 0;
    m_thread = std::make_unique<QThread>();
    const auto preview = m_sceneSources->primaryPreview();
    preview->setConsumer(0, m_item->frameSubmitter(), m_activeTarget.settings.fps);
    auto* worker = new Oran7DesktopCaptureWorker([preview](AVFrame* frame) { preview->submit(frame); }, m_activeTarget.settings.outputIndex,
                                                 m_activeTarget.settings.drawMouse,
                                                 m_sceneSources->primaryDesktopFps(m_activeTarget.settings.fps));
    worker->setDebugLog(m_activeTarget.debugLog);
    m_control = worker->control();
    m_sceneSources->setPrimaryControl(m_control, m_activeTarget.settings.fps);
    m_feed = worker->recordingFeed();
    m_feed->setScene(m_sceneSources->scene());
    m_feed->setComposition(m_composition);
    worker->moveToThread(m_thread.get());
    const quint64 gen = ++m_workerGen;
    auto* thread = m_thread.get();
    connect(thread, &QThread::started, worker, &Oran7DesktopCaptureWorker::start);
    // start 是阻塞抓取循环；不能把取消请求排到该循环后面的事件队列。
    // worker 退出/错误均让线程结束，GUI 只在 finished 后释放其句柄并驱动下一轮。
    connect(worker, &Oran7DesktopCaptureWorker::stopped, thread, &QThread::quit, Qt::DirectConnection);
    connect(worker, &Oran7DesktopCaptureWorker::errorOccurred, thread, &QThread::quit, Qt::DirectConnection);
    connect(worker, &Oran7DesktopCaptureWorker::firstFrameReady, this, [this, gen] { confirmPreview(gen); });
    connect(worker, &Oran7DesktopCaptureWorker::captureInvalidated, this,
            [this, gen](const QString& reason)
            {
                if (gen == m_workerGen)
                    recoverCapture(reason);
            });
    connect(worker, &Oran7DesktopCaptureWorker::errorOccurred, this,
            [this, gen](const QString& reason)
            {
                if (gen != m_workerGen)
                    return;
                if (m_recoveryAttempts > 0)
                    recoverCapture(reason);
                else if (m_pendingCapture)
                    rollbackCaptureSettings(reason);
                else
                    failCapture(reason);
            });
    connect(worker, &Oran7DesktopCaptureWorker::stopped, this,
            [this, gen]
            {
                if (gen == m_workerGen && m_previewRequested)
                    recoverCapture(QStringLiteral("抓屏预览意外结束"));
            });
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(
        thread, &QThread::finished, this,
        [this, thread]
        {
            if (m_thread.get() != thread)
                return;
            m_startTimer.stop();
            reapWorker();
        },
        Qt::QueuedConnection);
    m_startTimer.start();
    thread->start();
    setPreviewState(Oran7PreviewState::Starting);
}
void Oran7ScreenCaptureController::reapWorker()
{
    if (m_shuttingDown || !m_thread)
        return;
    // finished 发出后，延迟删除/TLS 清理仍可能正在执行。
    // wait(0) 是零超时探测，绝不等待；尚未结束则下个事件循环再检查。
    if (!m_thread->wait(0))
    {
        m_reapTimer.start();
        return;
    }
    m_thread.reset();
    m_control.reset();
    m_feed.reset();
    schedulePreview();
}
void Oran7ScreenCaptureController::teardownWorker()
{
    ++m_workerGen; // 停止后旧 started/error/首帧均失效；finished 另按线程身份回收。
    m_startTimer.stop();
    m_sceneSources->stop();
    if (!m_thread)
        return;
    if (m_feed)
        m_feed->close();
    if (m_control)
        m_control->stopRequested.store(true);
    m_thread->quit();
    setPreviewState(Oran7PreviewState::Stopping);
}
void Oran7ScreenCaptureController::confirmPreview(quint64 generation)
{
    if (generation != m_workerGen || !m_previewRequested || m_previewState != Oran7PreviewState::Starting)
        return;
    if (captureFreeScene() && !recordingBusy() && !liveBusy())
    {
        // 切入图片/空场景与首帧可能同时排队，不能确认或保存即将退役的采集会话。
        schedulePreview();
        return;
    }
    m_startTimer.stop();
    QString error;
    const bool saved = saveCaptureSettings(m_activeTarget, &error);
    if (generation != m_workerGen)
        return;
    if (!saved)
    {
        if (m_pendingCapture)
            rollbackCaptureSettings(error);
        else
            failCapture(error);
        return;
    }
    const auto request = m_pendingCapture;
    if (request && request->id == m_activeRequest)
        m_pendingCapture.reset();
    m_lastUsableTarget = m_activeTarget;
    m_restoreTarget.reset();
    m_recoveryAttempts = 0; // 图创建/started 不代表恢复；只在实际产帧后清零。
    m_previewError.clear();
    std::map<QString, int> outputs;
    if (m_sceneSources->hasLayers())
        for (const auto& value : monitors())
        {
            const auto monitor = value.toMap();
            if (monitor.value("attached").toBool())
                outputs.emplace(monitor.value("deviceName").toString(), monitor.value("outputIndex").toInt());
        }
    m_sceneSources->start(m_activeTarget.settings.fps, m_activeTarget.settings.drawMouse, outputs);
    setPreviewState(Oran7PreviewState::Running);
    emit captureSettingsChanged();
    if (request && request->id == m_activeRequest)
        finishRequest(request->id, true, QStringLiteral("抓屏参数已应用"));
    if (generation == m_workerGen)
        emit started();
    resumePendingOutputs();
    schedulePreview();
}

void Oran7ScreenCaptureController::cancelPendingOutputs()
{
    if (m_recordingStartPending)
    {
        m_recordingStartPending = false;
        emit recordingStateChanged();
    }
    if (m_liveStartPending)
    {
        m_liveStartPending = false;
        emit liveChanged();
    }
}

void Oran7ScreenCaptureController::resumePendingOutputs()
{
    if (m_shuttingDown || !m_previewRequested || m_previewState != Oran7PreviewState::Running)
        return;
    if (m_recordingStartPending)
    {
        m_recordingStartPending = false;
        if (!startRecording())
            emit errorOccurred(QStringLiteral("采集恢复后未能启动录制"));
        emit recordingStateChanged();
    }
    if (m_liveStartPending)
    {
        m_liveStartPending = false;
        if (!startLive())
            emit errorOccurred(QStringLiteral("采集恢复后未能启动推流"));
        emit liveChanged();
    }
}

void Oran7ScreenCaptureController::stopLive()
{
    if (m_liveStartPending)
    {
        m_liveStartPending = false;
        emit liveChanged();
        schedulePreview();
    }
    m_live->stop();
}

QVariantMap Oran7ScreenCaptureController::liveSettings() const
{
    const auto c = Oran7AppConfigManager::ins().snapshot().live;
    return {{"platform", c.platform},       {"server", c.server},
            {"streamKey", c.streamKey},     {"width", c.width},
            {"height", c.height},           {"fps", c.fps},
            {"bitrateKbps", c.bitrateKbps}, {"audioEnabled", c.audioEnabled},
            {"microphoneEnabled",c.microphoneEnabled}, {"systemVolume",c.systemVolume}, {"microphoneVolume",c.microphoneVolume}};
}
namespace {
QString oran7ParseWorkspaceAudio(const QVariantMap& values, Oran7LiveConfig& c)
{
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (it.key() == "audioEnabled" || it.key() == "microphoneEnabled") {
            if (it.value().metaType().id() != QMetaType::Bool)
                return QStringLiteral("音频参数类型错误");
            if (it.key() == "audioEnabled") c.audioEnabled = it.value().toBool();
            else c.microphoneEnabled = it.value().toBool();
        } else if (it.key() == "systemVolume" || it.key() == "microphoneVolume") {
            const auto type = it.value().metaType().id();
            const double x = it.value().toDouble();
            if ((type != QMetaType::Int && type != QMetaType::Double && type != QMetaType::LongLong) ||
                !std::isfinite(x) || x < 0 || x > 100 || std::floor(x) != x)
                return QStringLiteral("音量范围为 0～100%");
            if (it.key() == "systemVolume") c.systemVolume = int(x);
            else c.microphoneVolume = int(x);
        } else return QStringLiteral("未知音频设置");
    }
    return {};
}
}
bool Oran7ScreenCaptureController::audioSettingsLocked() const
{
    return m_shuttingDown || previewBusy() || (recordingBusy() && int(recordMode())!=0);
}
void Oran7ScreenCaptureController::setRuntimeAudio(const Oran7LiveConfig& c)
{
    const auto old = m_audioCaptureControl->get();
    m_audioCaptureControl->set({c.audioEnabled,c.microphoneEnabled,c.systemVolume,c.microphoneVolume});
    m_live->setAudioSettings(c);
    m_recordingAudioControl->set({c.audioEnabled,c.microphoneEnabled,c.systemVolume,c.microphoneVolume});
    if (old.systemEnabled!=c.audioEnabled || old.microphoneEnabled!=c.microphoneEnabled) m_audioCaptureFailed=false;
    scheduleAudioCapture();
}
bool Oran7ScreenCaptureController::audioCaptureWanted() const
{
    const auto settings=m_audioCaptureControl->get();
    return !m_shuttingDown && !(recordingBusy() && int(recordMode())!=0) &&
        ((m_audioMonitoringRequested && (settings.systemEnabled || settings.microphoneEnabled)) || recordingBusy() || liveBusy());
}
void Oran7ScreenCaptureController::setAudioMonitoringEnabled(bool enabled)
{
    if (m_shuttingDown || m_audioMonitoringRequested==enabled) return;
    m_audioMonitoringRequested=enabled;
    if (enabled) m_audioCaptureFailed=false;
    emit audioMonitoringChanged();updateAudioMeterPolling();scheduleAudioCapture();
}
void Oran7ScreenCaptureController::scheduleAudioCapture()
{
    if (m_shuttingDown || m_audioCaptureScheduled) return;
    m_audioCaptureScheduled=true;
    QTimer::singleShot(0,this,[this]{m_audioCaptureScheduled=false;driveAudioCapture();});
}
std::shared_ptr<Oran7AudioCaptureFeed> Oran7ScreenCaptureController::prepareAudioCapture()
{
    m_audioCaptureFailed=false;
    if (!m_audioCaptureFeed || !m_audioCaptureFeed->snapshot().alive ||
        (m_audioCapture->state()==Oran7RecordingSession::Oran7RecordingState::Stopping && m_audioCaptureFeed==m_runningAudioCaptureFeed))
        m_audioCaptureFeed=std::make_shared<Oran7AudioCaptureFeed>();
    scheduleAudioCapture();
    return m_audioCaptureFeed;
}
void Oran7ScreenCaptureController::driveAudioCapture()
{
    if (m_shuttingDown) return; // 退出前排队的驱动消息不能再操作已 join 的音频会话。
    if (!audioCaptureWanted()) {
        m_audioCapture->stop();updateAudioMeterPolling();return;
    }
    if (m_audioCapture->busy() || m_audioCaptureFailed) return;
    if (!m_audioCaptureFeed || !m_audioCaptureFeed->snapshot().alive)
        m_audioCaptureFeed=std::make_shared<Oran7AudioCaptureFeed>();
    m_runningAudioCaptureFeed=m_audioCaptureFeed;
    m_audioCaptureControl->takeLevels();
    const auto feed=m_audioCaptureFeed;
    const auto control=m_audioCaptureControl;
    m_audioCapture->start([feed,control](const std::atomic_bool& cancel,const Oran7RecordingCallbacks& callbacks) {
        return Oran7AudioCaptureBackend::run(feed,control,cancel,callbacks);
    });
}
void Oran7ScreenCaptureController::updateAudioMeterPolling()
{
    const auto state=m_audioCaptureFeed ? m_audioCaptureFeed->snapshot() : Oran7AudioCaptureFeed::Snapshot{false,false,0};
    const bool active=audioCaptureWanted() && state.alive && state.ready &&
        m_audioCapture->state()!=Oran7RecordingSession::Oran7RecordingState::Stopping;
    if (active) {
        if (!m_audioMeterTimer.isActive()) {m_audioMeterTimer.start();pollAudioLevels();}
    } else {
        m_audioMeterTimer.stop();
        const auto error= !audioCaptureWanted() ? QString() : state.error ? Oran7AudioCaptureBackend::errorMessage(state.error)
            : m_audioCaptureFailed ? m_audioCapture->error() : QString();
        const QVariantMap cleared{{"active",false},{"systemPeak",0.0},{"microphonePeak",0.0},
            {"systemFullScale",false},{"microphoneFullScale",false},{"error",error}};
        if (m_audioLevels!=cleared) {m_audioLevels=cleared;emit audioLevelsChanged();}
    }
}
void Oran7ScreenCaptureController::pollAudioLevels()
{
    if (!audioCaptureWanted() || !m_audioCaptureFeed || !m_audioCaptureFeed->snapshot().alive) {updateAudioMeterPolling();return;}
    const auto levels=m_audioCaptureControl->takeLevels();
    const QVariantMap next{{"active",true},{"systemPeak",double(levels[0].peak)},{"microphonePeak",double(levels[1].peak)},
        {"systemFullScale",levels[0].fullScale},{"microphoneFullScale",levels[1].fullScale},{"error",QString()}};
    if (m_audioLevels!=next) {m_audioLevels=next;emit audioLevelsChanged();}
}
QVariantMap Oran7ScreenCaptureController::audioSettings() const
{
    const auto c = Oran7AppConfigManager::ins().snapshot().live;
    return {{"audioEnabled",c.audioEnabled},{"microphoneEnabled",c.microphoneEnabled},
            {"systemVolume",c.systemVolume},{"microphoneVolume",c.microphoneVolume}};
}
QVariantMap Oran7ScreenCaptureController::previewAudioSettings(const QVariantMap& values)
{
    if (audioSettingsLocked())
        return {{"ok",false},{"msg",QStringLiteral("预览切换或录制忙碌期间不可修改参数")}};
    auto c = Oran7AppConfigManager::ins().snapshot().live;
    const auto error = oran7ParseWorkspaceAudio(values,c);
    if (!error.isEmpty()) return {{"ok",false},{"msg",error}};
    setRuntimeAudio(c);
    return {{"ok",true}};
}
QVariantMap Oran7ScreenCaptureController::applyAudioSettings(const QVariantMap& values)
{
    if (audioSettingsLocked())
        return {{"ok",false},{"msg",QStringLiteral("预览切换或录制忙碌期间不可修改参数")}};
    auto& manager = Oran7AppConfigManager::ins();
    if (!manager.isWritable()) return {{"ok",false},{"msg",manager.lastError()}};
    const auto previous = manager.snapshot();
    auto next = previous;
    const auto error = oran7ParseWorkspaceAudio(values,next.live);
    if (!error.isEmpty()) return {{"ok",false},{"msg",error}};
    // 历史音频键留在 live 组，工作台两种输出共用；兼容原录制系统声开关。
    next.recording.audioEnabled = next.live.audioEnabled;
    manager.updateConfig(next);
    if (!manager.saveConfig()) {
        const auto failure = manager.lastError(); manager.updateConfig(previous); setRuntimeAudio(previous.live);
        return {{"ok",false},{"msg",failure}};
    }
    setRuntimeAudio(next.live);
    emit liveSettingsChanged();
    emit recordingSettingsChanged();
    return {{"ok",true},{"msg",QStringLiteral("音频设置已保存")}};
}
QVariantMap Oran7ScreenCaptureController::applyLiveSettings(const QVariantMap& v)
{
    if (m_shuttingDown || (recordingBusy() && int(recordMode())!=0) || previewBusy() || (liveBusy() && m_live->state() != "Streaming"))
        return {{"ok", false}, {"msg", QStringLiteral("请先停止录制或推流，再修改直播参数")}};
    auto& manager = Oran7AppConfigManager::ins();
    if (!manager.isWritable())
        return {{"ok", false}, {"msg", manager.lastError()}};
    const auto previous = manager.snapshot();
    auto next = previous;
    auto& c = next.live;
    for (auto it = v.begin(); it != v.end(); ++it)
    {
        if (it.key() == "width" || it.key() == "height" || it.key() == "fps" || it.key() == "bitrateKbps" ||
            it.key() == "systemVolume" || it.key() == "microphoneVolume")
        {
            const auto type = it.value().metaType().id();
            const auto x = it.value().toDouble();
            if ((type != QMetaType::Int && type != QMetaType::Double && type != QMetaType::LongLong) ||
                !std::isfinite(x) || x < 0 || x > 50000 || std::floor(x) != x)
                return {{"ok", false}, {"msg", QStringLiteral("请输入有效的直播整数参数")}};
            if (it.key() == "width")
                c.width = int(x);
            else if (it.key() == "height")
                c.height = int(x);
            else if (it.key() == "fps")
                c.fps = int(x);
            else if (it.key() == "bitrateKbps")
                c.bitrateKbps = int(x);
            else if (it.key() == "systemVolume")
                c.systemVolume = int(x);
            else
                c.microphoneVolume = int(x);
        }
        else if (it.key() == "audioEnabled" || it.key() == "microphoneEnabled")
        {
            if (it.value().metaType().id() != QMetaType::Bool)
                return {{"ok", false}, {"msg", QStringLiteral("直播音频参数类型错误")}};
            if (it.key() == "audioEnabled") c.audioEnabled = it.value().toBool();
            else c.microphoneEnabled = it.value().toBool();
        }
        else if (it.key() == "platform" || it.key() == "server" || it.key() == "streamKey")
        {
            if (it.value().metaType().id() != QMetaType::QString)
                return {{"ok", false}, {"msg", QStringLiteral("直播地址参数类型错误")}};
            if (it.key() == "platform")
                c.platform = it.value().toString();
            else if (it.key() == "server")
                c.server = it.value().toString().trimmed();
            else
                c.streamKey = it.value().toString().trimmed();
        }
        else
            return {{"ok", false}, {"msg", QStringLiteral("未知直播设置")}};
    }
    const auto error = Oran7LiveSession::validate(c, false);
    if (!error.isEmpty())
        return {{"ok", false}, {"msg", error}};
    const auto& old = previous.live;
    if (liveBusy() && (c.platform != old.platform || c.server != old.server || c.streamKey != old.streamKey ||
        c.width != old.width || c.height != old.height || c.fps != old.fps || c.bitrateKbps != old.bitrateKbps))
        return {{"ok",false},{"msg",QStringLiteral("请先停止录制或推流，再修改直播参数")}};
    manager.updateConfig(next);
    if (!manager.saveConfig())
    {
        const auto error = manager.lastError();
        manager.updateConfig(previous);
        setRuntimeAudio(previous.live);
        return {{"ok", false}, {"msg", error}};
    }
    setRuntimeAudio(c);
    emit liveSettingsChanged();
    return {{"ok", true}, {"msg", QStringLiteral("直播设置已保存")}};
}
bool Oran7ScreenCaptureController::startLive()
{
    qInfo().noquote() << "[RTMP] 收到开始推流请求";
    if (m_shuttingDown || (recordingBusy() && int(recordMode())!=0) || liveBusy() ||
        (previewBusy() && !captureFreeScene()) || m_pendingCapture) {
        const auto reason = QStringLiteral("请先停止录制或推流，再修改直播参数");
        qWarning().noquote() << "[RTMP] 请求被拒绝：" << reason;
        emit errorOccurred(reason);
        return false;
    }
    const auto c = Oran7AppConfigManager::ins().snapshot().live;
    auto error = Oran7LiveSession::validate(c, true);
    if (c.fps > m_capSettings.fps)
        error = QStringLiteral("采集帧率不能低于直播帧率");
    const bool needsWake = m_previewState != Oran7PreviewState::Running || !m_feed;
    if (needsWake && (!captureFreeScene() || !m_previewRequested || !m_item))
        error = QStringLiteral("请先启动并等待抓屏预览就绪");
    if (!error.isEmpty())
    {
        qWarning().noquote() << "[RTMP] 启动校验失败：" << error;
        emit errorOccurred(error);
        return false;
    }
    if (needsWake)
    {
        m_liveStartPending = true;
        emit liveChanged();
        schedulePreview();
        return true;
    }
    qInfo() << "[RTMP] 开始准备媒体输出" << c.width << c.height << c.fps << c.bitrateKbps;
    return m_live->start(c, m_feed, prepareAudioCapture(), m_audioCaptureControl);
}
