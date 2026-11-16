#include "interactions.h"

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <QScreen>
#include <mutex>
#include <QWheelEvent>

#include "corpus.h"
#include "dictionary.h"
#include "corpus.h"
#include "searchindex.h"
#include "virtualfiles.h"
#include "entrycontroller.h"
#include "entryview.h"
#include "framemeter.h"
#include "searchindex.h"
#include "searchmodel.h"
#include "system.h"
#include "virtualfiles.h"

namespace bench {
int runInteractionsChild(cald::app::Application &app, const QString &corpus, const QString &indexFile, int samples)
{
    Dictionary dictionary(nullptr);
    if (!dictionary.openCorpusWithIndex(corpus, indexFile)) return 3;
    QQmlApplicationEngine engine;
    auto *window = cald::app::loadMainWindow(engine);
    if (!window) return 4;
    window->resize(1200, 800);
    auto *lookup = window->findChild<QQuickItem *>(QStringLiteral("lookupPage"));
    auto *field = lookup ? lookup->property("field").value<QQuickItem *>() : nullptr;
    auto *list = lookup ? lookup->property("resultList").value<QQuickItem *>() : nullptr;
    auto *results = lookup ? qobject_cast<SearchModel *>(lookup->property("results").value<QObject *>()) : nullptr;
    auto *controller = window->findChild<EntryController *>(QStringLiteral("entryController"));
    auto *view = window->findChild<EntryView *>(QStringLiteral("entryView"));
    if (!field || !list || !results || !controller || !view) return 5;
    FrameMeter meter(window);
    if (meter.waitForFrameShowing([&] { return window->isExposed() && field->isVisible(); }) < 0) return 6;
    QEventLoop settle;
    QTimer::singleShot(500, &settle, &QEventLoop::quit);
    settle.exec();

    qint64 maximumTask = 0;
    app.setWatchdogObserver([&](qint64 nanos) { maximumTask = qMax(maximumTask, nanos); });
    // Clear the observer before its captured local leaves scope, including
    // error paths. The application keeps running during engine destruction.
    struct Reset { cald::app::Application &app; ~Reset() { app.setWatchdogObserver({}); } } reset{app};
    QJsonArray first;
    QJsonArray complete;
    const QStringList queries{QStringLiteral("*ing"), QStringLiteral("a*"), QStringLiteral("r?n"), QStringLiteral("cat | dog | bird")};
    for (int sample = 0; sample < qMax(samples, 4); ++sample) {
        const QString query = queries.at(sample % queries.size());
        field->setProperty("text", query);
        field->forceActiveFocus();
        const qint64 started = bootTimeNs();
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &press);
        QCoreApplication::sendEvent(window, &release);
        const qint64 shown = meter.waitForFrameShowing([&] {
            auto *item = list->property("currentItem").value<QQuickItem *>();
            return results->query() == query && !results->isSearching() && results->rowCount() > 0
                && list->isVisible() && item && item->isVisible();
        });
        if (shown < 0) return 7;
        // SearchModel publishes its complete result set atomically. First
        // visible rows and the complete virtual list therefore share a frame.
        first.append(double(shown - started) / 1e6);
        complete.append(double(shown - started) / 1e6);
    }

