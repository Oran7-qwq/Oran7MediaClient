#pragma once
#include <atomic>

// GUI 与采集线程只共享取消、诊断与桌面采集帧率意图。
struct Oran7CaptureControl
{
    std::atomic_bool stopRequested{false};
    std::atomic_bool debugLog{false};
    std::atomic_int desktopFps{0}; // 0 使用创建会话时的帧率。
};
