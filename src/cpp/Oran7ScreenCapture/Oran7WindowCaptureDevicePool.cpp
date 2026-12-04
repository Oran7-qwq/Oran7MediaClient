#include "Oran7WindowCaptureDevicePool.h"

Oran7CaptureDevice::~Oran7CaptureDevice()
{
    const auto guard = lock();
    if (m_context)
    {
        // 只有最后一个窗口/转换器释放租约时才清理，不能破坏其它仍运行的窗口源。
        m_context->ClearState();
        m_context->Flush();
    }
}

std::shared_ptr<Oran7CaptureDevice> Oran7WindowCaptureDevicePool::acquire(uint64_t adapter, const Factory& create)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto it = m_devices.begin(); it != m_devices.end();)
        if (it->second.expired())
            it = m_devices.erase(it);
        else
            ++it;
    if (const auto found = m_devices.find(adapter); found != m_devices.end())
        if (auto device = found->second.lock(); device && SUCCEEDED(device->m_device->GetDeviceRemovedReason()))
            return device;
    auto device = std::make_shared<Oran7CaptureDevice>();
    if (!create || FAILED(create(device->m_device.GetAddressOf(), device->m_context.GetAddressOf())) ||
        !device->m_device || !device->m_context)
        return {};
    if (SUCCEEDED(device->m_context.As(&device->m_multithread)))
    {
        device->m_multithread->SetMultithreadProtected(TRUE);
        m_devices[adapter] = device;
    }
    // 不支持保护的设备沿用每源独立创建，不把不安全的上下文交给多个线程。
    return device;
}

std::shared_ptr<Oran7CaptureDevice> Oran7WindowCaptureDevicePool::acquireDefault()
{
    // 保留原路径由 Windows 选择进程默认显卡的行为，不以枚举序号覆盖用户的显卡偏好。
    // 当前所有窗口源都使用这一默认显卡；0 是其保留的设备组键。
    static Oran7WindowCaptureDevicePool pool;
    return pool.acquire(0,
                        [](ID3D11Device** device, ID3D11DeviceContext** context)
                        {
                            return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                                     D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                                     device, nullptr, context);
                        });
}
