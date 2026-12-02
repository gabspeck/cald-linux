#pragma once

#include <cstddef>

namespace cald {

/*
 * Mapped index and corpus pages count as the process's private memory once
 * touched, although the kernel keeps them in its page cache either way.
 * Random lookups touch a little in many places, and each fault maps a whole
 * page-cache folio, so the resident set grows towards the full file size.
 * Releasing the mapped pages drops them from the process but leaves them in
 * the page cache, so the next touch is a minor fault rather than a read.
 */
class ReleasableMapping
{
public:
    ReleasableMapping() = default;
    ~ReleasableMapping();
    ReleasableMapping(const ReleasableMapping &) = delete;
    ReleasableMapping &operator=(const ReleasableMapping &) = delete;

    // `data` must be a read-only shared file mapping; it must stay mapped
    // until this object is reset or destroyed.
    void reset(const void *data = nullptr, std::size_t size = 0);

private:
    const void *m_data = nullptr;
    std::size_t m_size = 0;
};

// Releases resident pages of every registered mapping (about 1 ms with tens
// of megabytes mapped, next to nothing otherwise). Safe to call from any
// thread.
void releaseMappings();

// releaseMappings(), then returns free heap pages to the system. Runs at most
// once per `minimumIntervalMs` (0 always runs); returns whether it ran. Safe
// to call from any thread.
bool releaseIdleMemory(int minimumIntervalMs = 0);

// Runs releaseIdleMemory() on a pool thread after `delayMs` on the calling
// thread's event loop; requests within the delay coalesce. Used after a
// large view closes, once its deferred deletions have run.
void releaseIdleMemoryLater(int delayMs = 1000);

}
