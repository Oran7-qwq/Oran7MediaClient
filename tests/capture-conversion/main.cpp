#include "Oran7CaptureFrameConverter.h"
#include "Oran7DesktopCaptureWorker.h"
#include "Oran7CaptureTimerPeriod.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <wrl/client.h>
#include <array>
#include <vector>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdlib>
extern "C"
{
#include <libavutil/hwcontext_d3d11va.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
}
using Microsoft::WRL::ComPtr;
using Frame = Oran7CaptureFrameConverter::Frame;
static int checks = 0;
static void check(bool ok, const char* label)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", label);
        std::exit(1);
    }
    ++checks;
}
struct Oran7SoftwareDevice
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Oran7SoftwareDevice()
    {
        check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                          nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)),
              "create WARP software device");
    }
    ComPtr<ID3D11Texture2D> texture(int width, int height, UINT arraySize = 1)
    {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = arraySize;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> texture;
        check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)), "synthetic BGRA texture");
        return texture;
    }
    void fill(ID3D11Texture2D* texture, UINT slice, uint32_t color)
    {
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        std::vector<uint32_t> pixels(size_t(desc.Width) * desc.Height, color);
        context->UpdateSubresource(texture, slice, nullptr, pixels.data(), desc.Width * 4, 0);
    }
    uint32_t read(const AVFrame* frame)
    {
        auto* texture = reinterpret_cast<ID3D11Texture2D*>(frame->data[0]);
        ComPtr<IDXGIKeyedMutex> mutex;
        check(SUCCEEDED(texture->QueryInterface(IID_PPV_ARGS(&mutex))), "preview texture has keyed mutex");
        check(mutex->AcquireSync(0, 0) == S_OK, "read preview mutex");
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        desc.BindFlags = desc.MiscFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "preview staging");
        context->CopyResource(staging.Get(), texture);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "preview readback");
        const auto pixel = *static_cast<uint32_t*>(mapped.pData);
        context->Unmap(staging.Get(), 0);
        context->Flush();
        check(mutex->ReleaseSync(0) == S_OK, "read preview release");
        return pixel;
    }
};
static Frame source(ID3D11Texture2D* texture, int width, int height, int slice = 0)
{
    Frame frame(av_frame_alloc());
    check(bool(frame), "allocate synthetic hardware frame");
    frame->format = AV_PIX_FMT_D3D11;
    frame->width = width;
    frame->height = height;
    frame->data[0] = reinterpret_cast<uint8_t*>(texture); // 本测试由 ComPtr 保证源纹理存活。
    frame->data[1] = reinterpret_cast<uint8_t*>(intptr_t(slice));
    return frame;
}
static void previewChecks(Oran7SoftwareDevice& gpu)
{
    auto texture = gpu.texture(32, 24, 2);
    gpu.fill(texture.Get(), 0, 0xffff0000);
    gpu.fill(texture.Get(), 1, 0xff0000ff);
    auto input = source(texture.Get(), 20, 16, 1);
    Frame survivor;
    {
        Oran7CaptureFrameConverter converter(gpu.device.Get(), 60);
        auto first = converter.preview(input.get());
        check(first.error.isEmpty() && first.frame, "preview succeeds");
        check(first.frame->width == 20 && first.frame->height == 16, "visible size survives padded allocation");
        check(gpu.read(first.frame.get()) == 0xff0000ff, "preview copies selected array slice");
        Frame clone(av_frame_clone(first.frame.get()));
        auto second = converter.preview(input.get());
        auto third = converter.preview(input.get());
        check(second.frame && third.frame, "three distinct preview leases");
        QElapsedTimer timer;
        timer.start();
        auto dropped = converter.preview(input.get());
        check(!dropped.frame && dropped.error.isEmpty() && timer.elapsed() < 500,
              "full preview pool drops without blocking");
        first.frame.reset();
        check(!converter.preview(input.get()).frame, "clone retains slot lease");
        clone.reset();
        check(bool(converter.preview(input.get()).frame), "last clone release permits reuse");
        auto resized = gpu.texture(48, 32);
        gpu.fill(resized.Get(), 0, 0xff00ff00);
        auto larger = source(resized.Get(), 40, 28);
        auto next = converter.preview(larger.get());
        check(next.frame && gpu.read(next.frame.get()) == 0xff00ff00, "size change creates new pool");
        check(gpu.read(second.frame.get()) == 0xff0000ff, "old size lease is not overwritten");
        survivor = std::move(next.frame);
        input->data[1] = reinterpret_cast<uint8_t*>(intptr_t(2));
        check(!converter.preview(input.get()).error.isEmpty(), "invalid slice rejected");
        check(!converter.preview(nullptr).error.isEmpty(), "invalid input rejected");
    }
    check(gpu.read(survivor.get()) == 0xff00ff00, "frame outlives converter and pool");

    // 用消费者持锁耗尽三槽；与 CPU 租约占满是不同路径。
    Oran7CaptureFrameConverter converter(gpu.device.Get(), 60);
    input->data[1] = nullptr;
    Oran7SoftwareDevice reader;
    std::array<ComPtr<IDXGIKeyedMutex>, 3> locks;
    for (auto& lock : locks)
    {
        auto preview = converter.preview(input.get());
        check(bool(preview.frame), "obtain slot before simulated reader");
        auto* tex = reinterpret_cast<ID3D11Texture2D*>(preview.frame->data[0]);
        ComPtr<IDXGIResource> resource;
        HANDLE handle = nullptr;
        check(SUCCEEDED(tex->QueryInterface(IID_PPV_ARGS(&resource))) && SUCCEEDED(resource->GetSharedHandle(&handle)),
              "obtain shared slot handle");
        ComPtr<ID3D11Texture2D> imported;
        check(SUCCEEDED(reader.device->OpenSharedResource(handle, IID_PPV_ARGS(&imported))) &&
                  SUCCEEDED(imported->QueryInterface(IID_PPV_ARGS(&lock))) && lock->AcquireSync(0, 0) == S_OK,
              "foreign simulated reader owns keyed mutex");
    }
    QElapsedTimer timer;
    timer.start();
    auto busy = converter.preview(input.get());
    check(!busy.frame && busy.error.isEmpty() && timer.elapsed() < 500, "GPU busy skips preview without waiting");
    for (auto& lock : locks)
        check(lock->ReleaseSync(0) == S_OK, "release simulated reader");
    check(bool(converter.preview(input.get()).frame), "preview resumes after GPU reader");
}
static void recordingChecks(Oran7SoftwareDevice& gpu)
{
    // WARP 没有 FFmpeg 所需视频接口：仅替换下载边界，其余回退走生产实现。
    Frame downloaded(av_frame_alloc());
    downloaded->format = AV_PIX_FMT_BGRA;
    downloaded->width = 20;
    downloaded->height = 16;
    check(av_frame_get_buffer(downloaded.get(), 32) >= 0, "allocate synthetic downloaded frame");
    for (int y = 0; y < downloaded->height; ++y)
        std::memset(downloaded->data[0] + y * downloaded->linesize[0], 255, downloaded->width * 4);
    auto texture = gpu.texture(32, 24, 2);
    gpu.fill(texture.Get(), 0, 0xff000000);
    gpu.fill(texture.Get(), 1, 0xffffffff);
    auto input = source(texture.Get(), 20, 16, 1);
    input->opaque = downloaded.get();
    input->pts = 12345;
    // 模拟没有 FFmpeg hw_frames_ctx 的窗口 Surface，使用真实的软件 D3D11 设备回读。
    Oran7CaptureFrameConverter windowConverter(gpu.device.Get(), 60);
    const auto windowOutput = windowConverter.recording(input.get(), 16, 12);
    check(windowOutput && windowOutput->data[0][0] >= 230 && windowOutput->data[1][0] >= 125 &&
              windowOutput->data[1][0] <= 131, "external window surface encodes the correct padded texture slice");
    auto resizedWindow = source(texture.Get(), 26, 20, 0);
    const auto resizedOutput = windowConverter.recording(resizedWindow.get(), 18, 14);
    check(resizedOutput && resizedOutput->width == 18 && resizedOutput->height == 14 && resizedOutput->data[0][0] <= 18,
          "external window readback follows new visible dimensions");
    // 无 VideoDevice 的转换器必走下载 + swscale 回退。
    Oran7CaptureFrameConverter converter(nullptr, 60,
                                         [](AVFrame* destination, const AVFrame* hardware, int)
                                         {
                                             check(intptr_t(hardware->data[1]) == 1 && hardware->width == 20 &&
                                                       hardware->height == 16,
                                                   "fallback downloader receives complete source frame and slice");
                                             return av_frame_ref(destination, static_cast<AVFrame*>(hardware->opaque));
                                         });
    auto output = converter.recording(input.get(), 16, 12);
    check(output && output->format == AV_PIX_FMT_NV12 && output->width == 16 && output->height == 12,
          "CPU fallback converts and scales to NV12");
    check(output->data[0][0] >= 230 && output->data[1][0] >= 125 && output->data[1][0] <= 131,
          "CPU fallback converts downloaded white pixels to limited range");
    check(output->pts == 12345 && output->color_range == AVCOL_RANGE_MPEG && output->colorspace == AVCOL_SPC_BT709,
          "recording timing and SDR color metadata retained");
    const auto luma = [](const AVFrame* frame, int x, int y) {
        return frame->data[0][y * frame->linesize[0] + x];
    };
    Oran7CaptureComposition scene{true, false, 0.25, 0.25, 0.5, 0.5, 1};
    const auto small = converter.recording(input.get(), 16, 12, scene);
    check(small && small->width == 16 && small->height == 12 && luma(small.get(), 4, 3) >= 230 &&
              luma(small.get(), 10, 3) == 16 && luma(small.get(), 4, 9) == 16 &&
              small->data[1][10] == 128, "composition encodes right and bottom black space into the fixed output");
    for (int y = 0; y < downloaded->height; ++y)
        std::memset(downloaded->data[0] + y * downloaded->linesize[0], 0, 10 * 4);
    scene.centerX = 0.0;
    const auto cropped = converter.recording(input.get(), 16, 12, scene);
    check(cropped && luma(cropped.get(), 1, 3) >= 230 && luma(cropped.get(), 5, 3) == 16,
          "left overflow crops the source rather than squeezing it into view");
    for (int y = 0; y < downloaded->height; ++y)
        std::memset(downloaded->data[0] + y * downloaded->linesize[0], 255, downloaded->width * 4);
    scene.centerY = -2.0;
    const auto offscreen = converter.recording(input.get(), 16, 12, scene);
    check(offscreen && luma(offscreen.get(), 8, 6) == 16, "fully cropped composition is a valid black output frame");

    // 四个亮度明显不同的象限，可区分旋转方向、镜像和裁剪坐标。
    for (int y = 0; y < downloaded->height; ++y)
    {
        auto* row = downloaded->data[0] + y * downloaded->linesize[0];
        std::memset(row, y < 8 ? 25 : 156, 10 * 4);
        std::memset(row + 10 * 4, y < 8 ? 78 : 239, 10 * 4);
    }
    scene = {true, false};
    const auto quadrants = [&](const Frame& frame) {
        check(bool(frame), "transformed NV12 frame is available");
        return std::array{luma(frame.get(), 2, 2), luma(frame.get(), 13, 2),
                          luma(frame.get(), 2, 9), luma(frame.get(), 13, 9)};
    };
    const auto base = quadrants(converter.recording(input.get(), 16, 12, scene));
    scene.quarterTurns = 3;
    check(quadrants(converter.recording(input.get(), 16, 12, scene)) ==
              std::array{base[1], base[3], base[0], base[2]}, "counterclockwise rotation is encoded in the fixed frame");
    scene.mirrored = true;
    check(quadrants(converter.recording(input.get(), 16, 12, scene)) ==
              std::array{base[3], base[1], base[2], base[0]}, "mirror flips horizontal coordinates after rotation");
    scene.crop = QRectF(0, 0, 0.5, 1);
    check(quadrants(converter.recording(input.get(), 16, 12, scene)) ==
              std::array{base[3], base[3], base[2], base[2]}, "source crop follows the rotated and mirrored editor axes");
    scene.removed = true;
    const auto blank = converter.recording(input.get(), 16, 12, scene);
    check(blank && luma(blank.get(), 8, 6) == 16 && blank->data[1][8] == 128,
          "removed source keeps the encoder running with black frames");
    for (int y = 0; y < downloaded->height; ++y)
        std::memset(downloaded->data[0] + y * downloaded->linesize[0], 255, downloaded->width * 4);

    output->data[0][0] = 101;
    auto another = converter.recording(input.get(), 16, 12);
    check(another && another->data[0] != output->data[0] && output->data[0][0] == 101,
          "pooled buffers cannot overwrite queued recording frames");
    auto* reusable = another->data[0];
    another.reset();
    another = converter.recording(input.get(), 16, 12);
    check(another && another->data[0] == reusable, "released NV12 storage is reused without per-frame allocation");
    converter.beginRecording();
    check(bool(converter.recording(input.get(), 20, 16)), "new recording and target size reuse safely");
    check(output->data[0][0] == 101, "old-size frame survives buffer pool replacement");
    converter.endRecording();
    check(output->data[0][0] == 101 && another->data[0][0] >= 230,
          "ending recording releases idle pool without invalidating queued frames");
    check(!converter.recording(nullptr, 16, 12), "invalid recording frame rejected");
    // 在预览槽位占满时，录制仍从原始帧转换。
    Oran7CaptureFrameConverter preview(gpu.device.Get(), 60);
    std::array<Frame, 3> leases;
    for (auto& lease : leases)
        lease = std::move(preview.preview(input.get()).frame);
    check(!preview.preview(input.get()).frame && converter.recording(input.get(), 16, 12),
          "preview backpressure does not consume or block original recording source");
    Frame survivor;
    {
        Oran7CaptureFrameConverter temporary(
            nullptr, 240, [](AVFrame* destination, const AVFrame* hardware, int)
            { return av_frame_ref(destination, static_cast<AVFrame*>(hardware->opaque)); });
        survivor = temporary.recording(input.get(), 16, 12);
    }
    check(survivor && survivor->data[0][0] >= 230, "pooled frame remains valid after converter destruction");
}
static UINT timerBegins = 0, timerEnds = 0;
static UINT WINAPI beginTimer(UINT period)
{
    ++timerBegins;
    return period == 1 ? 0 : 1;
}
static UINT WINAPI endTimer(UINT period)
{
    ++timerEnds;
    return period == 1 ? 0 : 1;
}
static UINT WINAPI failTimer(UINT)
{
    ++timerBegins;
    return 1;
}
static void timerChecks()
{
    {
        Oran7CaptureTimerPeriod timer(false, beginTimer, endTimer);
        check(!timer.active(), "disabled timer does not activate");
    }
    check(timerBegins == 0 && timerEnds == 0, "normal frame rate makes no timer request");
    {
        Oran7CaptureTimerPeriod timer(true, beginTimer, endTimer);
        check(timer.active(), "high frame rate requests 1ms period");
    }
    check(timerBegins == 1 && timerEnds == 1, "successful request released exactly once");
    {
        Oran7CaptureTimerPeriod timer(true, failTimer, endTimer);
        check(!timer.active(), "failed timer request is inactive");
    }
    check(timerBegins == 2 && timerEnds == 1, "failed timer request does not call timeEndPeriod");
    {
        Oran7CaptureTimerPeriod timer(true, beginTimer, nullptr);
    }
    check(timerBegins == 2 && timerEnds == 1, "missing end operation cannot leave an unmatched request");
}
static void workerChecks()
{
    for (bool cancelFirst : {false, true})
    {
        QThread thread;
        // 空提交器使 start 在创建 DDA/设备之前失败；不抓取真实桌面。
        auto* worker = new Oran7DesktopCaptureWorker({}, 0, true, 60);
        auto feed = worker->recordingFeed();
        QSignalSpy errors(worker, &Oran7DesktopCaptureWorker::errorOccurred);
        QSignalSpy started(worker, &Oran7DesktopCaptureWorker::started);
        std::atomic_bool destroyedInWorker{false};
        QObject::connect(worker, &QObject::destroyed, [&] { destroyedInWorker = QThread::currentThread() == &thread; });
        if (cancelFirst)
            worker->stop();
        worker->moveToThread(&thread);
        QObject::connect(&thread, &QThread::started, worker,
                         [worker, &thread]
                         {
                             worker->start();
                             thread.quit();
                         });
        QObject::connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
        thread.start();
        check(thread.wait(5000), "worker startup failure/cancellation terminates");
        check(destroyedInWorker && !feed->snapshot().alive, "worker destroyed in capture thread and closes feed");
        check(started.isEmpty() && errors.size() == (cancelFirst ? 0 : 1),
              "startup error and early cancellation separated");
    }
}
// 使用真实过滤图、FFmpeg 设备引用和 WARP 上下文，单独验证退役，不创建 DDA 源。
struct Oran7CaptureWorkerProbe
{
    static AVFilterGraph* graph(Oran7DesktopCaptureWorker& worker)
    {
        return worker.allocateGraph() ? worker.m_graph.get() : nullptr;
    }
    static void device(Oran7DesktopCaptureWorker& worker, AVBufferRef* device) { worker.m_hwdev.reset(device); }
    static void sink(Oran7DesktopCaptureWorker& worker, AVFilterContext* sink) { worker.m_sink = sink; }
    static Frame convert(Oran7DesktopCaptureWorker& worker, ID3D11Device* device, AVFrame* input)
    {
        worker.m_converter = std::make_unique<Oran7CaptureFrameConverter>(device, 60);
        worker.m_outputRouter = std::make_unique<Oran7CaptureOutputRouter>(device, worker.recordingFeed());
        auto preview = worker.m_converter->preview(input);
        check(bool(preview.frame), "capture creates a real shared preview texture before retirement");
        return std::move(preview.frame);
    }
    static void retire(Oran7DesktopCaptureWorker& worker) { worker.cleanup(); }
    static void run(Oran7DesktopCaptureWorker& worker) { worker.grabLoop(); }
};
// 与 FFmpeg 引用计数分开观察原生设备销毁，避免仅检查 AVBuffer 释放而漏掉 COM 引用。
class Oran7NativeDeviceProbe final : public IUnknown
{
  public:
    explicit Oran7NativeDeviceProbe(std::atomic_int& destroyed) : m_destroyed(destroyed) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** output) override
    {
        if (!output)
            return E_POINTER;
        *output = nullptr;
        if (id != IID_IUnknown)
            return E_NOINTERFACE;
        *output = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const auto refs = --m_refs;
        if (!refs)
        {
            ++m_destroyed;
            delete this;
        }
        return refs;
    }

  private:
    std::atomic_ulong m_refs{1};
    std::atomic_int& m_destroyed;
};
static void nativeDeviceRetirementChecks()
{
    constexpr GUID marker{0xb2c8b278, 0xc399, 0x456a, {0xbb, 0x0e, 0x21, 0x87, 0xdf, 0x8e, 0x42, 0x19}};
    std::atomic_int destroyed{0};
    Oran7SoftwareDevice consumer;
    auto destination = consumer.texture(32, 24);
    for (int i = 0; i < 3; ++i)
    {
        {
            Oran7SoftwareDevice gpu;
            auto* probe = new Oran7NativeDeviceProbe(destroyed);
            check(SUCCEEDED(gpu.device->SetPrivateDataInterface(marker, probe)), "observe native device destruction");
            probe->Release();
            Oran7DesktopCaptureWorker worker({}, 0, true, 60);
            auto* ref = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
            check(bool(ref), "allocate native retirement fixture");
            auto* hw = reinterpret_cast<AVHWDeviceContext*>(ref->data);
            auto* d3d = reinterpret_cast<AVD3D11VADeviceContext*>(hw->hwctx);
            d3d->device = gpu.device.Get();
            d3d->device->AddRef();
            d3d->device->GetImmediateContext(&d3d->device_context);
            Oran7CaptureWorkerProbe::device(worker, ref);
            auto texture = gpu.texture(32, 24);
            gpu.fill(texture.Get(), 0, 0xff0000ff);
            auto input = source(texture.Get(), 32, 24);
            auto preview = Oran7CaptureWorkerProbe::convert(worker, gpu.device.Get(), input.get());
            auto* previewTexture = reinterpret_cast<ID3D11Texture2D*>(preview->data[0]);
            ComPtr<IDXGIResource> resource;
            HANDLE handle = nullptr;
            check(SUCCEEDED(previewTexture->QueryInterface(IID_PPV_ARGS(&resource))) &&
                      SUCCEEDED(resource->GetSharedHandle(&handle)),
                  "open real capture shared resource handle");
            ComPtr<ID3D11Texture2D> opened;
            check(SUCCEEDED(consumer.device->OpenSharedResource(handle, IID_PPV_ARGS(&opened))),
                  "preview consumer imports producer resource on another device");
            ComPtr<IDXGIKeyedMutex> read;
            check(SUCCEEDED(opened.As(&read)) && read->AcquireSync(0, 0) == S_OK,
                  "preview consumer acquires cross-device GPU lease");
            consumer.context->CopyResource(destination.Get(), opened.Get());
            consumer.context->Flush();
            check(read->ReleaseSync(0) == S_OK, "preview consumer releases cross-device GPU lease");
            read.Reset();
            opened.Reset();
            resource.Reset();
            preview.reset();
            worker.recordingFeed()->publish(32, 24, ref);
            Oran7CaptureWorkerProbe::retire(worker);
        }
        for (int n = 0; n < 100 && destroyed != i + 1; ++n)
            QTest::qWait(2);
        check(destroyed == i + 1,
              "native device is actually destroyed after capture and cross-device preview leases retire");
    }
}
static void retirementChecks(Oran7SoftwareDevice& gpu)
{
    int devicesFreed = 0;
    for (int i = 0; i < 12; ++i)
    {
        Oran7DesktopCaptureWorker worker({}, 0, true, 60);
        auto* graph = Oran7CaptureWorkerProbe::graph(worker);
        check(graph && graph->nb_threads == 1, "capture graph disables unused CPU slice thread pool");
        AVFilterContext *source = nullptr, *sink = nullptr;
        check(avfilter_graph_create_filter(&source, avfilter_get_by_name("buffer"), "source",
                                           "video_size=16x16:pix_fmt=bgra:time_base=1/60:pixel_aspect=1/1", nullptr,
                                           graph) >= 0 &&
                  avfilter_graph_create_filter(&sink, avfilter_get_by_name("buffersink"), "sink", nullptr, nullptr,
                                               graph) >= 0 &&
                  avfilter_link(source, 0, sink, 0) >= 0 && avfilter_graph_config(graph, nullptr) >= 0,
              "configure synthetic filter graph without desktop capture");
        check(graph->nb_threads == 1 && graph->thread_type == 0,
              "first filter initialization does not restore automatic thread creation");
        Oran7CaptureWorkerProbe::sink(worker, sink);
        auto* ref = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
        check(bool(ref), "allocate synthetic capture device context");
        auto* hw = reinterpret_cast<AVHWDeviceContext*>(ref->data);
        auto* d3d = reinterpret_cast<AVD3D11VADeviceContext*>(hw->hwctx);
        d3d->device = gpu.device.Get();
        d3d->device->AddRef();
        // WARP 不提供视频解码接口；只装入本检查需要的设备/上下文，不初始化硬件解码器。
        d3d->device->GetImmediateContext(&d3d->device_context);
        check(bool(d3d->device_context), "wrap WARP context without requiring hardware video decoding");
        hw->user_opaque = &devicesFreed;
        hw->free = [](AVHWDeviceContext* value) { ++*static_cast<int*>(value->user_opaque); };
        Oran7CaptureWorkerProbe::device(worker, ref);
        source->hw_device_ctx = av_buffer_ref(ref);
        sink->hw_device_ctx = av_buffer_ref(ref);
        auto feed = worker.recordingFeed();
        feed->publish(16, 16, ref);
        check(av_buffer_get_ref_count(ref) == 4, "source, sink and feed each own one bounded device reference");
        Frame queued(av_frame_alloc());
        queued->format = AV_PIX_FMT_BGRA;
        queued->width = queued->height = 16;
        check(av_frame_get_buffer(queued.get(), 32) >= 0, "allocate synthetic pending frame");
        queued->hw_frames_ctx = av_hwframe_ctx_alloc(ref);
        check(bool(queued->hw_frames_ctx), "pending frame retains the capture device through a hardware frame context");
        check(av_buffersrc_add_frame_flags(source, queued.get(), AV_BUFFERSRC_FLAG_KEEP_REF) >= 0,
              "queue frame before capture cancellation");
        queued.reset();
        check(avfilter_graph_request_oldest(graph) >= 0, "prime the sink exactly as the capture loop does");
        {
            auto texture = gpu.texture(16, 16);
            ComPtr<ID3D11ShaderResourceView> view;
            check(SUCCEEDED(gpu.device->CreateShaderResourceView(texture.Get(), nullptr, &view)),
                  "create synthetic DDA context binding");
            ID3D11ShaderResourceView* binding = view.Get();
            gpu.context->PSSetShaderResources(0, 1, &binding);
        }
        Oran7CaptureWorkerProbe::retire(worker);
        ComPtr<ID3D11ShaderResourceView> retained;
        gpu.context->PSGetShaderResources(0, 1, &retained);
        check(!retained, "retiring capture clears bound GPU resources on its exclusive context");
        const auto snapshot = feed->snapshot();
        check(!snapshot.alive && !snapshot.device && devicesFreed == i + 1,
              "retirement releases all FFmpeg device references even while the feed object survives");
        Oran7CaptureWorkerProbe::retire(worker);
        check(devicesFreed == i + 1, "repeated cleanup releases a capture device exactly once");
    }
}
static void hardwareFramePoolRetirementChecks()
{
    constexpr GUID marker{0x9915a7c8, 0x44b2, 0x4c9d, {0x8d, 0x3c, 0xf8, 0xa1, 0xe3, 0x55, 0x3a, 0x07}};
    std::atomic_int devicesDestroyed{0};
    int poolsFreed = 0;
    for (int i = 0; i < 12; ++i)
    {
        {
            Oran7SoftwareDevice gpu;
            auto* markerObject = new Oran7NativeDeviceProbe(devicesDestroyed);
            check(SUCCEEDED(gpu.device->SetPrivateDataInterface(marker, markerObject)),
                  "watch device behind real hardware frame pool");
            markerObject->Release();
            std::shared_ptr<Oran7CaptureControl> control;
            int delivered = 0;
            Oran7DesktopCaptureWorker worker(
                [&](AVFrame* frame)
                {
                    av_frame_free(&frame);
                    ++delivered;
                    control->stopRequested.store(true);
                },
                0, true, 60);
            control = worker.control();
            auto* ref = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
            check(bool(ref), "allocate device for real hardware frame pool");
            auto* hw = reinterpret_cast<AVHWDeviceContext*>(ref->data);
            auto* d3d = reinterpret_cast<AVD3D11VADeviceContext*>(hw->hwctx);
            d3d->device = gpu.device.Get();
            d3d->device->AddRef();
            d3d->device->GetImmediateContext(&d3d->device_context);
            Oran7CaptureWorkerProbe::device(worker, ref);
            using Buffer = std::unique_ptr<AVBufferRef, void (*)(AVBufferRef*)>;
            Buffer pool(av_hwframe_ctx_alloc(ref), [](AVBufferRef* value) { av_buffer_unref(&value); });
            check(bool(pool), "allocate real FFmpeg D3D11 frame pool");
            auto* frames = reinterpret_cast<AVHWFramesContext*>(pool->data);
            frames->format = AV_PIX_FMT_D3D11;
            frames->sw_format = AV_PIX_FMT_BGRA;
            frames->width = 32;
            frames->height = 24;
            frames->user_opaque = &poolsFreed;
            frames->free = [](AVHWFramesContext* value) { ++*static_cast<int*>(value->user_opaque); };
            reinterpret_cast<AVD3D11VAFramesContext*>(frames->hwctx)->BindFlags = D3D11_BIND_RENDER_TARGET;
            check(av_hwframe_ctx_init(pool.get()) >= 0, "initialize hardware frame pool on WARP");
            Frame input(av_frame_alloc());
            check(av_hwframe_get_buffer(pool.get(), input.get(), 0) >= 0, "obtain real hardware source frame");
            gpu.fill(reinterpret_cast<ID3D11Texture2D*>(input->data[0]), 0, 0xff00ff00);
            Oran7CaptureWorkerProbe::convert(worker, gpu.device.Get(), input.get());
            auto* graph = Oran7CaptureWorkerProbe::graph(worker);
            check(bool(graph), "allocate graph for real hardware frame ownership");
            auto* source = avfilter_graph_alloc_filter(graph, avfilter_get_by_name("buffer"), "source");
            auto* parameters = av_buffersrc_parameters_alloc();
            check(source && parameters, "allocate hardware buffer source");
            parameters->format = AV_PIX_FMT_D3D11;
            parameters->width = 32;
            parameters->height = 24;
            parameters->time_base = {1, 60};
            parameters->sample_aspect_ratio = {1, 1};
            parameters->hw_frames_ctx = pool.get(); // parameters_set 保留自己的引用。
            check(av_buffersrc_parameters_set(source, parameters) >= 0 && avfilter_init_str(source, nullptr) >= 0,
                  "configure source with the actual hardware pool");
            av_free(parameters);
            AVFilterContext* sink = nullptr;
            check(avfilter_graph_create_filter(&sink, avfilter_get_by_name("buffersink"), "sink", nullptr, nullptr,
                                               graph) >= 0 &&
                      avfilter_link(source, 0, sink, 0) >= 0 && avfilter_graph_config(graph, nullptr) >= 0,
                  "configure hardware source to sink without desktop capture");
            Oran7CaptureWorkerProbe::sink(worker, sink);
            check(av_buffersrc_add_frame_flags(source, input.get(), AV_BUFFERSRC_FLAG_KEEP_REF) >= 0,
                  "queue real hardware frame before stopping");
            input.reset();
            pool.reset();
            if (i % 3 == 0)
                check(avfilter_graph_request_oldest(graph) >= 0,
                      "reproduce stop immediately after legacy PEEK prefetch");
            else if (i % 3 == 2)
            {
                Oran7CaptureWorkerProbe::run(worker);
                check(delivered == 1, "production loop pulls directly into an owned frame and stops after preview");
            }
            Oran7CaptureWorkerProbe::retire(worker);
            check(poolsFreed == i + 1, "stopped graph releases the hardware pool including its last prefetched frame");
        }
        check(devicesDestroyed == i + 1, "each add-clear cycle actually destroys its native device");
    }
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    timerChecks();
    Oran7SoftwareDevice gpu;
    previewChecks(gpu);
    recordingChecks(gpu);
    workerChecks();
    retirementChecks(gpu);
    nativeDeviceRetirementChecks();
    hardwareFramePoolRetirementChecks();
    std::printf("PASS: %d capture conversion/lifetime checks; WARP only, no desktop capture.\n", checks);
    std::printf("Hardware acceptance pending: VideoProcessor NV12/P010/RGBA, FFmpeg hardware download and recording "
                "throughput.\n");
}
