#include "Oran7CoverPngProvider.h"

#include <QFile>
#include <QFutureWatcher>
#include <QImageReader>
#include <QPromise>
#include <QQmlContext>
#include <QQmlEngine>
#include <QtConcurrentRun>
#include <QtMath>

namespace
{
bool isLocalPng(const QUrl& url)
{
    return url.isLocalFile() && url.host().isEmpty() && !url.path().startsWith(QLatin1String("//"))
           && url.path().endsWith(QLatin1String(".png"), Qt::CaseInsensitive);
}

QImage decodePng(const QString& path, int side, int targetScale)
{
    QString fileName = path;
    int sourceScale = 1;
    static const bool useHighDpiFiles = qEnvironmentVariableIsEmpty("QT_HIGHDPI_DISABLE_2X_IMAGE_LOADING");
    if (useHighDpiFiles) {
        const qsizetype at = path.lastIndexOf(QLatin1Char('@'));
        if (at > 0 && at + 3 < path.size() && path[at + 1].isDigit()
            && path[at + 2] == QLatin1Char('x') && path[at + 3] == QLatin1Char('.')) {
            sourceScale = qMax(1, path[at + 1].digitValue());
        } else {
            // 高 DPI 文件探测也在工作线程进行。
            const qsizetype suffix = path.size() - (path.endsWith(QLatin1String(".9.png"), Qt::CaseInsensitive) ? 6 : 4);
            for (int scale = targetScale; scale > 1; --scale) {
                QString candidate = path;
                candidate.insert(suffix, QStringLiteral("@%1x").arg(scale));
                if (QFile::exists(candidate)) {
                    fileName = candidate;
                    sourceScale = scale;
                    break;
                }
            }
        }
    }

    QFile file(fileName);
    QImageReader reader(&file);
    const QSize originalSize = reader.size();
    const int longestSide = qMax(originalSize.width(), originalSize.height());
    const int limit = side * sourceScale;
    if (longestSide > limit) {
        const qreal ratio = qreal(limit) / longestSide;
        reader.setScaledSize(QSize(qMax(1, qRound(originalSize.width() * ratio)),
                                   qMax(1, qRound(originalSize.height() * ratio))));
    }
    auto image = reader.read();
    if (!image.isNull() && image.format() != QImage::Format_RGB32
        && image.format() != QImage::Format_ARGB32_Premultiplied) {
        image = std::move(image).convertToFormat(image.hasAlphaChannel()
            ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    }
    return image;
}

class Oran7CoverPngResponse final : public QQuickImageResponse
{
public:
    Oran7CoverPngResponse(QThreadPool& workers, QString path, int side, int targetScale)
    {
        connect(&m_watcher, &QFutureWatcher<QImage>::finished, this, [this] {
            if (m_watcher.future().resultCount() > 0)
                m_image = m_watcher.result();
            emit finished();
        });
        m_watcher.setFuture(QtConcurrent::run(&workers, [path = std::move(path), side, targetScale](QPromise<QImage>& promise) {
            if (path.isEmpty() || promise.isCanceled())
                return;
            auto image = decodePng(path, side, targetScale);
            if (!promise.isCanceled())
                promise.addResult(std::move(image));
        }));
    }

    void cancel() override
    {
        // Qt 已摘除对应请求，立即归还响应。正在读图的任务只持文件名和尺寸。
        disconnect(&m_watcher, nullptr, this, nullptr);
        m_watcher.cancel();
        emit finished();
    }

    QString errorString() const override
    {
        return m_image.isNull() ? QStringLiteral("封面图片读取失败") : QString();
    }

    QQuickTextureFactory* textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

private:
    QFutureWatcher<QImage> m_watcher;
    QImage m_image;
};
}

Oran7CoverPngProvider::Oran7CoverPngProvider()
{
    // 快滑每帧最多提交三张，低核机器给界面线程留出余量。
    m_workers.setMaxThreadCount(qBound(1, m_workers.maxThreadCount() - 1, 3));
}

void Oran7CoverPngProvider::install(QQmlEngine& engine)
{
    auto* provider = new Oran7CoverPngProvider;
    engine.addImageProvider(QStringLiteral("oran7coverpng"), provider);
    QQmlEngine::setObjectOwnership(provider, QQmlEngine::CppOwnership);
    engine.rootContext()->setContextProperty(QStringLiteral("Oran7CoverPng"), provider);
}

QUrl Oran7CoverPngProvider::sourceFor(const QUrl& original, int side, qreal devicePixelRatio) const
{
    if (!isLocalPng(original))
        return original;
    const int scale = qCeil(qBound(qreal(1), devicePixelRatio, qreal(9)));
    // 保留完整原 URL 的缓存身份。物理解码尺寸独立于 Image 对 provider 的 DPR 换算。
    const auto key = original.toEncoded().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QUrl(QStringLiteral("image://oran7coverpng/%1/%2/%3")
                    .arg(qBound(1, side, 512)).arg(scale).arg(QString::fromLatin1(key)));
}

QQuickImageResponse* Oran7CoverPngProvider::requestImageResponse(const QString& id, const QSize&)
{
    const auto parts = QStringView(id).split(QLatin1Char('/'));
    if (parts.size() == 3) {
        const int side = parts[0].toInt();
        const int scale = parts[1].toInt();
        const auto original = QUrl::fromEncoded(QByteArray::fromBase64(parts[2].toLatin1(), QByteArray::Base64UrlEncoding));
        if (side > 0 && side <= 512 && scale > 0 && scale <= 9 && isLocalPng(original))
            return new Oran7CoverPngResponse(m_workers, original.toLocalFile(), side, scale);
    }
    return new Oran7CoverPngResponse(m_workers, {}, 0, 1);
}
