#include "framemeter.h"

#include <QCoreApplication>
#include <QEvent>
#include <QQuickWindow>
#include <QTimer>

#include "system.h"

namespace bench {

FrameMeter::FrameMeter(QQuickWindow *window)
    : QObject(window)
    , m_window(window)
{
    connect(window, &QQuickWindow::beforeSynchronizing, this, [this] {
        const qint64 frame = m_synced.fetch_add(1) + 1;
        std::lock_guard lock(m_mutex);
        if (m_shown && m_target.load() < 0 && m_shown()) {
            m_target.store(frame);
        }
    }, Qt::DirectConnection);
    connect(window, &QQuickWindow::afterRendering, this, [this] {
        m_rendered.store(m_synced.load());
    }, Qt::DirectConnection);
    connect(window, &QQuickWindow::frameSwapped, this, [this] {
        std::lock_guard lock(m_mutex);
        const qint64 target = m_target.load();
        if (target >= 0 && m_rendered.load() >= target && m_presented.load() < 0) {
            const qint64 presented = bootTimeNs();
            if (m_onPresented) m_onPresented();
            m_presented.store(presented);
        }
    }, Qt::DirectConnection);
}

qint64 FrameMeter::waitForFrameShowing(const std::function<bool()> &shown, int timeoutMs, const std::function<void()> &onPresented)
{
    {
        std::lock_guard lock(m_mutex);
        m_shown = shown;
        m_onPresented = onPresented;
        m_target.store(-1);
        m_presented.store(-1);
    }
    // Run the real event loop. Spinning processEvents and requesting frames
    // on every iteration makes a waiting application consume a whole core;
    // in command measurements it even competes with the launcher for quota.
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    const auto presented = connect(m_window, &QQuickWindow::frameSwapped, &loop, [&] {
        if (m_presented.load() >= 0) loop.quit();
    }, Qt::QueuedConnection);
    // State which needs no repaint must still be observed by a frame, at
    // most at the 60 Hz target. Actual view changes request their own frame.
    QTimer repaint;
    repaint.setInterval(16);
    connect(&repaint, &QTimer::timeout, m_window, &QQuickWindow::update);
    repaint.start();
    deadline.start(timeoutMs);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    m_window->update();
    loop.exec();
    disconnect(presented);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    const qint64 result = m_presented.load();
    std::lock_guard lock(m_mutex);
    m_shown = nullptr;
    m_onPresented = nullptr;
    return result;
}

}
