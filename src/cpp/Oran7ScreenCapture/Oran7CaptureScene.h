#pragma once

#include "Oran7CaptureComposition.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

extern "C"
{
#include <libavutil/frame.h>
}

// 辅助显示器最多保留一帧 NV12。源停用时，旧线程不能重新写入已退役的邮箱。
class Oran7SceneFrameMailbox
{
  public:
    void submit(std::shared_ptr<AVFrame> frame)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_closed)
            m_frame = std::move(frame);
    }
    std::shared_ptr<AVFrame> latest() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_frame;
    }
    void close()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_closed = true;
        m_frame.reset();
    }

  private:
    mutable std::mutex m_mutex;
    std::shared_ptr<AVFrame> m_frame;
    bool m_closed = false;
};

// 同一显示器只采集一次，帧率较低的消费者沿用上一帧。
class Oran7CaptureFramePacer
{
  public:
    bool take(int fps, int64_t nowUs)
    {
        if (fps <= 0)
            return true;
        if (m_nextUs && nowUs + 1000 < m_nextUs)
            return false;
        const auto period = (1000000 + fps / 2) / fps;
        m_nextUs = m_nextUs && nowUs - m_nextUs < period ? m_nextUs + period : nowUs + period;
        return true;
    }

  private:
    int64_t m_nextUs = 0;
};

// 预览消费者持有独立帧头，共用纹理租约。
class Oran7CapturePreviewFanout
{
  public:
    using Consumer = std::function<void(AVFrame*)>;

    void setConsumer(int layerId, Consumer submit, int fps = 0)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (submit)
        {
            auto& entry = m_consumers[layerId];
            if (entry.fps != fps)
                entry.pacer = {};
            entry.submit = std::move(submit);
            entry.fps = fps;
        }
        else
            m_consumers.erase(layerId);
    }
    void submit(AVFrame* frame)
    {
        if (!frame)
            return;
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto nowUs = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        for (auto it = m_consumers.begin(); it != m_consumers.end(); ++it)
        {
            auto& consumer = it->second;
            if (!consumer.pacer.take(consumer.fps, nowUs))
                continue;
            if (std::next(it) == m_consumers.end())
            {
                consumer.submit(frame);
                return;
            }
            if (auto* copy = av_frame_clone(frame))
                consumer.submit(copy);
        }
        av_frame_free(&frame);
    }

  private:
    std::mutex m_mutex;
    struct Oran7PreviewConsumer
    {
        Consumer submit;
        int fps = 0;
        Oran7CaptureFramePacer pacer;
    };
    std::map<int, Oran7PreviewConsumer> m_consumers;
};

class Oran7CaptureScene
{
  public:
    struct Layer
    {
        Oran7CaptureComposition composition;
        std::shared_ptr<Oran7SceneFrameMailbox> frames;
        bool primary = false;
        bool image = false; // 静态图像邮箱保存预乘 Alpha 的 BGRA。
        int id = 0;
        int fps = 0; // 共享桌面源上的单层采样率，0 表示不额外限帧。
    };
    void setLayers(std::vector<Layer> layers)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_layers = std::move(layers);
    }
    std::vector<Layer> layers() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_layers;
    }
    std::atomic_bool outputActive{false};

  private:
    mutable std::mutex m_mutex;
    std::vector<Layer> m_layers;
};
