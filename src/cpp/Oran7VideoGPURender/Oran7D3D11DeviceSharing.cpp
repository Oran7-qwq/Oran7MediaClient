#include "Oran7D3D11DeviceSharing.h"
#include <QGuiApplication>
#include <QQuickGraphicsDevice>
#include <QSGRendererInterface>
#include <QEvent>
#include <QPlatformSurfaceEvent>
#include <QThread>
#include <QDebug>
#include <d3d10.h>
#include <private/qrhid3d11_p.h>

namespace
{
// Qt6.7.3导入设备时只读取adapter信息，却没有保留activeAdapter。
// 原生交换链的output6ForWindow会无条件解引用它；必须在首次建交换链前补齐。
void restoreImportedAdapter(QQuickWindow* window, IDXGIAdapter1* adapter)
{
#if QT_VERSION == QT_VERSION_CHECK(6, 7, 3)
    auto* rhi = window->rhi();
    if (!rhi || rhi->backend() != QRhi::D3D11 || !adapter) return;
    auto* batch = rhi->nextResourceUpdateBatch();
    auto* native = static_cast<QRhiD3D11*>(QRhiResourceUpdateBatchPrivate::get(batch)->rhi);
    batch->release();
    if (!native->activeAdapter) {
        adapter->AddRef();
        native->activeAdapter = adapter; // QRhiD3D11::destroy负责Release。
    }
#else
    Q_UNUSED(window);
    Q_UNUSED(adapter);
#endif
}
}

struct Oran7D3D11DeviceSharing::Oran7WindowLease
{
    bool primary = false;
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    QList<QMetaObject::Connection> connections;
};

Oran7D3D11DeviceSharing::Oran7D3D11DeviceSharing(QObject* parent) : QObject(parent)
{
    if (qGuiApp) qGuiApp->installEventFilter(this);
}

Oran7D3D11DeviceSharing::~Oran7D3D11DeviceSharing()
{
    if (qGuiApp) qGuiApp->removeEventFilter(this);
    for (const auto& lease : m_windows)
        for (const auto& connection : lease->connections) disconnect(connection);
}

bool Oran7D3D11DeviceSharing::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::PlatformSurface
        && static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() != QPlatformSurfaceEvent::SurfaceCreated)
        return false;
    if (event->type() == QEvent::PlatformSurface || event->type() == QEvent::Expose
        || event->type() == QEvent::Show) {
        if (auto* window = qobject_cast<QQuickWindow*>(watched)) prepareWindow(window);
    }
    return false;
}

void Oran7D3D11DeviceSharing::prepareWindow(QQuickWindow* window)
{
#if QT_VERSION != QT_VERSION_CHECK(6, 7, 3)
    // 原生交换链依赖的私有兼容代码在升级Qt后必须重新核对。
    Q_UNUSED(window);
    return;
#endif
    // threaded 下不能在 GUI 线程读取渲染设备，也不能与独立离屏渲染器混用。
    if (!window || QQuickWindow::graphicsApi() != QSGRendererInterface::Direct3D11
        || qEnvironmentVariable("QSG_RENDER_LOOP") != QStringLiteral("basic")
        || window->thread() != QThread::currentThread()) return;

    auto lease = m_windows.value(window);
    if (!lease) {
        lease = std::make_shared<Oran7WindowLease>();
        m_windows.insert(window, lease);
        lease->connections << connect(window, &QQuickWindow::sceneGraphInitialized, this,
            [this, window, lease] { initialized(window, lease); }, Qt::DirectConnection);
        lease->connections << connect(window, &QQuickWindow::sceneGraphInvalidated, this,
            [this, window, lease] {
                if (m_primary == window) { m_context.Reset(); m_device.Reset(); m_adapter.Reset(); }
                if (lease->device && FAILED(lease->device->GetDeviceRemovedReason())) {
                    // 失效设备不能再次导入；旧引用保留到旧 QRhi 完成销毁/下次初始化。
                    window->setGraphicsDevice(QQuickGraphicsDevice());
                }
            }, Qt::DirectConnection);
        lease->connections << connect(window, &QObject::destroyed, this, [this, window, lease] {
            if (lease->primary && (!m_primary || m_primary == window)) {
                m_context.Reset(); m_device.Reset(); m_adapter.Reset(); m_primary = nullptr;
            }
            m_windows.remove(window);
        });
    }
    if (window->objectName() == QStringLiteral("__Oran7Window__")) {
        lease->primary = true;
        m_primary = window;
        if (window->isSceneGraphInitialized()) initialized(window, lease);
        return;
    }
    // 启动窗先于主窗；已有场景图和显式指定设备的窗口继续使用原设备。
    if (window->objectName() == QStringLiteral("__Oran7StartupWindow__")
        || window->isSceneGraphInitialized() || !window->graphicsDevice().isNull()
        || (m_primary && window->screen() != m_primary->screen())
        || !m_device || !m_context || !m_adapter || FAILED(m_device->GetDeviceRemovedReason())) return;
    lease->device = m_device;
    lease->adapter = m_adapter;
    window->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndContext(m_device.Get(), m_context.Get()));
    qInfo() << "[D3D11] 辅助窗口复用主窗口设备" << window->objectName();
}

void Oran7D3D11DeviceSharing::initialized(QQuickWindow* window, const std::shared_ptr<Oran7WindowLease>& lease)
{
    auto* renderer = window->rendererInterface();
    if (!renderer || renderer->graphicsApi() != QSGRendererInterface::Direct3D11) return;
    auto* device = static_cast<ID3D11Device*>(renderer->getResource(window, QSGRendererInterface::DeviceResource));
    if (lease->device.Get() == device) restoreImportedAdapter(window, lease->adapter.Get());
    else { lease->device.Reset(); lease->adapter.Reset(); }
    if (m_primary != window || !device || FAILED(device->GetDeviceRemovedReason()) || m_device.Get() == device) return;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(&context);
    Microsoft::WRL::ComPtr<ID3D10Multithread> multithread;
    // 原播放器也复用此设备；保持原有跨线程保护，不引入第二套互斥顺序。
    if (!context || FAILED(context.As(&multithread))) return;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi;
    Microsoft::WRL::ComPtr<IDXGIAdapter> baseAdapter;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi))) || FAILED(dxgi->GetAdapter(&baseAdapter))
        || FAILED(baseAdapter.As(&adapter))) return;
    restoreImportedAdapter(window, adapter.Get());
    multithread->SetMultithreadProtected(TRUE);
    m_device = device;
    m_context = std::move(context);
    m_adapter = std::move(adapter);
    qInfo() << "[D3D11] 主窗口共享设备已登记";
}
