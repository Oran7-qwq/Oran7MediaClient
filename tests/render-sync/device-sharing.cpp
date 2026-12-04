#include "Oran7D3D11DeviceSharing.h"
#include <QGuiApplication>
#include <QQuickGraphicsDevice>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSGRendererInterface>
#include <QShowEvent>
#include <QImage>
#include <QWindow>
#include <rhi/qrhi.h>
#include <private/qrhid3d11_p.h>
#include <cstdio>
#include <cstdlib>

using Microsoft::WRL::ComPtr;
static int checks = 0;
static void check(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
    ++checks;
}

// 无 HWND/桌面采样，多个真实 QRhi 在同一 WARP 设备上交替提交并读取像素。
struct Oran7SoftwareWindow
{
    QQuickRenderControl control;
    QQuickWindow window{&control};
    QRhi* rhi = nullptr;
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> depth;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
    std::unique_ptr<QQuickItem> rectangle;
    bool active = false;

    Oran7SoftwareWindow(Oran7D3D11DeviceSharing&, QQmlEngine& engine, const QString& name,
                        const QColor& color, ID3D11Device* explicitDevice = nullptr,
                        ID3D11DeviceContext* explicitContext = nullptr)
    {
        window.setObjectName(name);
        window.setGeometry(0, 0, 64, 48);
        window.contentItem()->setSize(QSizeF(64, 48));
        if (explicitDevice)
            window.setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndContext(explicitDevice, explicitContext));
        // 使用生产的应用事件过滤器，不直接调用设备共享内部方法。
        QShowEvent show;
        QCoreApplication::sendEvent(&window, &show);
        check(control.initialize(), "initialize independent QRhi");
        active = true;
        rhi = control.rhi();
        check(rhi && rhi->backend() == QRhi::D3D11, "use actual D3D11 backend");
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nRectangle { color: 'red' }", QUrl("qrc:/DeviceSharingFixture.qml"));
        rectangle.reset(qobject_cast<QQuickItem*>(component.create()));
        check(bool(rectangle), "create production Qt Quick scene");
        rectangle->setProperty("color", color);
        rectangle->setParentItem(window.contentItem());
        resize(QSize(64, 48));
    }
    ID3D11Device* device() const
    {
        return static_cast<ID3D11Device*>(window.rendererInterface()->getResource(
            const_cast<QQuickWindow*>(&window), QSGRendererInterface::DeviceResource));
    }
    void resize(const QSize& size)
    {
        rhi->finish();
        window.setRenderTarget({});
        target.reset(); pass.reset(); depth.reset(); texture.reset();
        window.setGeometry(QRect(QPoint(), size));
        window.contentItem()->setSize(size);
        rectangle->setSize(size);
        texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1,
            QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        check(texture->create(), "create per-window color target");
        depth.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
        check(depth->create(), "create per-window depth target");
        QRhiTextureRenderTargetDescription description{QRhiColorAttachment(texture.get())};
        description.setDepthStencilBuffer(depth.get());
        target.reset(rhi->newTextureRenderTarget(description));
        pass.reset(target->newCompatibleRenderPassDescriptor());
        target->setRenderPassDescriptor(pass.get());
        check(target->create(), "create per-window render pass");
        window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(target.get()));
    }
    void render(const QColor& expected)
    {
        control.polishItems(); control.beginFrame(); control.sync(); control.render();
        QRhiReadbackResult result;
        auto* updates = rhi->nextResourceUpdateBatch();
        updates->readBackTexture(QRhiReadbackDescription(texture.get()), &result);
        control.commandBuffer()->resourceUpdate(updates);
        control.endFrame(); rhi->finish();
        check(result.pixelSize == texture->pixelSize() && !result.data.isEmpty(), "read actual window output");
        const QImage pixels(reinterpret_cast<const uchar*>(result.data.constData()), result.pixelSize.width(),
            result.pixelSize.height(), QImage::Format_RGBA8888);
        check(pixels.pixelColor(pixels.width() / 2, pixels.height() / 2) == expected,
            "alternating shared-context windows preserve their own scene and bindings");
    }
    void invalidate()
    {
        if (!active) return;
        window.setRenderTarget({});
        control.invalidate();
        target.reset(); pass.reset(); depth.reset(); texture.reset();
        active = false;
    }
    ~Oran7SoftwareWindow() { invalidate(); }
};

int main(int argc, char** argv)
{
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) {
        std::fprintf(stderr, "%s\n", qUtf8Printable(text));
    });
