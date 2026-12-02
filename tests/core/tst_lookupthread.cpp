#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>

#include "indexmanager.h"
#include "lookupthread.h"
#include "queryengine.h"
#include "searchindex.h"
#include "testindex.h"

using cald::IndexManager;
using cald::LookupThread;
using namespace cald::index;

namespace {

QByteArray fileHash(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return hash.result().toHex();
}

bool waitForState(IndexManager &manager, IndexManager::State wanted, int timeoutMs = 60000)
{
    QElapsedTimer timer;
    timer.start();
    while (manager.state() != wanted && timer.elapsed() < timeoutMs) {
        QTest::qWait(10);
    }
    return manager.state() == wanted;
}

}

class LookupThreadTest : public QObject
{
    Q_OBJECT

    std::shared_ptr<const cald::SearchIndex> m_index;
    QTemporaryDir m_work{QStringLiteral(CALD_TEST_WORK_DIR "/lookup-XXXXXX")};
    QString m_corpusCopy;

private Q_SLOTS:
    void initTestCase()
    {
        m_index = openTestIndex();
    }

    // A superseded request never delivers, even when it finishes after the
    // newer one was submitted.
    void supersededResultsAreDropped()
    {
        if (!m_index) {
            QSKIP("needs the full-corpus index");
        }
        LookupThread thread;
        const cald::QueryEngine engine(*m_index);
        std::atomic<bool> released = false;
        QStringList delivered;
        thread.submit(0, [&](const LookupThread::Cancelled &) {
            while (!released) {
                QThread::msleep(1);
            }
            return std::any(engine.search(QStringLiteral("*ing"), Dictionary)); // runs to completion, ignoring cancellation
        }, [&](std::any, std::exception_ptr) { delivered << QStringLiteral("*ing"); });
        std::vector<cald::SearchResult> look;
        thread.submit(0, [&](const LookupThread::Cancelled &cancelled) { return std::any(engine.search(QStringLiteral("look"), Dictionary, 0, cancelled)); },
                      [&](std::any result, std::exception_ptr) {
                          delivered << QStringLiteral("look");
                          look = std::any_cast<std::vector<cald::SearchResult>>(result);
                      });
        released = true;
        QTRY_COMPARE(delivered, QStringList{QStringLiteral("look")});
        QTest::qWait(50);
        QCOMPARE(delivered, QStringList{QStringLiteral("look")});
        QVERIFY(!look.empty());
    }

    void cancellationReachesRunningWork()
    {
        LookupThread thread;
        std::atomic<bool> sawCancel = false;
        std::atomic<bool> started = false;
        bool delivered = false;
        thread.submit(1, [&](const LookupThread::Cancelled &cancelled) {
            started = true;
            while (!cancelled()) {
                QThread::msleep(1);
            }
            sawCancel = true;
            return std::any();
        }, [&](std::any, std::exception_ptr) { delivered = true; });
        QTRY_VERIFY(started);
        thread.cancel(1);
        QTRY_VERIFY(sawCancel);
        QTest::qWait(20);
        QVERIFY(!delivered);
    }

    // Background work gives way: once any other request is waiting behind it,
    // it reads as cancelled, stops, and its result is not delivered; the
    // waiting request runs next. Alone, background work completes.
    void backgroundWorkGivesWayToRequests()
    {
        LookupThread thread;
        cald::RequestChannel background;
        std::atomic<bool> started = false;
        std::atomic<bool> sawCancel = false;
        bool backgroundDelivered = false;
        thread.submitBackground(background, [&](const LookupThread::Cancelled &cancelled) {
            started = true;
            QElapsedTimer timer;
            timer.start();
            while (!cancelled() && timer.elapsed() < 5000) {
                QThread::msleep(1);
            }
            sawCancel = cancelled();
            return std::any(true);
        }, [&](std::any, std::exception_ptr) { backgroundDelivered = true; });
        QTRY_VERIFY(started);
        QElapsedTimer waited;
        waited.start();
        bool lookupDelivered = false;
        thread.submit(0, [](const LookupThread::Cancelled &) { return std::any(1); }, [&](std::any, std::exception_ptr) { lookupDelivered = true; });
        QTRY_VERIFY(lookupDelivered);
        QVERIFY2(waited.elapsed() < 1000, qPrintable(QString::number(waited.elapsed())));
        QVERIFY(sawCancel);
        QTest::qWait(50);
        QVERIFY(!backgroundDelivered);

        // With nothing waiting, it runs to completion and is delivered.
        bool alone = false;
        thread.submitBackground(background, [](const LookupThread::Cancelled &cancelled) { return std::any(!cancelled()); },
                                [&](std::any result, std::exception_ptr) { alone = std::any_cast<bool>(result); });
        QTRY_VERIFY(alone);
    }

    void channelsAreIndependent()
    {
        LookupThread thread;
        QStringList delivered;
        thread.submit(2, [](const LookupThread::Cancelled &) { return std::any(1); }, [&](std::any, std::exception_ptr) { delivered << QStringLiteral("a"); });
        thread.submit(3, [](const LookupThread::Cancelled &) { return std::any(2); }, [&](std::any, std::exception_ptr) { delivered << QStringLiteral("b"); });
        QTRY_COMPARE(delivered.size(), 2);
    }

