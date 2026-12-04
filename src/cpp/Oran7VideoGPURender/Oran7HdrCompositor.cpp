#include "Oran7HdrCompositor.h"
#include <QFile>
#include <private/qrhid3d11_p.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

namespace
{
QShader shader(const char* path)
{
    QFile file(QString::fromLatin1(path));
    return file.open(QIODevice::ReadOnly) ? QShader::fromSerialized(file.readAll()) : QShader{};
}
} // namespace
void Oran7HdrCompositor::release()
{
    m_pipeline.reset();
    m_bindings.reset();
    m_uniform.reset();
    m_sampler.reset();
    m_copy.reset();
    m_descriptor.reset();
    m_target = nullptr;
    m_rhi = nullptr;
    m_size = {};
}
bool Oran7HdrCompositor::prepare(QRhi* rhi, QRhiRenderTarget* target, float whiteNits)
{
    if (!rhi || rhi->backend() != QRhi::D3D11 || !target || target->pixelSize().isEmpty())
        return false;
    m_whiteScale = qBound(1.0f, whiteNits / 80.0f, 12.5f);
    if (m_rhi && m_rhi != rhi)
        release();
    m_rhi = rhi;
    m_target = target;
    m_size = target->pixelSize();
    const auto fail = [this] { release(); return false; };
    const QSize capacity = m_copy ? m_copy->pixelSize() : QSize();
    // 单采样复制只写有效矩形，按 128px 档位预留容量；缩小到四分之一面积才回收。
    // MSAA 的 ResolveSubresource 要求源/目标同尺寸，保留精确尺寸路径。
    const bool multisample = target->sampleCount() > 1;
    const QSize allocation = multisample ? m_size : QSize(((m_size.width() + 127) / 128) * 128,
                                                           ((m_size.height() + 127) / 128) * 128);
    if (!m_copy || (multisample && capacity != m_size) ||
        m_size.width() > capacity.width() || m_size.height() > capacity.height() ||
        (allocation != capacity &&
         qint64(m_size.width()) * m_size.height() * 4 < qint64(capacity.width()) * capacity.height()))
    {
        m_bindings.reset();
        m_copy.reset(rhi->newTexture(QRhiTexture::RGBA16F, allocation, 1));
        if (!m_copy->create()) return fail();
    }
    if (!m_sampler)
    {
        m_sampler.reset(rhi->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest, QRhiSampler::None,
                                        QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
        if (!m_sampler->create()) return fail();
    }
    if (!m_uniform)
    {
        m_uniform.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 16));
        if (!m_uniform->create()) return fail();
    }
    if (!m_bindings)
    {
        m_bindings.reset(rhi->newShaderResourceBindings());
        m_bindings->setBindings(
            {QRhiShaderResourceBinding::sampledTexture(0, QRhiShaderResourceBinding::FragmentStage, m_copy.get(),
                                                       m_sampler.get()),
             QRhiShaderResourceBinding::uniformBuffer(1, QRhiShaderResourceBinding::FragmentStage, m_uniform.get())});
        if (!m_bindings->create()) return fail();
        if (m_pipeline) m_pipeline->setShaderResourceBindings(m_bindings.get());
    }
    if (m_pipeline && m_pipeline->sampleCount() == target->sampleCount() &&
        m_descriptor->isCompatible(target->renderPassDescriptor()))
        return true;
    m_pipeline.reset();
    const auto vertex = shader(":/shaders/hdrComposite.vert.qsb");
    const auto fragment = shader(":/shaders/hdrComposite.frag.qsb");
    if (!vertex.isValid() || !fragment.isValid())
        return fail();
    m_descriptor.reset(target->renderPassDescriptor()->newCompatibleRenderPassDescriptor());
    m_pipeline.reset(rhi->newGraphicsPipeline());
    m_pipeline->setShaderStages({{QRhiShaderStage::Vertex, vertex}, {QRhiShaderStage::Fragment, fragment}});
    m_pipeline->setShaderResourceBindings(m_bindings.get());
    m_pipeline->setRenderPassDescriptor(m_descriptor.get());
    m_pipeline->setSampleCount(target->sampleCount());
    if (!m_pipeline->create()) return fail();
    return true;
}
bool Oran7HdrCompositor::render(QRhiCommandBuffer* cb, QRhiTexture* source)
{
    if (!cb || !m_pipeline)
        return false;
    auto* uniforms = m_rhi->nextResourceUpdateBatch();
    const auto capacity = m_copy->pixelSize();
    const float values[4] = {m_whiteScale, float(m_size.width()) / capacity.width(),
                            float(m_size.height()) / capacity.height(), 0};
    uniforms->updateDynamicBuffer(m_uniform.get(), 0, sizeof(values), values);
    cb->resourceUpdate(uniforms);
    if (source)
    {
        auto* updates = m_rhi->nextResourceUpdateBatch();
        QRhiTextureCopyDescription copy;
        copy.setPixelSize(m_size);
        updates->copyTexture(m_copy.get(), source, copy);
        cb->resourceUpdate(updates);
    }
    else
    {
        // Qt 6.7.3 的后端内部入口仅用于取得当前 RTV；不持有 swapchain/Qt 的资源。
        // beginExternal 会先执行已排队的 Qt 命令，避免在 UI 绘制完成前复制空白缓冲。
        ID3D11RenderTargetView* view = nullptr;
        if (m_target->resourceType() == QRhiResource::SwapChainRenderTarget)
            view = static_cast<QD3D11SwapChainRenderTarget*>(m_target)->d.rtv[0];
        else if (m_target->resourceType() == QRhiResource::TextureRenderTarget)
            view = static_cast<QD3D11TextureRenderTarget*>(m_target)->d.rtv[0];
        if (!view)
            return false;
        ComPtr<ID3D11Resource> backBuffer;
        view->GetResource(&backBuffer);
        auto* destination = reinterpret_cast<ID3D11Texture2D*>(m_copy->nativeTexture().object);
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        destination->GetDevice(&device);
        device->GetImmediateContext(&context);
        cb->beginExternal();
        ID3D11ShaderResourceView* empty[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT] = {};
        context->PSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, empty);
        if (m_target->sampleCount() > 1)
            context->ResolveSubresource(destination, 0, backBuffer.Get(), 0, DXGI_FORMAT_R16G16B16A16_FLOAT);
        else
        {
            const D3D11_BOX box{0, 0, 0, UINT(m_size.width()), UINT(m_size.height()), 1};
            context->CopySubresourceRegion(destination, 0, 0, 0, 0, backBuffer.Get(), 0, &box);
        }
        cb->endExternal();
    }
    cb->beginPass(m_target, Qt::transparent, {1.0f, 0});
    cb->setGraphicsPipeline(m_pipeline.get());
    cb->setViewport(QRhiViewport(0, 0, float(m_size.width()), float(m_size.height())));
    cb->setShaderResources(m_bindings.get());
    cb->draw(3);
    cb->endPass();
    return true;
}
