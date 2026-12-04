#pragma once

#include <QQuickImageProvider>
#include <QThreadPool>
#include <QUrl>

class Oran7CoverPngProvider final : public QQuickAsyncImageProvider
{
    Q_OBJECT

public:
    static void install(QQmlEngine& engine);

    Q_INVOKABLE QUrl sourceFor(const QUrl& original, int side, qreal devicePixelRatio) const;
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

private:
    Oran7CoverPngProvider();

    QThreadPool m_workers;
};