    void viewChannelsStayIndependentAndDieWithTheirOwner()
    {
        LookupThread thread;
        cald::RequestChannel first;
        auto second = std::make_unique<cald::RequestChannel>();
        std::atomic<bool> started{false};
        std::atomic<bool> release{false};
        bool obsolete = false;
        bool current = false;
        thread.submit(first, [&](const LookupThread::Cancelled &cancelled) {
            started = true;
            while (!release.load() && !cancelled()) QThread::msleep(1);
            return std::any();
        }, [&](std::any, std::exception_ptr) { obsolete = true; });
        QTRY_VERIFY(started.load());
        thread.submit(*second, [](const LookupThread::Cancelled &) { return std::any(); },
            [&](std::any, std::exception_ptr) { obsolete = true; });
        second.reset(); // queued work cannot call back into a deleted view
        thread.cancel(first);
        thread.submit(first, [](const LookupThread::Cancelled &) { return std::any(); },
            [&](std::any, std::exception_ptr) { current = true; });
        release = true;
        QTRY_VERIFY(current);
        QVERIFY(!obsolete);
    }

    void errorsAreDelivered()
    {
        LookupThread thread;
        QString message;
        thread.submit(0, [](const LookupThread::Cancelled &) -> std::any { throw cald::QueryError(QStringLiteral("bad")); },
                      [&](std::any, std::exception_ptr error) {
                          try {
                              std::rethrow_exception(error);
                          } catch (const cald::QueryError &e) {
                              message = e.message();
                          }
                      });
        QTRY_COMPARE(message, QStringLiteral("bad"));
    }

    void indexLifecycle()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        if (corpus.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS to run the index lifecycle test");
        }
        // A private copy, so file times can change without touching the original.
        m_corpusCopy = m_work.filePath(QStringLiteral("CALD3"));
        QCOMPARE(QProcess::execute(QStringLiteral("cp"), {QStringLiteral("-r"), QStringLiteral("--reflink=auto"), corpus, m_corpusCopy}), 0);
        const QString cache = m_work.filePath(QStringLiteral("cache"));
        const QString data = m_work.filePath(QStringLiteral("data"));
        QDir().mkpath(cache);
        QDir().mkpath(data);
        QFile personal(data + QStringLiteral("/personal.sqlite"));
        QVERIFY(personal.open(QIODevice::WriteOnly));
        personal.write("personal data");
        personal.close();
        QFile stray(cache + QStringLiteral("/unrelated.txt"));
        QVERIFY(stray.open(QIODevice::WriteOnly));
        stray.write("not an index");
        stray.close();
        const QByteArray personalHash = fileHash(personal.fileName());

        // First launch builds, with progress.
        QString firstIndex;
        {
            IndexManager manager(m_corpusCopy, cache);
            QSignalSpy progress(&manager, &IndexManager::progress);
            manager.start();
            QVERIFY(waitForState(manager, IndexManager::State::Ready));
            QVERIFY(progress.count() > 10);
            firstIndex = manager.index()->path();
            QVERIFY(QFile::exists(firstIndex));
        }
        // Next launch opens it without building.
        {
            IndexManager manager(m_corpusCopy, cache);
            QSignalSpy states(&manager, &IndexManager::stateChanged);
            QElapsedTimer timer;
            timer.start();
            manager.start();
            QVERIFY(waitForState(manager, IndexManager::State::Ready));
            qInfo("reopened in %lld ms", qlonglong(timer.elapsed()));
            for (const QList<QVariant> &state : states) {
                QVERIFY(state.at(0).value<IndexManager::State>() != IndexManager::State::Building);
            }
            QCOMPARE(manager.index()->path(), firstIndex);
        }
        // A changed original file: rebuilt; the old index goes, nothing else does.
        QFile touched(m_corpusCopy + QStringLiteral("/LICENSE.txt"));
        QVERIFY(touched.open(QIODevice::ReadWrite));
        QVERIFY(touched.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime));
        touched.close();
        {
            IndexManager manager(m_corpusCopy, cache);
            QSignalSpy states(&manager, &IndexManager::stateChanged);
            manager.start();
            QVERIFY(waitForState(manager, IndexManager::State::Ready));
            bool built = false;
            for (const QList<QVariant> &state : states) {
                built |= state.at(0).value<IndexManager::State>() == IndexManager::State::Building;
            }
            QVERIFY(built);
            QVERIFY(manager.index()->path() != firstIndex);
            QVERIFY(!QFile::exists(firstIndex));
        }
        QCOMPARE(fileHash(personal.fileName()), personalHash);
        QVERIFY(QFile::exists(stray.fileName()));

        // A damaged index is rebuilt.
        const QStringList indexes = QDir(cache).entryList({QStringLiteral("index-*.cidx")}, QDir::Files);
        QCOMPARE(indexes.size(), 1);
        QFile damaged(cache + u'/' + indexes.constFirst());
        QVERIFY(damaged.resize(damaged.size() - 8));
        {
            IndexManager manager(m_corpusCopy, cache);
            manager.start();
            QVERIFY(waitForState(manager, IndexManager::State::Building, 10000));
            QVERIFY(waitForState(manager, IndexManager::State::Ready));
            cald::SearchIndex::open(manager.index()->path(), {}, true);
        }
        // Cancelling a first build leaves no index.
        const QString cache2 = m_work.filePath(QStringLiteral("cache2"));
        {
            IndexManager manager(m_corpusCopy, cache2);
            connect(&manager, &IndexManager::progress, &manager, [&](const QString &stage) {
                if (stage == u"entries") {
                    manager.cancel();
                }
            });
            manager.start();
            QVERIFY(waitForState(manager, IndexManager::State::Cancelled));
            QVERIFY(!manager.index());
        }
        QVERIFY(QDir(cache2).entryList({QStringLiteral("index-*.cidx")}, QDir::Files).isEmpty());
    }
};

QTEST_GUILESS_MAIN(LookupThreadTest)
#include "tst_lookupthread.moc"
