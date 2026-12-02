#include "lookupthread.h"

#include <QPointer>

#include "compressedcolumn.h"
#include "residentmemory.h"

namespace cald {

LookupThread::LookupThread(QObject *parent)
    : QObject(parent)
    , m_generations(new std::atomic<quint64>[ChannelCount]())
{
    m_thread.setObjectName(QStringLiteral("cald-lookup"));
    m_worker = new QObject;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
    QMetaObject::invokeMethod(m_worker, [] {
        // Entry and supplement reads repeat over the same blocks.
        BlockCache::setThreadBudget(16 * 1024 * 1024);
    });
}

LookupThread::~LookupThread()
{
    m_alive->store(false);
    for (int i = 0; i < ChannelCount; ++i) {
        m_generations[size_t(i)].fetch_add(1);
    }
    m_thread.quit();
    m_thread.wait();
}

quint64 LookupThread::submit(int channel, Work work, Done done)
{
    Q_ASSERT(channel >= 0 && channel < ChannelCount);
    return submitGeneration(std::shared_ptr<std::atomic<quint64>>(m_generations, &m_generations[size_t(channel)]), std::move(work), std::move(done));
}

quint64 LookupThread::submit(RequestChannel &channel, Work work, Done done)
{
    return submitGeneration(channel.m_generation, std::move(work), std::move(done));
}

quint64 LookupThread::submitBackground(RequestChannel &channel, Work work, Done done)
{
    return submitGeneration(channel.m_generation, std::move(work), std::move(done), true);
}

quint64 LookupThread::submitGeneration(std::shared_ptr<std::atomic<quint64>> current, Work work, Done done, bool background)
{
    const quint64 generation = current->fetch_add(1) + 1;
    auto alive = m_alive;
    auto waiting = m_waiting;
    if (!background) {
        waiting->fetch_add(1);
    }
    QPointer<LookupThread> owner(this);
    QMetaObject::invokeMethod(m_worker, [current, alive, waiting, background, generation, work = std::move(work), done = std::move(done), owner] {
        if (!background) {
            waiting->fetch_sub(1);
        }
        const Cancelled cancelled = [current, alive, waiting, background, generation] {
            return !alive->load(std::memory_order_relaxed) || current->load(std::memory_order_relaxed) != generation
                || (background && waiting->load(std::memory_order_relaxed) > 0);
        };
        if (cancelled()) {
            return; // superseded before it started
        }
        std::any result;
        std::exception_ptr error;
        try {
            result = work(cancelled);
        } catch (...) {
            error = std::current_exception();
        }
        if (!cancelled() && owner) {
            QMetaObject::invokeMethod(owner, [owner, current, alive, generation, done, result = std::move(result), error] {
                // Checked again here: a newer request may have arrived while
                // this result was queued.
                if (owner && alive->load() && current->load() == generation) {
                    done(result, error);
                }
            });
        }
        // After each request, once its result is on its way: a request over
        // many results maps tens of megabytes of scattered index pages, which
        // count as private memory until released. Trimming the heap costs
        // more, so it runs at most once a second.
        releaseMappings();
        releaseIdleMemory(1000);
    });
    return generation;
}

void LookupThread::cancel(int channel)
{
    m_generations[size_t(channel)].fetch_add(1);
}

bool LookupThread::isCurrent(int channel, quint64 generation) const
{
    return m_generations[size_t(channel)].load() == generation;
}

}
