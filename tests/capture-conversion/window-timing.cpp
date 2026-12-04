#include "Oran7WindowCaptureTiming.h"
#include <QDebug>
#include <cstdlib>

namespace Wgc = Oran7WindowCaptureAbi;

namespace
{
int checks = 0;
void check(bool condition, const char* message)
{
    if (!condition)
    {
        qCritical() << message;
        std::exit(1);
    }
    ++checks;
}

// 仅使用替身 WinRT 会话，不创建窗口、GPU 设备或真实采集。
class Oran7SessionProbe final : public Wgc::SessionUpdateInterval
{
  public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override
    {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (id == Wgc::updateIntervalId && FAILED(queryResult))
            return queryResult;
        if (id != Wgc::updateIntervalId && id != __uuidof(IInspectable) && id != IID_IUnknown)
            return E_NOINTERFACE;
        *result = static_cast<Wgc::SessionUpdateInterval*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override { return --references; }
    HRESULT STDMETHODCALLTYPE GetIids(ULONG*, IID**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetTrustLevel(TrustLevel*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_MinUpdateInterval(Wgc::TimeSpan* value) override
    {
        ++gets;
        *value = current;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_MinUpdateInterval(Wgc::TimeSpan value) override
    {
        ++sets;
        if (SUCCEEDED(setResult))
            current = value;
        return setResult;
    }
    ULONG references = 1;
    int sets = 0;
    int gets = 0;
    Wgc::TimeSpan current{166667};
    HRESULT queryResult = S_OK;
    HRESULT setResult = S_OK;
};
} // namespace

int main()
{
    static_assert(sizeof(Wgc::TimeSpan) == sizeof(INT64));
    Oran7SessionProbe supported;
    check(Oran7WindowCaptureTiming::removeSystemFrameLimit(&supported) == S_OK, "支持接口的会话可解除系统更新间隔");
    check(supported.current.duration == 0 && supported.sets == 1 && supported.gets == 0,
          "正确调用写入槽位，移除约 60 FPS 默认间隔");
    check(supported.references == 1, "临时接口查询释放引用");

    Oran7SessionProbe legacy;
    legacy.queryResult = E_NOINTERFACE;
    check(Oran7WindowCaptureTiming::removeSystemFrameLimit(&legacy) == E_NOINTERFACE,
          "旧系统明确返回接口不支持，交给 worker 继续兼容采集");
    check(legacy.sets == 0 && legacy.references == 1 && legacy.current.duration == 166667,
          "旧系统不调用缺失接口，不改变默认值或残留引用");

    Oran7SessionProbe denied;
    denied.setResult = E_ACCESSDENIED;
    check(Oran7WindowCaptureTiming::removeSystemFrameLimit(&denied) == E_ACCESSDENIED,
          "系统拒绝设置时保留 HRESULT 供 worker 记录后继续采集");
    check(denied.references == 1 && denied.current.duration == 166667, "设置失败同样释放接口");

    Oran7SessionProbe failedQuery;
    failedQuery.queryResult = E_FAIL;
    check(Oran7WindowCaptureTiming::removeSystemFrameLimit(&failedQuery) == E_FAIL && failedQuery.sets == 0,
          "其它接口查询失败不调用无效槽位");
    check(Oran7WindowCaptureTiming::removeSystemFrameLimit(nullptr) == E_POINTER, "拒绝空会话");

    qInfo() << "窗口采集更新间隔离线检查通过：" << checks;
    return 0;
}
