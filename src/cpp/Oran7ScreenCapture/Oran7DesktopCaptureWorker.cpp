#include "Oran7DesktopCaptureWorker.h"
#include "Oran7CaptureTimerPeriod.h"
#include <QElapsedTimer>
#include <QDateTime>
#include <QThread>
#include <wrl/client.h>
#include <dxgi1_2.h>
#include <optional>
extern "C"
{
#include <libavutil/hwcontext_d3d11va.h>
#include <libavfilter/buffersink.h>
}
using Microsoft::WRL::ComPtr;
namespace
{
QString ffErrStr(int err)
{
    char buf[256];
    av_strerror(err, buf, sizeof(buf));
    return QString::fromUtf8(buf);
}
} // namespace
Oran7DesktopCaptureWorker::Oran7DesktopCaptureWorker(std::function<void(AVFrame*)> submitFrame, int outputIndex,
                                                     bool drawMouse, int fps)
    : m_submitFrame(std::move(submitFrame)), m_outputIndex(outputIndex), m_drawMouse(drawMouse), m_fps(fps)
{
}
Oran7DesktopCaptureWorker::~Oran7DesktopCaptureWorker()
{
    Q_ASSERT(thread() == QThread::currentThread());
    stop();
    cleanup();
}
void Oran7DesktopCaptureWorker::stop()
{
    m_control->stopRequested.store(true);
}
void Oran7DesktopCaptureWorker::start()
{
    Q_ASSERT(thread() == QThread::currentThread());
    if (m_control->stopRequested.load())
    {
        emit stopped();
        return;
    }
    if (m_started)
        return;
    m_started = true;

    const QString err = initGraph();
    INFO_LOG << err;
    if (!err.isEmpty())
    {
        cleanup();
        if (!m_control->stopRequested.load())
            emit errorOccurred(err);
        emit stopped();
        return;
    }
    else
        INFO_LOG << "Successed ScreenCapture initGraph.";

    if (!m_control->stopRequested.load())
    {
        emit started();
        grabLoop();
    }
    cleanup();
    emit stopped();
}

// 枚举所有 DXGI adapter，返回第一个输出 attached 到桌面的 adapter 索引。
// 笔记本双显卡场景：默认 adapter 可能是独显，而显示器接在核显上，
// 用独显设备做 DDA 会返回 DXGI_ERROR_UNSUPPORTED；必须选显示器实际所在的 GPU。
int Oran7DesktopCaptureWorker::findDesktopAdapterIndex()
{
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return -1;

    for (UINT i = 0; i < 8; ++i)
    {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter)))
            break;

        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)))
            continue;

        // 软件适配器（Microsoft Basic Render Driver）跳过
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            continue;

        // 检查该 adapter 是否有输出 attached 到桌面
        bool hasDesktop = false;
        for (UINT o = 0; o < 16; ++o)
        {
            ComPtr<IDXGIOutput> out;
            if (FAILED(adapter->EnumOutputs(o, &out)))
                break;
            DXGI_OUTPUT_DESC odesc{};
            if (SUCCEEDED(out->GetDesc(&odesc)) && odesc.AttachedToDesktop)
            {
                hasDesktop = true;
                break;
            }
        }

        if (hasDesktop)
        {
            INFO_LOG << "[CaptureDiag] selected adapter[" << i
                     << "] for DDA: " << QString::fromWCharArray(desc.Description);
            return (int)i;
        }
    }
    return -1; // 未找到，回退到默认
}

bool Oran7DesktopCaptureWorker::allocateGraph()
{
    m_graph.reset(avfilter_graph_alloc());
    if (!m_graph)
        return false;
    // DDA 源直接输出硬件帧，buffersink 不做切片处理；禁用按 CPU 核数创建的空闲线程池。
    m_graph->nb_threads = 1;
    return true;
}

