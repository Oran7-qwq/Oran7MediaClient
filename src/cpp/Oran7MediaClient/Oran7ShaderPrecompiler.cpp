#include "Oran7ShaderPrecompiler.h"
#include "Oran7Async.h"
#include "Oran7GlobalHelper.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QSaveFile>
#include <QStandardPaths>
#include <rhi/qshader.h>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3dcompiler.h>
#endif

#include <mutex>

namespace {

QString toLocalOrQrcPath(const QUrl& url)
{
    if (url.scheme() == QLatin1String("qrc"))
        return QLatin1Char(':') + url.path();
    if (url.isLocalFile())
        return url.toLocalFile();
    return url.toString();
}

bool hasValidDxbcEntry(const QByteArray& qsbBytes)
{
    const QShader shader = QShader::fromSerialized(qsbBytes);
    if (!shader.isValid())
        return false;
    const auto keys = shader.availableShaders();
    for (const QShaderKey& key : keys) {
        if (key.source() == QShader::DxbcShader && !shader.shader(key).shader().isEmpty())
            return true;
    }
    return false;
}

#ifdef Q_OS_WIN
pD3DCompile resolveD3DCompile()
{
    static pD3DCompile fn = []() -> pD3DCompile {
        static QLibrary lib(QStringLiteral("d3dcompiler_47"));
        if (!lib.load()) {
            WARNING_LOG << "异步着色器预编译：无法加载 d3dcompiler_47.dll";
            return nullptr;
        }
        auto resolved = reinterpret_cast<pD3DCompile>(lib.resolve("D3DCompile"));
        if (!resolved)
            WARNING_LOG << "异步着色器预编译：未找到 D3DCompile 入口";
        return resolved;
    }();
    return fn;
}

const char* d3dTargetForStage(QShader::Stage stage)
{
    switch (stage) {
    case QShader::FragmentStage: return "ps_5_0";
    case QShader::VertexStage:   return "vs_5_0";
    case QShader::ComputeStage:  return "cs_5_0";
    default:                     return nullptr;
    }
}
#endif

// 纯值函数，在后台工作线程执行：检查磁盘缓存 -> 如未命中则离线编译 HLSL 5.0 为 DXBC 并原子落盘。
QUrl compileShaderOffThread(const QUrl& sourceUrl, const QString& qrcPath, const QString& cacheDir)
{
#ifndef Q_OS_WIN
    Q_UNUSED(qrcPath);
    Q_UNUSED(cacheDir);
    return sourceUrl;
#else
    QFile srcFile(qrcPath);
    if (!srcFile.open(QIODevice::ReadOnly))
        return sourceUrl;
    const QByteArray rawQsb = srcFile.readAll();
    if (rawQsb.isEmpty())
        return sourceUrl;

    // 若构建阶段已通过 fxc 预编译出 DXBC，则直接复用原资源，无需二次编译。
    if (hasValidDxbcEntry(rawQsb))
        return sourceUrl;

    const QByteArray digest = QCryptographicHash::hash(
        QByteArrayLiteral("oran7-dxbc-v1:") + rawQsb, QCryptographicHash::Sha256).toHex().left(24);
    const QString cacheFilePath = cacheDir + QLatin1Char('/') + QString::fromLatin1(digest) + QStringLiteral(".qsb");

    // 优先命中本地磁盘缓存，跨进程启动无需重新编译。
    if (QFileInfo::exists(cacheFilePath)) {
        QFile cached(cacheFilePath);
        if (cached.open(QIODevice::ReadOnly) && hasValidDxbcEntry(cached.readAll())) {
            INFO_LOG << "异步着色器预编译：命中磁盘 DXBC 缓存 " << sourceUrl.fileName();
            return QUrl::fromLocalFile(cacheFilePath);
        }
    }

    QShader shader = QShader::fromSerialized(rawQsb);
    if (!shader.isValid())
        return sourceUrl;

    const char* target = d3dTargetForStage(shader.stage());
    if (!target)
        return sourceUrl;

    QShaderKey hlslKey;
    bool foundHlsl = false;
    const auto keys = shader.availableShaders();
    for (const QShaderKey& key : keys) {
        if (key.source() == QShader::HlslShader && key.sourceVariant() == QShader::StandardShader) {
            hlslKey = key;
            foundHlsl = true;
            break;
        }
    }
    if (!foundHlsl)
        return sourceUrl;

    const QShaderCode hlslCode = shader.shader(hlslKey);
    const QByteArray hlslBytes = hlslCode.shader();
    if (hlslBytes.isEmpty())
        return sourceUrl;

    const QByteArray entry = hlslCode.entryPoint().isEmpty()
        ? QByteArrayLiteral("main")
        : hlslCode.entryPoint();

    const pD3DCompile d3dCompile = resolveD3DCompile();
    if (!d3dCompile)
        return sourceUrl;

    QElapsedTimer compileTimer;
    compileTimer.start();
    ID3DBlob* codeBlob = nullptr;
    ID3DBlob* errBlob = nullptr;
    HRESULT hr = E_FAIL;
    {
        static std::mutex compileMutex;
        std::lock_guard<std::mutex> lock(compileMutex);
        hr = d3dCompile(
            hlslBytes.constData(),
            static_cast<SIZE_T>(hlslBytes.size()),
            nullptr,
            nullptr,
            nullptr,
            entry.constData(),
            target,
            D3DCOMPILE_OPTIMIZATION_LEVEL1,
            0,
            &codeBlob,
            &errBlob);
    }

    if (FAILED(hr) || !codeBlob) {
        QByteArray errText;
        if (errBlob) {
            errText = QByteArray(reinterpret_cast<const char*>(errBlob->GetBufferPointer()),
                                 static_cast<qsizetype>(errBlob->GetBufferSize()));
            errBlob->Release();
        }
        if (codeBlob)
            codeBlob->Release();
        WARNING_LOG << "异步着色器预编译失败：" << sourceUrl.toString() << errText.trimmed();
        return sourceUrl;
    }

    const QByteArray dxbcBytes(
        reinterpret_cast<const char*>(codeBlob->GetBufferPointer()),
        static_cast<qsizetype>(codeBlob->GetBufferSize()));
    codeBlob->Release();
    if (errBlob)
        errBlob->Release();

    const QShaderKey dxbcKey(QShader::DxbcShader, hlslKey.sourceVersion(), hlslKey.sourceVariant());
    shader.setShader(dxbcKey, QShaderCode(dxbcBytes, entry));

    const auto bindingMap = shader.nativeResourceBindingMap(hlslKey);
    if (!bindingMap.isEmpty())
        shader.setResourceBindingMap(dxbcKey, bindingMap);
    const auto sepMap = shader.separateToCombinedImageSamplerMappingList(hlslKey);
    if (!sepMap.isEmpty())
        shader.setSeparateToCombinedImageSamplerMappingList(dxbcKey, sepMap);
    const auto nativeInfo = shader.nativeShaderInfo(hlslKey);
    if (nativeInfo.flags != 0 || !nativeInfo.extraBufferBindings.isEmpty())
        shader.setNativeShaderInfo(dxbcKey, nativeInfo);

    shader.removeShader(hlslKey);
    shader.removeResourceBindingMap(hlslKey);
    shader.removeSeparateToCombinedImageSamplerMappingList(hlslKey);
    shader.removeNativeShaderInfo(hlslKey);

    const QByteArray outBytes = shader.serialized();
    if (outBytes.isEmpty())
        return sourceUrl;

    QDir().mkpath(cacheDir);
    QSaveFile saveFile(cacheFilePath);
    if (saveFile.open(QIODevice::WriteOnly)) {
        if (saveFile.write(outBytes) == outBytes.size() && saveFile.commit()) {
            INFO_LOG << "异步着色器预编译完成：" << sourceUrl.fileName()
                     << " (" << compileTimer.elapsed() << " ms，已写入 DXBC 缓存)";
            return QUrl::fromLocalFile(cacheFilePath);
        }
        saveFile.cancelWriting();
    }

    // 若并发实例刚刚提交了同一份缓存文件，仍可直接复用。
    if (QFileInfo::exists(cacheFilePath)) {
        QFile cached(cacheFilePath);
        if (cached.open(QIODevice::ReadOnly) && hasValidDxbcEntry(cached.readAll()))
            return QUrl::fromLocalFile(cacheFilePath);
    }
    return sourceUrl;
#endif
}

} // namespace

