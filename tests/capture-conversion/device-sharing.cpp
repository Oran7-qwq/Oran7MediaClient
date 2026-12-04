#include "Oran7WindowCaptureDevicePool.h"
#include "Oran7CaptureFrameConverter.h"
#include <QCoreApplication>
#include <QTest>
#include <atomic>
#include <array>
#include <thread>
#include <vector>
#include <cstdio>
#include <cstdlib>

using Microsoft::WRL::ComPtr;
using Frame = Oran7CaptureFrameConverter::Frame;
static int checks = 0;
static void check(bool value, const char* message)
{
    if (!value)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
    ++checks;
}

class Oran7SharedDeviceProbe final : public IUnknown
{
  public:
    explicit Oran7SharedDeviceProbe(std::atomic_int& destroyed) : m_destroyed(destroyed) {}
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

static uint32_t readPreview(const std::shared_ptr<Oran7CaptureDevice>& device, const AVFrame* frame)
{
    const auto guard = device->lock();
    auto* texture = reinterpret_cast<ID3D11Texture2D*>(frame->data[0]);
    ComPtr<IDXGIKeyedMutex> mutex;
    check(SUCCEEDED(texture->QueryInterface(IID_PPV_ARGS(&mutex))) && mutex->AcquireSync(0, 0) == S_OK,
          "shared preview texture is ready for reading");
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    desc.BindFlags = desc.MiscFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    check(SUCCEEDED(device->device()->CreateTexture2D(&desc, nullptr, &staging)), "create preview readback");
    device->context()->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(SUCCEEDED(device->context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read preview pixels");
    const auto color = *static_cast<uint32_t*>(mapped.pData);
    device->context()->Unmap(staging.Get(), 0);
    device->context()->Flush();
    check(mutex->ReleaseSync(0) == S_OK, "release preview readback lease");
    return color;
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    Oran7WindowCaptureDevicePool pool;
    std::atomic_int creations{0}, destroyed{0};
    constexpr GUID marker{0x2ac8fa83, 0xa0b3, 0x426a, {0xa1, 0xdc, 0x72, 0xf1, 0x45, 0x16, 0x6e, 0x99}};
    const Oran7WindowCaptureDevicePool::Factory factory = [&](ID3D11Device** device, ID3D11DeviceContext** context)
    {
        ++creations;
        const auto hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                          nullptr, 0, D3D11_SDK_VERSION, device, nullptr, context);
        if (SUCCEEDED(hr))
        {
            auto* probe = new Oran7SharedDeviceProbe(destroyed);
            const auto observed = (*device)->SetPrivateDataInterface(marker, probe);
            probe->Release();
            return observed;
        }
        return hr;
    };
    std::array<std::shared_ptr<Oran7CaptureDevice>, 8> leases;
    std::vector<std::thread> workers;
    std::atomic_bool go{false};
    for (size_t i = 0; i < leases.size(); ++i)
        workers.emplace_back(
            [&, i]
            {
                while (!go.load())
                    std::this_thread::yield();
                leases[i] = pool.acquire(1, factory);
            });
    go = true;
    for (auto& worker : workers)
        worker.join();
    workers.clear();
    check(creations == 1 && leases[0], "concurrent first use creates one device per adapter");
    for (const auto& lease : leases)
        check(lease == leases[0], "all window sources share the same device lease");
    ComPtr<ID3D11Multithread> protectedContext;
    check(SUCCEEDED(leases[0]->context().As(&protectedContext)) && protectedContext->GetMultithreadProtected(),
          "shared immediate context enables native multithread protection");
    protectedContext.Reset();

    std::atomic_int active{0};
    std::atomic_bool overlap{false};
    for (const auto& lease : leases)
        workers.emplace_back(
            [&, lease]
            {
                for (int i = 0; i < 200; ++i)
                {
                    const auto guard = lease->lock();
                    if (++active != 1)
                        overlap = true;
                    std::this_thread::yield();
                    --active;
                }
            });
    for (auto& worker : workers)
        worker.join();
    workers.clear();
    check(!overlap && active == 0, "GPU command transactions cannot overlap across window workers");

    std::array<Frame, 2> previews;
    std::array<int, 2> luminance{};
    std::atomic_bool pixelsOk{true};
    for (int i = 0; i < 2; ++i)
        workers.emplace_back(
            [&, i, lease = leases[i]]
            {
                D3D11_TEXTURE2D_DESC desc{};
                desc.Width = 32;
                desc.Height = 24;
                desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
                desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                ComPtr<ID3D11Texture2D> texture;
                if (FAILED(lease->device()->CreateTexture2D(&desc, nullptr, &texture)))
                {
                    pixelsOk = false;
                    return;
                }
                const uint32_t color = i ? 0xff0000ff : 0xffff0000;
                std::vector<uint32_t> pixels(32 * 24, color);
                {
                    const auto guard = lease->lock();
                    lease->context()->UpdateSubresource(texture.Get(), 0, nullptr, pixels.data(), 32 * 4, 0);
                    lease->context()->Flush();
                }
                Oran7CaptureFrameConverter converter(lease->device().Get(), 60, nullptr, lease);
                AVFrame raw{};
                raw.format = AV_PIX_FMT_D3D11;
                raw.width = 32;
                raw.height = 24;
                raw.data[0] = reinterpret_cast<uint8_t*>(texture.Get());
                for (int n = 0; n < 30; ++n)
                {
                    auto preview = converter.preview(&raw);
                    auto encoded = converter.recording(&raw, i ? 16 : 32, i ? 12 : 24);
                    if (!preview.frame || !encoded || encoded->format != AV_PIX_FMT_NV12 ||
                        encoded->width != (i ? 16 : 32) || encoded->height != (i ? 12 : 24))
                    {
                        pixelsOk = false;
                        return;
                    }
                    previews[i] = std::move(preview.frame);
                    luminance[i] = encoded->data[0][0];
                }
            });
    for (auto& worker : workers)
        worker.join();
    workers.clear();
    check(pixelsOk && previews[0] && previews[1],
          "two workers concurrently convert independent preview and NV12 frames");
    check(readPreview(leases[0], previews[0].get()) == 0xffff0000 &&
              readPreview(leases[1], previews[1].get()) == 0xff0000ff,
          "shared device preserves each source's preview pixels");
    check(luminance[0] > luminance[1] + 20, "independent NV12 readback preserves source identity");
    previews = {};

    leases.back()->context()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    std::weak_ptr<Oran7CaptureDevice> weak = leases.back();
    auto converter =
        std::make_unique<Oran7CaptureFrameConverter>(leases.back()->device().Get(), 60, nullptr, leases.back());
    for (auto& lease : leases)
        lease.reset();
    check(!weak.expired() && destroyed == 0, "converter lease keeps device alive after source handles retire");
    auto remaining = pool.acquire(1, factory);
    D3D11_PRIMITIVE_TOPOLOGY topology{};
    remaining->context()->IAGetPrimitiveTopology(&topology);
    check(creations == 1 && topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
          "closing some users neither recreates nor clears the remaining source's context");
    remaining.reset();
    converter.reset();
    check(weak.expired() && destroyed == 1, "last source and converter release actually destroys the native device");

    auto first = pool.acquire(1, factory);
    auto second = pool.acquire(2, factory);
    check(first && second && first != second && creations == 3,
          "different adapter keys remain isolated and idle device is recreated once");
    first.reset();
    second.reset();
    check(destroyed == creations, "weak registry does not retain idle GPU devices");
    check(!pool.acquire(3,
                        [&](ID3D11Device** device, ID3D11DeviceContext** context)
                        {
                            const auto hr = factory(device, context);
                            return FAILED(hr) ? hr : E_FAIL;
                        }),
          "partially initialized device failure is reported");
    check(destroyed == creations, "failed creation releases partial native resources");
    auto recovered = pool.acquire(3, factory);
    check(bool(recovered), "failed creation does not poison the next source");
    recovered.reset();
    check(destroyed == creations, "recovered source returns its final device lease");
    std::printf("PASS: %d window capture device sharing checks; WARP only, no window/desktop capture.\n", checks);
}
