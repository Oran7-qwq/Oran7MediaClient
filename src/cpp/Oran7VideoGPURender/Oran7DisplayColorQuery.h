#pragma once

#include "Oran7TaskHandle.h"
#include <QObject>
#include <QString>
#include <functional>

struct Oran7DisplayColor
{
    bool valid = false;
    bool hdr = false;
    float whiteNits = 80;
};

// 显示驱动查询串行合并；后台只接收显示器名称，不借用窗口或其它 QObject。
class Oran7DisplayColorQuery : public QObject
{
    Q_OBJECT
  public:
    using Query = std::function<Oran7DisplayColor(const QString&)>;
    explicit Oran7DisplayColorQuery(Query query, QObject* parent = nullptr);
    ~Oran7DisplayColorQuery() override;
    void request(const QString& monitor, bool force = false);
    void invalidate();
  signals:
    void colorReady(bool hdr, float whiteNits);
  private:
    void start();
    Query m_query;
    Oran7TaskHandle m_task;
    QString m_requestedMonitor;
    QString m_cachedMonitor;
    quint64 m_revision = 0;
    bool m_busy = false;
    bool m_pending = false;
    bool m_hasCache = false;
};