Oran7ShaderPrecompiler::Oran7ShaderPrecompiler(QObject* parent)
    : QObject(parent)
{
}

Oran7ShaderPrecompiler::~Oran7ShaderPrecompiler()
{
    shutdown();
}

void Oran7ShaderPrecompiler::shutdown()
{
    m_shuttingDown = true;
    for (auto& handle : m_tasks)
        handle.cancel();
    m_tasks.clear();
    m_inFlight.clear();
}

QUrl Oran7ShaderPrecompiler::prepareShader(const QUrl& sourceUrl)
{
    if (!sourceUrl.isValid() || m_shuttingDown)
        return sourceUrl;

    if (m_cacheDir.isEmpty()) {
        const QString appDataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        m_cacheDir = appDataDir + QStringLiteral("/ShaderCache");
    }

    const QString key = sourceUrl.toString();
    const auto readyIt = m_readyUrls.constFind(key);
    if (readyIt != m_readyUrls.cend())
        return readyIt.value();

    if (m_inFlight.contains(key))
        return {};

    const QString qrcPath = toLocalOrQrcPath(sourceUrl);
    const QString cacheDir = m_cacheDir;
    m_inFlight.insert(key);

    auto handle = Oran7Async::run(
        this,
        [sourceUrl, qrcPath, cacheDir]() {
            return compileShaderOffThread(sourceUrl, qrcPath, cacheDir);
        },
        [this, sourceUrl, key](const QUrl& readyUrl) {
            m_inFlight.remove(key);
            if (m_shuttingDown)
                return;
            const QUrl resolved = readyUrl.isValid() ? readyUrl : sourceUrl;
            m_readyUrls.insert(key, resolved);
            emit shaderPrepared(sourceUrl, resolved);
        },
        Oran7Async::Group::General);

    if (!handle.isValid()) {
        // 线程池已进入停机阶段，直接回退原资源避免调用方永久等待。
        m_inFlight.remove(key);
        return sourceUrl;
    }
    m_tasks.append(handle);
    return {};
}
