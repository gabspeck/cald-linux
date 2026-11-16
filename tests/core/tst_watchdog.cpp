#include <QElapsedTimer>
#include <QTest>
#include <QTimer>
#include <atomic>

#include "watchdog.h"

namespace {

QStringList records;
QtMessageHandler previous = nullptr;

void capture(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (type == QtWarningMsg && qstrcmp(context.category, "cald3.watchdog") == 0) {
        records.append(message);
    }
    previous(type, context, message);
}

void busy(int milliseconds)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < milliseconds) {
    }
}

}

class WatchdogTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // QTest installs its own handler in qExec, so chain to it from here.
        previous = qInstallMessageHandler(capture);
    }

    void init()
    {
        records.clear();
    }

    void logsOneSlowTimer()
    {
        QTimer slow;
        slow.setObjectName(QStringLiteral("slow"));
        slow.setSingleShot(true);
        connect(&slow, &QTimer::timeout, this, [] { busy(60); });
        QTimer fast;
        fast.setSingleShot(true);
        connect(&fast, &QTimer::timeout, this, [] { busy(5); });
        slow.start(0);
        fast.start(0);
        QTest::qWait(150);

        QCOMPARE(records.size(), 1);
        QVERIFY2(records.constFirst().contains(u"Timer to QTimer \"slow\""), qPrintable(records.constFirst()));
    }

    void ignoresNestedDeliveries()
    {
        // A slow handler that sends another event is one record, not two.
        QTimer outer;
        outer.setSingleShot(true);
        connect(&outer, &QTimer::timeout, this, [this] {
            busy(30);
            QEvent event(QEvent::User);
            QCoreApplication::sendEvent(this, &event);
            busy(30);
        });
        outer.start(0);
        QTest::qWait(150);
        QCOMPARE(records.size(), 1);
    }
    void benchmarkObserverWorksWhenLoggingIsDisabled()
    {
        auto *app = static_cast<cald::Watched<QCoreApplication> *>(QCoreApplication::instance());
        qint64 longest = 0;
        app->setWatchdogEnabled(false);
        app->setWatchdogObserver([&](qint64 nanos) { longest = qMax(longest, nanos); });
        QTimer::singleShot(0, this, [] { busy(60); });
        QTest::qWait(150);
        app->setWatchdogObserver({});
        app->setWatchdogEnabled(true);
        QVERIFY(longest >= 60000000);
        QVERIFY(records.isEmpty());
    }
    void aWorkerEventCannotSuppressTheGuiObserver()
    {
        auto *app = static_cast<cald::Watched<QCoreApplication> *>(QCoreApplication::instance());
        QThread worker;
        auto *receiver = new QObject;
        receiver->moveToThread(&worker);
        connect(&worker, &QThread::finished, receiver, &QObject::deleteLater);
        std::atomic<bool> started{false};
        std::atomic<bool> release{false};
        qint64 longest = 0;
        app->setWatchdogEnabled(false);
        app->setWatchdogObserver([&](qint64 nanos) { longest = qMax(longest, nanos); });
        worker.start();
        QMetaObject::invokeMethod(receiver, [&] {
            started = true;
            while (!release.load()) QThread::msleep(1);
        });
        QTest::qWaitFor([&] { return started.load(); }, 2000);
        QTimer::singleShot(0, this, [] { busy(60); });
        QTest::qWait(100);
        release = true;
        worker.quit();
        worker.wait();
        app->setWatchdogObserver({});
        app->setWatchdogEnabled(true);
        QVERIFY(started.load());
        QVERIFY(longest >= 60000000);
    }
};

int main(int argc, char *argv[])
{
    cald::Watched<QCoreApplication> app(argc, argv);
    WatchdogTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_watchdog.moc"
