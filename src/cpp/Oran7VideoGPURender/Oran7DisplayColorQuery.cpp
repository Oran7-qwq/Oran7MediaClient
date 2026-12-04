#include "Oran7DisplayColorQuery.h"
#include "Oran7Async.h"
#include <utility>

Oran7DisplayColorQuery::Oran7DisplayColorQuery(Query query, QObject* parent)
    : QObject(parent), m_query(std::move(query))
{
}

Oran7DisplayColorQuery::~Oran7DisplayColorQuery()
{
    m_task.cancel();
}

void Oran7DisplayColorQuery::invalidate()
{
    ++m_revision;
    m_requestedMonitor.clear();
    m_cachedMonitor.clear();
    m_hasCache = false;
    m_pending = false;
    // 运行中的驱动调用不能强杀，允许其返回，但代际失效后不得更新窗口。
}

void Oran7DisplayColorQuery::request(const QString& monitor, bool force)
{
    if (monitor.isEmpty())
        return;
    if (!force && monitor == m_requestedMonitor && (m_busy || (m_hasCache && monitor == m_cachedMonitor)))
        return;
    m_requestedMonitor = monitor;
    ++m_revision;
    m_pending = true;
    if (!m_busy)
        start();
}

void Oran7DisplayColorQuery::start()
{
    if (m_requestedMonitor.isEmpty())
        return;
    m_pending = false;
    m_busy = true;
    const auto monitor = m_requestedMonitor;
    const auto revision = m_revision;
    m_task = Oran7Async::run(this,
        [query = m_query, monitor] {
            try { return query(monitor); }
            catch (...) { return Oran7DisplayColor{}; }
        },
        [this, monitor, revision](const Oran7DisplayColor& color) {
            m_busy = false;
            if (revision == m_revision && monitor == m_requestedMonitor && color.valid) {
                m_cachedMonitor = monitor;
                m_hasCache = true;
                emit colorReady(color.hdr, color.whiteNits);
            }
            if (m_pending && !m_busy)
                start();
        });
    if (!m_task.isValid())
        m_busy = false;
}
