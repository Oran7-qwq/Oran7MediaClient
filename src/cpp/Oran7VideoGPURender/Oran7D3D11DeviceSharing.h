#pragma once

#include <QObject>
#include <QHash>
#include <QPointer>
#include <QQuickWindow>
#include <memory>
#include <wrl/client.h>
#include <d3d11.h>
#include <dxgi.h>

// 仅用于 D3D11/basic：辅助窗口保留各自 QRhi/交换链，复用主窗的原生设备。
// 由 main 持有且先于引擎构造，生命周期覆盖所有借用设备的窗口。
class Oran7D3D11DeviceSharing : public QObject
{
  public:
    explicit Oran7D3D11DeviceSharing(QObject* parent = nullptr);
    ~Oran7D3D11DeviceSharing() override;

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    void prepareWindow(QQuickWindow* window);
    struct Oran7WindowLease;
    void initialized(QQuickWindow* window, const std::shared_ptr<Oran7WindowLease>& lease);
    QHash<QQuickWindow*, std::shared_ptr<Oran7WindowLease>> m_windows;
    QPointer<QQuickWindow> m_primary;
    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> m_adapter;
};
