#pragma once
#include "Oran7CaptureComposition.h"
#include <QString>
#include <memory>
#include <d3d11.h>
extern "C"
{
#include <libavutil/frame.h>
}

class Oran7CaptureDevice;
// 单个采集线程独占的转换资源，不持 QObject、界面或编码器，不参与启停状态管理。
class Oran7CaptureFrameConverter
{
  public:
    struct Oran7FrameDeleter
    {
        void operator()(AVFrame* frame) const { av_frame_free(&frame); }
    };
    using Frame = std::unique_ptr<AVFrame, Oran7FrameDeleter>;
    struct Oran7PreviewResult
    {
        Frame frame;
        QString error;
        bool invalidated = false;
    };
    // FFmpeg 硬件下载与外部 BGRA 纹理回读共用转换链路；离线检查可替换下载边界。
    using FrameTransfer = int (*)(AVFrame*, const AVFrame*, int);
    // 窗口共享设备租约覆盖本转换器；仅 GPU 事务加锁，CPU 缩放和等待新帧不占共享上下文。
    explicit Oran7CaptureFrameConverter(ID3D11Device* device, int fps, FrameTransfer download = nullptr,
                                       std::shared_ptr<Oran7CaptureDevice> deviceLease = {});
    ~Oran7CaptureFrameConverter();
    Oran7CaptureFrameConverter(const Oran7CaptureFrameConverter&) = delete;
    Oran7CaptureFrameConverter& operator=(const Oran7CaptureFrameConverter&) = delete;
    // 空帧且无错误表示预览忙/不支持；不影响随后对原始帧的录制转换。
    Oran7PreviewResult preview(const AVFrame* source);
    Frame recording(const AVFrame* source, int width, int height, const Oran7CaptureComposition& composition = {});
    void beginRecording(); // 新录制重新尝试 GPU 转换。
    void endRecording(); // 归还空闲软件缓冲，编码器持有的在途帧自行延寿。
  private:
    struct Oran7Resources;
    std::unique_ptr<Oran7Resources> m_impl;
};
