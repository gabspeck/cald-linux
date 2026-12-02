#include "residentmemory.h"

#include <QCoreApplication>
#include <QMutex>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>

#include <malloc.h>
#include <sys/mman.h>
#include <unistd.h>

namespace cald {
namespace {
struct Range {
    const void *data;
    std::size_t size;
};

// The mutex also keeps a mapping from being unmapped while it is advised.
QMutex &registryMutex()
{
    static QMutex mutex;
    return mutex;
}

std::vector<Range> &registry()
{
    static std::vector<Range> ranges;
    return ranges;
}

std::atomic<std::int64_t> lastRelease{0};
std::atomic<bool> releaseScheduled{false};

std::int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

ReleasableMapping::~ReleasableMapping()
{
    reset();
}

void ReleasableMapping::reset(const void *data, std::size_t size)
{
    QMutexLocker lock(&registryMutex());
    auto &ranges = registry();
    if (m_data) {
        std::erase_if(ranges, [this](const Range &r) { return r.data == m_data; });
    }
    m_data = size ? data : nullptr;
    m_size = m_data ? size : 0;
    if (m_data) {
        ranges.push_back({m_data, m_size});
    }
}

bool releaseIdleMemory(int minimumIntervalMs)
{
    const std::int64_t now = nowMs();
    std::int64_t last = lastRelease.load(std::memory_order_relaxed);
    do {
        if (minimumIntervalMs > 0 && last != 0 && now - last < minimumIntervalMs) {
            return false;
        }
    } while (!lastRelease.compare_exchange_weak(last, now, std::memory_order_relaxed));

    releaseMappings();
    malloc_trim(0);
    return true;
}

void releaseMappings()
{
    QMutexLocker lock(&registryMutex());
    static const std::uintptr_t page = std::uintptr_t(sysconf(_SC_PAGESIZE));
    for (const Range &range : registry()) {
        // Read-only shared file mappings: dropping their page-table entries
        // cannot lose data; the pages stay in the page cache.
        const auto start = std::uintptr_t(range.data) & ~(page - 1);
        const auto end = std::uintptr_t(range.data) + range.size;
        madvise(reinterpret_cast<void *>(start), end - start, MADV_DONTNEED);
    }
}

void releaseIdleMemoryLater(int delayMs)
{
    if (!QCoreApplication::instance() || releaseScheduled.exchange(true)) {
        return;
    }
    QTimer::singleShot(delayMs, QCoreApplication::instance(), [] {
        releaseScheduled.store(false);
        QThreadPool::globalInstance()->start([] { releaseIdleMemory(); });
    });
}

}
