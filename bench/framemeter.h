#pragma once

#include <QObject>

#include <atomic>
#include <functional>
#include <mutex>

class QQuickWindow;

namespace bench {

/*
 * Finds the presentation time of the first frame that shows a result.
 *
 * The predicate is evaluated when a frame synchronizes the scene
 * (beforeSynchronizing, with the interface thread blocked), so a state that
 * holds then is contained in that frame. The frame's frameSwapped gives its
 * presentation time. Frames that animate but do not render (nothing changed)
 * are not counted, since they never synchronize.
 */
class FrameMeter : public QObject
{
    Q_OBJECT

public:
    explicit FrameMeter(QQuickWindow *window);

    // Waits until `shown` holds at a frame's synchronization and that frame is
    // presented. Returns the presentation time on the bootTimeNs() clock, or
    // -1 on timeout.
    qint64 waitForFrameShowing(const std::function<bool()> &shown, int timeoutMs = 5000,
                              const std::function<void()> &onPresented = {});
    qint64 framesRendered() const
    {
        return m_synced.load();
    }

private:
    QQuickWindow *m_window;
    std::mutex m_mutex; // guards m_shown between the interface and render threads
    std::function<bool()> m_shown;
    std::function<void()> m_onPresented;
    std::atomic<qint64> m_synced{0};
    std::atomic<qint64> m_rendered{0};
    std::atomic<qint64> m_target{-1};
    std::atomic<qint64> m_presented{-1}; // time of the first presented frame >= target
};

}