QString Oran7DesktopCaptureWorker::initGraph()
{
    int ret = 0;
    if (!m_submitFrame)
        return "D3D11VideoItem is null.";

    // 主 GPU（D3D_DRIVER_TYPE_HARDWARE），行为正确。故这里仍传 nullptr。
    const int adapterIdx = findDesktopAdapterIndex();
    INFO_LOG << "[CaptureDiag] findDesktopAdapterIndex=" << adapterIdx << " (仅诊断，不影响设备创建)";

    AVBufferRef* device = nullptr;
    ret = av_hwdevice_ctx_create(&device, AV_HWDEVICE_TYPE_D3D11VA, nullptr, nullptr, 0);
    m_hwdev.reset(device);
    if (ret < 0)
        return "av_hwdevice_ctx_create(D3D11VA) failed: " + ffErrStr(ret);

    if (!m_hwdev)
        return "av_hwdevice_ctx_alloc failed.";

    // 从 hwdev 取出 capture device 指针（后续创建共享纹理、CopyResource 都用它）
    AVHWDeviceContext* hw = reinterpret_cast<AVHWDeviceContext*>(m_hwdev->data);
    AVD3D11VADeviceContext* d3d11 = reinterpret_cast<AVD3D11VADeviceContext*>(hw->hwctx);

    // ---- 诊断：打印抓屏用 D3D11 设备对应的 GPU 与可用显示器输出 ----
    {
        ComPtr<IDXGIDevice> dxgiDev;
        if (d3d11->device && SUCCEEDED(d3d11->device->QueryInterface(IID_PPV_ARGS(&dxgiDev))))
        {
            ComPtr<IDXGIAdapter> adapter;
            if (SUCCEEDED(dxgiDev->GetAdapter(&adapter)))
            {
                DXGI_ADAPTER_DESC adesc{};
                if (SUCCEEDED(adapter->GetDesc(&adesc)))
                    INFO_LOG << "[CaptureDiag] D3D11 capture device GPU: " << QString::fromWCharArray(adesc.Description)
                             << " (Vendor=0x" << QString::number(adesc.VendorId, 16) << " Device=0x"
                             << QString::number(adesc.DeviceId, 16) << ")";
                for (UINT i = 0; i < 16; ++i)
                {
                    ComPtr<IDXGIOutput> out;
                    if (FAILED(adapter->EnumOutputs(i, &out)))
                        break;
                    DXGI_OUTPUT_DESC odesc{};
                    if (SUCCEEDED(out->GetDesc(&odesc)))
                        INFO_LOG << "[CaptureDiag]   output[" << i
                                 << "] attached=" << (odesc.AttachedToDesktop ? "true" : "false")
                                 << " device=" << QString::fromWCharArray(odesc.DeviceName);
                }
            }
        }
        else
        {
            WARNING_LOG << "[CaptureDiag] Failed to query IDXGIDevice from capture hw ctx";
        }
    }

    auto* captureDevice = d3d11->device;
    if (!captureDevice)
        return "capture d3d11 device is null";
    if (const int requested = m_control->desktopFps.load(); requested > 0)
        m_fps = requested;
    m_converter = std::make_unique<Oran7CaptureFrameConverter>(captureDevice, m_fps);
    if (!m_sceneFrames)
        m_outputRouter = std::make_unique<Oran7CaptureOutputRouter>(captureDevice, m_recordingFeed);

    return configureGraph();
}

QString Oran7DesktopCaptureWorker::configureGraph()
{
    // ddagrab -> buffersink，源头直接设置帧率。
    if (!allocateGraph())
        return "avfilter_graph_alloc failed.";

    const AVFilter* f_src = avfilter_get_by_name("ddagrab");
    const AVFilter* f_sink = avfilter_get_by_name("buffersink");
    if (!f_src || !f_sink)
        return "ddagrab/buffersink filter not found (check FFmpeg build).";

    // ddagrab options: 显式指定 framerate，不依赖 fps filter 补帧
    // output_fmt=bgra：DDA 输出 8bit BGRA（B8G8R8A8），与后续 BGRA→NV12 处理一致。
    // allow_fallback=1：请求格式不可用时降级到默认 8bit，避免直接配置失败。
    char srcArgs[256];
    snprintf(srcArgs, sizeof(srcArgs), "output_idx=%d:draw_mouse=%d:framerate=%d:output_fmt=bgra:allow_fallback=1",
             m_outputIndex, m_drawMouse ? 1 : 0, m_fps > 0 ? m_fps : 60);
    INFO_LOG << "[CaptureDiag] ddagrab args: " << srcArgs;

    int ret = avfilter_graph_create_filter(&m_src, f_src, "src", srcArgs, nullptr, m_graph.get());
    if (ret < 0)
        return "create ddagrab failed: " + ffErrStr(ret);
    INFO_LOG << "[CaptureDiag] ddagrab filter created, output_idx=" << m_outputIndex;

    // m_src绑定 hwdevice
    m_src->hw_device_ctx = av_buffer_ref(m_hwdev.get());

    ret = avfilter_graph_create_filter(&m_sink, f_sink, "sink", nullptr, nullptr, m_graph.get());
    if (ret < 0)
        return "create buffersink failed: " + ffErrStr(ret);
    // m_sink 绑定 hwdevice
    m_sink->hw_device_ctx = av_buffer_ref(m_hwdev.get());

    // 直接 src -> sink，不用 fps filter 补帧
    ret = avfilter_link(m_src, 0, m_sink, 0);
    if (ret < 0)
        return "link src->sink failed: " + ffErrStr(ret);

    // 多个采集图可并行配置，日志级别沿用应用全局设置。
    {
        INFO_LOG << "[CaptureDiag] --- avfilter_graph_config start (output_idx=" << m_outputIndex << ") ---";
        ret = avfilter_graph_config(m_graph.get(), nullptr);
        if (ret < 0)
        {
            WARNING_LOG << "[CaptureDiag] --- avfilter_graph_config FAILED ret=" << ret << " ---";
            if (ret == AVERROR(EINVAL))
                return QStringLiteral("无法启动显示器复制（输出 %1，DXGI 参数无效）").arg(m_outputIndex);
            return "avfilter_graph_config failed: " + ffErrStr(ret);
        }
        INFO_LOG << "[CaptureDiag] --- avfilter_graph_config OK ---";
    }
    m_graphConfigured = true;

    return {};
}

