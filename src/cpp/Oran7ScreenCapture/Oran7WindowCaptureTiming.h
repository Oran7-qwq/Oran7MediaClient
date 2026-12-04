#pragma once

#include "Oran7WindowCaptureAbi.h"
#include <wrl/client.h>

class Oran7WindowCaptureTiming
{
  public:
    static HRESULT removeSystemFrameLimit(IUnknown* session)
    {
        if (!session)
            return E_POINTER;
        Microsoft::WRL::ComPtr<Oran7WindowCaptureAbi::SessionUpdateInterval> interval;
        const auto result = session->QueryInterface(Oran7WindowCaptureAbi::updateIntervalId,
                                                    reinterpret_cast<void**>(interval.GetAddressOf()));
        if (FAILED(result))
            return result;
        // 不叠加系统默认的更新间隔。实际取帧上限仍由 worker 的 m_fps 控制，
        // 避免系统与取帧循环双重限速；没有新画面时不复制帧充数。
        return interval->put_MinUpdateInterval({0});
    }
};
