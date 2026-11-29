#include "blockcache.h"

#include <QHash>

#include <atomic>
#include <list>

namespace cald {

namespace {

std::atomic<quint64> nextSourceId{1};

struct CacheKey {
    quint64 source;
    qsizetype block;
    bool operator==(const CacheKey &) const = default;
};

size_t qHash(const CacheKey &key, size_t seed = 0)
{
    return qHashMulti(seed, key.source, key.block);
}

class ThreadCache
{
public:
    QByteArray find(const CacheKey &key)
    {
        const auto it = m_index.constFind(key);
        if (it == m_index.cend()) {
            return {};
        }
        m_order.splice(m_order.begin(), m_order, it.value());
        return it.value()->second;
    }

    void insert(const CacheKey &key, const QByteArray &value)
    {
        if (value.size() > m_budget) {
            return;
        }
        trim(m_budget - value.size());
        m_order.emplace_front(key, value);
        m_index.insert(key, m_order.begin());
        m_bytes += value.size();
    }

    void trim(qint64 limit)
    {
        while (!m_order.empty() && m_bytes > limit) {
            m_bytes -= m_order.back().second.size();
            m_index.remove(m_order.back().first);
            m_order.pop_back();
        }
    }

    void clear()
    {
        m_order.clear();
        m_index.clear();
        m_bytes = 0;
    }

    qint64 m_budget = 4 * 1024 * 1024;

private:
    std::list<std::pair<CacheKey, QByteArray>> m_order;
    QHash<CacheKey, std::list<std::pair<CacheKey, QByteArray>>::iterator> m_index;
    qint64 m_bytes = 0;
};

ThreadCache &threadCache()
{
    thread_local ThreadCache cache;
    return cache;
}

}

namespace BlockCache {

quint64 newSourceId()
{
    return nextSourceId.fetch_add(1);
}

QByteArray find(quint64 source, qsizetype block)
{
    return threadCache().find({source, block});
}

void insert(quint64 source, qsizetype block, const QByteArray &value)
{
    threadCache().insert({source, block}, value);
}

void setThreadBudget(qint64 bytes)
{
    threadCache().m_budget = bytes;
    threadCache().trim(bytes);
}

qint64 threadBudget()
{
    return threadCache().m_budget;
}

void clearThread()
{
    threadCache().clear();
}

}

}