void Oran7DesktopCaptureWorker::grabLoop()
{
    std::optional<Oran7CaptureTimerPeriod> timerPeriod(std::in_place, m_fps > 60);
    INFO_LOG << "[CaptureDiag] requested_fps=" << m_fps << " timer_1ms=" << timerPeriod->active();
    QElapsedTimer performance;
    performance.start();
    qint64 rawFrames = 0, submittedFrames = 0, previewNs = 0, conversionNs = 0, conversions = 0;
    QElapsedTimer stage;
    bool firstFrame = true;
    bool hasSceneFrame = false;
    const auto reportCaptureError = [this](const char* operation, int error)
    {
        if (m_control->stopRequested.load())
            return;
        const auto message = QString::fromLatin1(operation) + ": " + ffErrStr(error);
        if (error == AVERROR_EXTERNAL || error == AVERROR_OUTPUT_CHANGED || error == AVERROR_INPUT_CHANGED)
            emit captureInvalidated(message);
        else
            emit errorOccurred(message);
    };
    // pts 检测：确认源头是否真 60fps
    m_debugLastPts = AV_NOPTS_VALUE;
    m_rawCount = 0;
    m_rawT0 = QDateTime::currentMSecsSinceEpoch();

    while (!m_control->stopRequested.load())
    {
        if (const int requested = m_control->desktopFps.load(); requested > 0 && requested != m_fps)
        {
            // 先释放该输出的旧复制会话，再用相同设备打开新帧率；录制和推流保留原订阅。
            resetGraph();
            const bool useHighResolutionTimer = requested > 60;
            if (useHighResolutionTimer != (m_fps > 60))
                timerPeriod.emplace(useHighResolutionTimer);
            m_fps = requested;
            m_debugLastPts = AV_NOPTS_VALUE;
            const auto error = configureGraph();
            if (!error.isEmpty())
            {
                if (!m_control->stopRequested.load())
                    emit captureInvalidated(error);
                return;
            }
        }
        // 首次读取直接拉到本地 RAII 帧，不经 request_oldest 的 PEEK 缓存。
        // 后续只排空已到达的帧；ddagrab 仍负责原有的源帧率和重复帧节奏。
        Oran7CaptureFrameConverter::Frame frame(av_frame_alloc());
        AVFrame* f = frame.get(); // 借用；循环取消/错误返回均由 frame 释放。
        if (!f)
        {
            emit errorOccurred("av_frame_alloc failed");
            return;
        }
        int readFlags = 0;
        while (!m_control->stopRequested.load())
        {
            av_frame_unref(f); // unref old frame

            int ret = av_buffersink_get_frame_flags(m_sink, f, readFlags);
            readFlags = AV_BUFFERSINK_FLAG_NO_REQUEST;
            if (ret == AVERROR(EAGAIN))
            {
                break; // 本轮没有帧可取，下一轮再由 sink 拉取上游。
            }
            if (ret < 0)
            {
                reportCaptureError("get_frame failed", ret);
                return;
            }

            // === Copy/VP 到 sharedTex===
            auto* srcTex = reinterpret_cast<ID3D11Texture2D*>(f->data[0]);
            if (srcTex)
            {
                //------- pts 检测：确认源头真帧率 -------//
                if (m_control->debugLog.load(std::memory_order_relaxed))
                {
                    m_rawCount++;
                    if (f->pts == m_debugLastPts && m_debugLastPts != AV_NOPTS_VALUE)
                    {
                        INFO_LOG << "DUP frame pts=" << f->pts << " rawCount=" << m_rawCount;
                    }
                    m_debugLastPts = f->pts;

                    auto rawNow = QDateTime::currentMSecsSinceEpoch();
                    if (rawNow - m_rawT0 >= 1000)
                    {
                        INFO_LOG << "sink raw fps=" << (m_rawCount * 1000 / (rawNow - m_rawT0)) << " pts=" << f->pts
                                 << " rawCount=" << m_rawCount << ",persecond.";
                        m_rawCount = 0;
                        m_rawT0 = rawNow;
                    }
                }
                //------------------------------------------//

                if (m_outputRouter)
                    m_recordingFeed->publish(f->width, f->height, m_hwdev.get());
                ++rawFrames;
                stage.start();
                auto preview = m_converter->preview(f);
                previewNs += stage.nsecsElapsed();
                if (!preview.error.isEmpty())
                {
                    if (preview.invalidated)
                        emit captureInvalidated(preview.error);
                    else
                        emit errorOccurred(preview.error);
                    return;
                }
                if (preview.frame && m_submitFrame && !m_control->stopRequested.load())
                    m_submitFrame(preview.frame.release());
                if (firstFrame)
                {
                    firstFrame = false;
                    emit firstFrameReady();
                }

                if (m_sceneFrames)
                {
                    if (m_scene->outputActive.load())
                    {
                        auto frame = m_converter->recording(f, f->width & ~1, f->height & ~1);
                        if (frame)
                        {
                            m_sceneFrames->submit(std::move(frame));
                            hasSceneFrame = true;
                        }
                    }
                    else if (hasSceneFrame)
                    {
                        m_sceneFrames->submit({});
                        hasSceneFrame = false;
                    }
                    continue;
                }

                // 原始桌面帧只抓取一次，各输出独立缩放、限帧和提交。
                const auto routed=m_outputRouter->submit(f,Oran7RecordingFeed::clockUs());
                submittedFrames+=routed.submitted;conversions+=routed.conversions;conversionNs+=routed.conversionNs;
                const auto activeOutputs=m_recordingFeed->outputs();
                uint64_t encoderDrops=0;int packetQueue=0;
                for(const auto& output:activeOutputs){encoderDrops+=output.encoder->droppedFrameCount();packetQueue+=output.encoder->queuedPktCount();}
                if (performance.elapsed() >= 3000)
                {
                    const double seconds = performance.nsecsElapsed() / 1e9;
                    if (Oran7GlobalHelper::developerMode())
                    {
                        INFO_LOG << "[CapturePerf] target_capture_fps=" << m_fps << "raw_fps=" << rawFrames / seconds
                                 << "submitted_fps=" << submittedFrames / seconds
                                 << "preview_avg_ms=" << (rawFrames ? previewNs / (rawFrames * 1e6) : 0.0)
                                 << "conversion_avg_ms=" << (conversions ? conversionNs / (conversions * 1e6) : 0.0)
                                 << "encoder_dropped_total=" << encoderDrops
                                 << "packet_queue=" << packetQueue;
                    }
                    rawFrames = submittedFrames = previewNs = conversionNs = conversions = 0;
                    performance.restart();
                }
            }
        }
    }
    INFO_LOG << "Oran7ScreenCapture grabLopp thread leave.";
}

