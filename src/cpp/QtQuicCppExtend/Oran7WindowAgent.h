#ifndef ORAN7WINDOWAGENT_H
#define ORAN7WINDOWAGENT_H

#include <QtCore/QObject>
#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QPointer>
#include <QtQml/qqml.h>
#include <QWKQuick/quickwindowagent.h>

class Oran7WindowAgent : public QWK::QuickWindowAgent, public QQmlParserStatus, private QAbstractNativeEventFilter
{
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    QML_NAMED_ELEMENT(Oran7WindowAgent)
    Q_PROPERTY(bool interactiveResizing READ interactiveResizing NOTIFY interactiveResizingChanged)

public:
    explicit Oran7WindowAgent(QObject *parent = nullptr);
    ~Oran7WindowAgent();

    void classBegin() override;
    void componentComplete() override;
    bool interactiveResizing() const { return m_interactiveResizing; }

signals:
    void interactiveResizingChanged();

private:
    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;
    void setInteractiveResizing(bool resizing);
    QPointer<QQuickWindow> m_window;
    bool m_trackingResize = false;
    bool m_inMoveResizeLoop = false;
    bool m_interactiveResizing = false;
};

#endif // ORAN7WINDOWAGENT_H
