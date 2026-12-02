#pragma once

#include <QObject>
#include <QThread>

#include <any>
#include <atomic>
#include <functional>
#include <memory>

namespace cald {

// Each model/view owns its cancellation independently of the shared worker.
class RequestChannel
{
public:
    RequestChannel() = default;
    ~RequestChannel() { cancel(); }
    RequestChannel(const RequestChannel &) = delete;
    RequestChannel &operator=(const RequestChannel &) = delete;
    void cancel() { m_generation->fetch_add(1); }
private:
    friend class LookupThread;
    std::shared_ptr<std::atomic<quint64>> m_generation = std::make_shared<std::atomic<quint64>>(0);
};

/*
 * The one thread that evaluates queries and builds entries, so requests run
 * in order and its caches need no locks. Work is submitted on a channel
 * ("search", "entry", ...). Submitting again on a channel supersedes the
 * earlier request: if it has not started it is skipped, if it is running its
 * `cancelled()` turns true, and its result is never delivered. `done` runs on
 * the thread of `LookupThread` (the interface thread) only for the newest
 * request of its channel.
 */
class LookupThread : public QObject
{
    Q_OBJECT

public:
    using Cancelled = std::function<bool()>;
    using Work = std::function<std::any(const Cancelled &cancelled)>;
    using Done = std::function<void(std::any result, std::exception_ptr error)>;

    explicit LookupThread(QObject *parent = nullptr);
    ~LookupThread() override;

    // Returns the request's generation on its channel.
    quint64 submit(int channel, Work work, Done done);
    quint64 submit(RequestChannel &channel, Work work, Done done);
    // Speculative work (building what the user may open next): besides being
    // superseded on its channel, it counts as cancelled while any other
    // request waits behind it, so it never delays one.
    quint64 submitBackground(RequestChannel &channel, Work work, Done done);
    void cancel(int channel);
    void cancel(RequestChannel &channel) { channel.cancel(); }
    bool isCurrent(int channel, quint64 generation) const;

    static constexpr int ChannelCount = 8;
    // Channels the application uses.
    // Discovery pages (SMART, advanced search) search and build on their own
    // channels, so they never supersede the main lookup.
    enum Channel { Search = 0, Entry = 1, EntryRest = 2, Prefetch = 3, DiscoverySearch = 4, DiscoveryEntry = 5, DiscoveryEntryRest = 6, Warmup = 7 };

private:
    quint64 submitGeneration(std::shared_ptr<std::atomic<quint64>> current, Work work, Done done, bool background = false);
    QThread m_thread;
    QObject *m_worker = nullptr; // lives on m_thread
    std::shared_ptr<std::atomic<quint64>[]> m_generations;
    std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);
    // Requests submitted and not yet started, other than background ones.
    std::shared_ptr<std::atomic<int>> m_waiting = std::make_shared<std::atomic<int>>(0);
};

}