    // Identify the longest original entry by its uncompressed XML payload,
    // rather than assuming that a particular title remains the largest.
    QString longest;
    qint64 largest = -1;
    const auto &files = dictionary.corpus()->collection(QStringLiteral("fs"));
    for (const auto &entry : dictionary.index()->entries()) {
        const auto range = files.contentRange(entry.fileRow);
        if (range.second - range.first > largest) {
            largest = range.second - range.first;
            longest = dictionary.index()->string(entry.id);
        }
    }
    controller->open(longest);
    if (meter.waitForFrameShowing([&] {
        return controller->entryId() == longest && !controller->isLoading() && controller->document()
            && controller->document()->laidOut == int(controller->document()->paragraphs.size());
    }, 15000) < 0) return 8;
    auto *flick = controller->flickable();
    if (!flick) return 9;
    view->forceActiveFocus();
    const qreal initial = flick->property("contentY").toReal();
    const qreal range = flick->property("contentHeight").toReal() - flick->height();
    const int distance = qMax(32, int(range / 150));
    struct FrameSamples { std::mutex lock; QJsonArray values; qint64 previous = 0; };
    auto frameSamples = std::make_shared<FrameSamples>();
    QEventLoop scrolling;
    QTimer wheel;
    wheel.setInterval(16);
    int ticks = 0;
    QObject observations;
    const auto frameConnection = QObject::connect(window, &QQuickWindow::frameSwapped, &observations, [frameSamples] {
        const qint64 now = bootTimeNs();
        std::lock_guard lock(frameSamples->lock);
        if (frameSamples->previous > 0) frameSamples->values.append(double(now - frameSamples->previous) / 1e6);
        frameSamples->previous = now;
    }, Qt::DirectConnection); // timestamp presentation, not a delayed GUI delivery
    QObject::connect(&wheel, &QTimer::timeout, &scrolling, [&] {
        const QPointF position = flick->mapToScene(QPointF(flick->width() / 2, flick->height() / 2));
        QWheelEvent event(position, window->mapToGlobal(position), QPoint(0, -distance), QPoint(0, -120), Qt::NoButton,
            Qt::NoModifier, Qt::NoScrollPhase, false);
        event.setTimestamp(ulong(bootTimeNs() / 1000000));
        QCoreApplication::sendEvent(window, &event);
        ++ticks;
        if ((ticks >= 180 && flick->property("contentY").toReal() >= range - 2) || ticks >= 900) {
            wheel.stop();
            QTimer::singleShot(50, &scrolling, &QEventLoop::quit);
        }
    });
    wheel.start();
    scrolling.exec();
    QObject::disconnect(frameConnection);
    QJsonArray frames;
    { std::lock_guard lock(frameSamples->lock); frames = frameSamples->values; }
    const bool moved = flick->property("contentY").toReal() >= range - 2;
    if (!moved || frames.size() < 100) {
        QTextStream(stderr) << "Scroll measurement incomplete: frames=" << frames.size() << ", initial=" << initial
            << ", final=" << flick->property("contentY").toReal() << ", range=" << range << ", step=" << distance
            << ", visible=" << flick->isVisible() << '\n';
        return 10;
    }
    app.setWatchdogObserver({});
    const auto api = window->rendererInterface()->graphicsApi();
    const QString graphics = api == QSGRendererInterface::Software ? QStringLiteral("software")
        : api == QSGRendererInterface::OpenGL ? QStringLiteral("opengl")
        : api == QSGRendererInterface::Vulkan ? QStringLiteral("vulkan") : QStringLiteral("other");
    QTextStream(stdout) << QJsonDocument(QJsonObject{
        {QStringLiteral("wildcard_first_ms"), first}, {QStringLiteral("wildcard_complete_ms"), complete},
        {QStringLiteral("scroll_frame_ms"), frames}, {QStringLiteral("interface_task_ms"), QJsonArray{double(maximumTask) / 1e6}},
        {QStringLiteral("scroll_entry"), longest}, {QStringLiteral("scroll_xml_bytes"), largest},
        {QStringLiteral("scroll_final_y"), flick->property("contentY").toReal()},
        {QStringLiteral("context"), QJsonObject{{QStringLiteral("platform"), QGuiApplication::platformName()},
            {QStringLiteral("graphics_backend"), graphics}, {QStringLiteral("device_pixel_ratio"), window->effectiveDevicePixelRatio()},
            {QStringLiteral("screen_refresh_hz"), window->screen()->refreshRate()}, {QStringLiteral("scroll_entry"), longest},
            {QStringLiteral("scroll_xml_bytes"), largest}, {QStringLiteral("scroll_final_y"), flick->property("contentY").toReal()}}}
    }).toJson(QJsonDocument::Compact) << '\n';
    return 0;
}
}
