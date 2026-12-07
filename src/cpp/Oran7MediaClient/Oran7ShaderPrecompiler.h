#pragma once

#include "Oran7TaskHandle.h"
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>

// 在 Oran7Async 后台线程池中将 QSB 内的 HLSL 5.0 源码异步预编译为 DXBC 字节码并做磁盘缓存，
// 避免 Qt RHI D3D11（QSG_RENDER_LOOP=basic）在 GUI 线程同步调用 D3DCompile 造成界面卡顿。
class Oran7ShaderPrecompiler : public QObject
{
    Q_OBJECT
public:
    explicit Oran7ShaderPrecompiler(QObject* parent = nullptr);
    ~Oran7ShaderPrecompiler() override;

    // 命中内存缓存时直接返回可用 URL；否则派发后台预编译任务并返回空 QUrl，
    // 编译完成后通过 shaderPrepared(sourceUrl, readyUrl) 在 GUI 线程通知。
    QUrl prepareShader(const QUrl& sourceUrl);
    void shutdown();

signals:
    void shaderPrepared(const QUrl& sourceUrl, const QUrl& readyUrl);

private:
    QString m_cacheDir;
    QHash<QString, QUrl> m_readyUrls;
    QSet<QString> m_inFlight;
    QList<Oran7TaskHandle> m_tasks;
    bool m_shuttingDown = false;
};