#ifdef ORAN7_NATIVE_SWAPCHAIN
    qputenv("QT_QPA_PLATFORM", "windows");
#else
    qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
    qputenv("QT_QUICK_BACKEND", "rhi");
    qputenv("QSG_RHI_BACKEND", "d3d11");
    qputenv("QSG_RENDER_LOOP", "basic");
    QQuickWindow::setSceneGraphBackend("rhi");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QGuiApplication app(argc, argv);
    Oran7D3D11DeviceSharing sharing;
    QQmlEngine engine;
    ComPtr<ID3D11Device> device, otherDevice;
    ComPtr<ID3D11DeviceContext> context, otherContext;
    check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "create isolated primary WARP device");
    check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, &otherDevice, nullptr, &otherContext)), "create explicit secondary WARP device");
    auto primary = std::make_unique<Oran7SoftwareWindow>(sharing, engine, "__Oran7Window__", Qt::red,
        device.Get(), context.Get());
    Oran7SoftwareWindow first(sharing, engine, "settings", Qt::green);
    Oran7SoftwareWindow second(sharing, engine, "lyrics", Qt::blue);
    check(first.device() == device.Get() && second.device() == device.Get(),
        "auxiliary QRhi instances import the primary native device");
    check(primary->rhi != first.rhi && first.rhi != second.rhi,
        "each window retains its own QRhi resource ownership");
    Oran7SoftwareWindow explicitWindow(sharing, engine, "explicit", Qt::yellow,
        otherDevice.Get(), otherContext.Get());
    check(explicitWindow.device() == otherDevice.Get(), "explicit device selection is never overridden");
    for (int round = 0; round < 12; ++round) {
        primary->render(Qt::red); first.render(Qt::green); second.render(Qt::blue);
        explicitWindow.render(Qt::yellow);
        if (round % 3 == 0) {
            first.resize(QSize(64 + round * 2, 48 + round * 2));
            second.resize(QSize(80 + round * 2, 60 + round * 2));
        }
    }
    primary.reset();
    context.Reset(); device.Reset();
    first.render(Qt::green); second.render(Qt::blue);
    check(SUCCEEDED(first.device()->GetDeviceRemovedReason()), "auxiliary leases outlive primary window destruction");
    auto replacement = std::make_unique<Oran7SoftwareWindow>(sharing, engine, "__Oran7Window__", Qt::cyan,
        otherDevice.Get(), otherContext.Get());
    Oran7SoftwareWindow afterRecovery(sharing, engine, "recreated", Qt::magenta);
    check(afterRecovery.device() == otherDevice.Get(), "new windows use the current primary device generation");
    afterRecovery.render(Qt::magenta);
    first.render(Qt::green);
#ifdef ORAN7_NATIVE_SWAPCHAIN
    for (auto* fixture : {&first, &second, &afterRecovery}) {
        auto* batch = fixture->rhi->nextResourceUpdateBatch();
        auto* implementation = static_cast<QRhiD3D11*>(QRhiResourceUpdateBatchPrivate::get(batch)->rhi);
        batch->release();
        check(implementation->activeAdapter, "an imported QRhi retains its adapter before native output queries");
        QWindow nativeWindow;
        nativeWindow.setSurfaceType(QSurface::Direct3DSurface);
        nativeWindow.setGeometry(-32000, -32000, 64, 48);
        nativeWindow.create(); // 只创建隐藏HWND，绝不show或启动主程序。
        check(!nativeWindow.isVisible(), "native swapchain fixture remains hidden");
        for (auto flags : {QRhiSwapChain::Flags(), QRhiSwapChain::Flags(QRhiSwapChain::SurfaceHasPreMulAlpha)}) {
            std::unique_ptr<QRhiSwapChain> swapchain(fixture->rhi->newSwapChain());
            swapchain->setWindow(&nativeWindow);
            swapchain->setFlags(flags);
            std::unique_ptr<QRhiRenderPassDescriptor> descriptor(swapchain->newCompatibleRenderPassDescriptor());
            swapchain->setRenderPassDescriptor(descriptor.get());
            check(swapchain->createOrResize(), "create real WARP swapchain on imported device");
            for (const QSize size : {QSize(96, 72), QSize(128, 80), QSize(64, 48)}) {
                nativeWindow.resize(size);
                check(swapchain->createOrResize(), "resize native imported-device swapchain safely");
            }
            swapchain.reset();
        }
        fixture->render(fixture == &first ? Qt::green : fixture == &second ? Qt::blue : Qt::magenta);
    }
#endif
    std::printf("PASS: %d D3D11 device sharing checks\n", checks);
}
