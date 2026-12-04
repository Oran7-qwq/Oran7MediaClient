#pragma once
#include <d3d11_4.h>
#include <wrl/client.h>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

// 与 WinRT 内部的 D3D11 多线程保护使用同一把锁，保证一组 GPU 命令不被插入。
class Oran7CaptureContextGuard
{
  public:
    explicit Oran7CaptureContextGuard(ID3D11Multithread* control = nullptr) : m_control(control)
    {
        if (m_control)
            m_control->Enter();
    }
    ~Oran7CaptureContextGuard()
    {
        if (m_control)
            m_control->Leave();
    }
    Oran7CaptureContextGuard(Oran7CaptureContextGuard&&) = default;
    Oran7CaptureContextGuard(const Oran7CaptureContextGuard&) = delete;
    Oran7CaptureContextGuard& operator=(const Oran7CaptureContextGuard&) = delete;

  private:
    Microsoft::WRL::ComPtr<ID3D11Multithread> m_control;
};

class Oran7CaptureDevice
{
  public:
    Oran7CaptureDevice() = default;
    ~Oran7CaptureDevice();
    Oran7CaptureDevice(const Oran7CaptureDevice&) = delete;
    Oran7CaptureDevice& operator=(const Oran7CaptureDevice&) = delete;
    const auto& device() const { return m_device; }
    const auto& context() const { return m_context; }
    Oran7CaptureContextGuard lock() const { return Oran7CaptureContextGuard(m_multithread.Get()); }

  private:
    friend class Oran7WindowCaptureDevicePool;
    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<ID3D11Multithread> m_multithread;
};

// 只缓存弱引用。窗口会话和转换器共同持有租约，最后一个使用者退出后立即归还设备。
// DDA 的过滤图和 Qt 渲染上下文保持独立，不进入这个窗口采集池。
class Oran7WindowCaptureDevicePool
{
  public:
    using Factory = std::function<HRESULT(ID3D11Device**, ID3D11DeviceContext**)>;
    std::shared_ptr<Oran7CaptureDevice> acquire(uint64_t adapter, const Factory& create);
    static std::shared_ptr<Oran7CaptureDevice> acquireDefault();

  private:
    std::mutex m_mutex;
    std::map<uint64_t, std::weak_ptr<Oran7CaptureDevice>> m_devices;
};