void Oran7DesktopCaptureWorker::resetGraph()
{
    if (m_graphConfigured)
    {
        // request_oldest 会用 PEEK 预取。若停止发生在预取后、正式消费前，
        // FFmpeg 6.0 的 buffersink 没有 uninit 来归还 peeked_frame，图销毁也会漏掉它。
        // 只取已到达的帧，不请求上游、不触发新的桌面采集；在采集线程中解除帧池→设备引用。
        Oran7CaptureFrameConverter::Frame pending(av_frame_alloc());
        if (pending)
            while (av_buffersink_get_frame_flags(m_sink, pending.get(), AV_BUFFERSINK_FLAG_NO_REQUEST) >= 0)
                av_frame_unref(pending.get());
    }
    m_graph.reset();
    m_graphConfigured = false;
    m_src = nullptr;
    m_sink = nullptr;
}

void Oran7DesktopCaptureWorker::cleanup()
{
    if (m_sceneFrames)
        m_sceneFrames->close();
    m_recordingFeed->close();
    // 先释放转换器及其设备引用，再释放过滤图和 FFmpeg 设备。
    m_outputRouter.reset();
    m_converter.reset();
    m_debugLastPts = AV_NOPTS_VALUE;
    m_rawCount = 0;
    m_rawT0 = 0;
    resetGraph();
    if (m_hwdev)
    {
        auto* hw = reinterpret_cast<AVHWDeviceContext*>(m_hwdev->data);
        auto* d3d = reinterpret_cast<AVD3D11VADeviceContext*>(hw->hwctx);
        // 此设备仅属于本次采集。图销毁后解除 DDA 留在立即上下文中的资源绑定，
        // 再提交延迟销毁；不清理 Qt 或其它采集会话的共享渲染上下文。
        if (d3d->device_context)
        {
            if (d3d->lock)
                d3d->lock(d3d->lock_ctx);
            d3d->device_context->ClearState();
            d3d->device_context->Flush();
            if (d3d->unlock)
                d3d->unlock(d3d->lock_ctx);
        }
    }
    m_hwdev.reset();
}
