#pragma once

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QLoggingCategory>
#include <QMetaEnum>
#include <QThread>
#include <functional>

Q_DECLARE_LOGGING_CATEGORY(lcWatchdog)

namespace cald {

// Interface-thread budget from the responsiveness spec.
inline constexpr qint64 WatchdogLimitMs = 50;

QString describeEvent(const QObject *receiver, const QEvent *event);

/*
 * Wraps an application class and logs every top-level event delivery on the
 * main thread that runs longer than WatchdogLimitMs. Timers and queued calls
 * are events too, so they are covered. Nested deliveries (an event sent from
 * inside another handler) are attributed to the outermost one.
 */
template<typename Base>
class Watched : public Base
{
public:
    using Base::Base;

    void setWatchdogEnabled(bool enabled)
    {
        m_enabled = enabled;
    }

    // Benchmark observer; receives the duration of each outermost GUI event
    // in nanoseconds. Release builds otherwise keep the watchdog disabled.
    void setWatchdogObserver(std::function<void(qint64)> observer) { m_observer = std::move(observer); }

    bool notify(QObject *receiver, QEvent *event) override
    {
        // Worker event loops must neither race on the GUI nesting depth nor
        // suppress observation of an overlapping interface event.
        if (QThread::currentThread() != this->thread()) return Base::notify(receiver, event);
        if ((!m_enabled && !m_observer) || m_depth > 0) {
            ++m_depth;
            const bool result = Base::notify(receiver, event);
            --m_depth;
            return result;
        }
        // Describe before delivery: the handler may delete the receiver or event.
        QElapsedTimer timer;
        timer.start();
        const QString description = describeEvent(receiver, event);
        ++m_depth;
        const bool result = Base::notify(receiver, event);
        --m_depth;
        const qint64 nanos = timer.nsecsElapsed();
        const qint64 elapsed = nanos / 1000000;
        if (m_observer) m_observer(nanos);
        if (m_enabled && elapsed > WatchdogLimitMs) {
            qCWarning(lcWatchdog).noquote() << "interface thread blocked for" << elapsed << "ms by" << description;
        }
        return result;
    }

private:
    bool m_enabled = true;
    int m_depth = 0;
    std::function<void(qint64)> m_observer;
};

}
