#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

#include "application.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "personallibrary.h"
#include "preferences.h"
#include "sessionstate.h"

class SessionStateTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_files;
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QString m_index;

    EntryController *controller() const { return m_window->findChild<EntryController *>(QStringLiteral("entryController")); }
    SessionState *session() const { return m_window->findChild<SessionState *>(QStringLiteral("sessionState")); }
    QQuickItem *lookup() const { return m_window->findChild<QQuickItem *>(QStringLiteral("lookupPage")); }
    bool lookUp(const QString &word)
    {
        if (!QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, word))) {
            return false;
        }
        return QTest::qWaitFor([&] { return !controller()->isLoading() && controller()->title() == word; }, 10000);
    }
    void drainWrites()
    {
        auto done = std::make_shared<bool>(false);
        PersonalLibrary::instance()->storage().transact([](QSqlDatabase &) { return QVariant(); }, [done](QVariant, QString) { *done = true; });
        QTRY_VERIFY(*done);
    }
    QJsonObject probe()
    {
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("CALD_TEST_INDEX"), m_index);
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--probe-session")});
        if (!child.waitForFinished(15000) || child.exitCode() != 0) {
            qWarning().noquote() << child.readAllStandardError();
            return {};
        }
        return QJsonDocument::fromJson(child.readAllStandardOutput()).object();
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for session persistence");
        }
        m_index = m_files.filePath(QStringLiteral("session.cidx"));
        QVERIFY(QFile::copy(index, m_index));
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, m_index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QTRY_VERIFY(session() && session()->restored());
    }

    void historyQueryAndGeometrySurviveRestartAndIndexDeletion()
    {
        m_window->resize(640, 520);
        m_window->setPosition(30, 40);
        QVERIFY(lookUp(QStringLiteral("run")));
        QTRY_COMPARE(controller()->document()->laidOut, int(controller()->document()->paragraphs.size()));
        QQuickItem *flick = m_window->findChild<QQuickItem *>(QStringLiteral("entryPage"))->property("entryFlickable").value<QQuickItem *>();
        QVERIFY(flick);
        flick->setProperty("contentY", 1500);
        QVERIFY(lookUp(QStringLiteral("dictionary")));
        controller()->back();
        QTRY_VERIFY(controller()->title() == u"run" && !controller()->isLoading());
        QTRY_COMPARE(flick->property("contentY").toInt(), 1500);
        lookup()->setProperty("searchText", QStringLiteral("unfinished query"));
        QTRY_COMPARE(session()->query(), QStringLiteral("unfinished query"));
        session()->flush();
        drainWrites();
        QVERIFY2(session()->errorMessage().isEmpty(), qPrintable(session()->errorMessage()));
        const auto expected = controller()->historyState();
        for (int pass = 0; pass < 2; ++pass) {
            if (pass == 1) {
                // Remove only this test's index. Its replacement has the same
                // corpus content identity, so saved history must still load.
                QVERIFY(QFile::remove(m_index));
                QProcess rebuild;
                rebuild.start(QStringLiteral(CALD_TOOL_PATH), {QStringLiteral("build-index"), QStringLiteral("--output"), m_index,
                                                               QStringLiteral("--corpus"), qEnvironmentVariable("CALD_TEST_CORPUS")});
                QVERIFY(rebuild.waitForFinished(30000));
                QCOMPARE(rebuild.exitCode(), 0);
            }
            const auto state = probe();
            QVERIFY(!state.isEmpty());
            QCOMPARE(state.value(QStringLiteral("query")).toString(), QStringLiteral("unfinished query"));
            QCOMPARE(state.value(QStringLiteral("width")).toInt(), 640);
            QCOMPARE(state.value(QStringLiteral("height")).toInt(), 520);
            QCOMPARE(state.value(QStringLiteral("x")).toInt(), 30);
            QCOMPARE(state.value(QStringLiteral("y")).toInt(), 40);
            QCOMPARE(state.value(QStringLiteral("entryId")).toString(), controller()->entryId());
            QCOMPARE(state.value(QStringLiteral("history")).toObject().value(QStringLiteral("position")).toInt(), expected.value(QStringLiteral("position")).toInt());
            QCOMPARE(state.value(QStringLiteral("history")).toObject().value(QStringLiteral("entries")).toArray().size(), 2);
            QCOMPARE(state.value(QStringLiteral("scroll")).toInt(), 1500);
            QVERIFY(state.value(QStringLiteral("forward")).toBool());
            QVERIFY(!state.value(QStringLiteral("entryBeforeFirstFrame")).toBool());
        }
    }

    void anEarlyLookupIsNotReplacedByRestoredHistory()
    {
        // Reopening invalidates history and schedules a new personal-state
        // read. Input before that read returns takes precedence over it.
        QVERIFY(m_dictionary->openCorpusWithIndex(qEnvironmentVariable("CALD_TEST_CORPUS"), m_index));
        QVERIFY(lookUp(QStringLiteral("ability")));
        QTRY_VERIFY(session()->restored());
        QTest::qWait(200);
        QCOMPARE(controller()->title(), QStringLiteral("ability"));
        QCOMPARE(lookup()->property("searchText").toString(), QStringLiteral("ability"));
    }

    void documentedLocationsMatchRunningApplication()
    {
        Preferences preferences;
        preferences.setTextSize(2);
        session()->flush();
        drainWrites();
        const QString personal = qEnvironmentVariable("XDG_DATA_HOME") + QStringLiteral("/cald3/personal.sqlite");
        QCOMPARE(PersonalLibrary::instance()->storage().path(), personal);
        QVERIFY(QFileInfo::exists(personal));
        QVERIFY(QFileInfo::exists(qEnvironmentVariable("XDG_CONFIG_HOME") + QStringLiteral("/cald3rc")));
        QVERIFY(QFileInfo::exists(qEnvironmentVariable("XDG_STATE_HOME") + QStringLiteral("/cald3staterc")));
    }
};

int main(int argc, char *argv[])
{
    const bool probe = argc == 2 && qstrcmp(argv[1], "--probe-session") == 0;
    QTemporaryDir config;
    QTemporaryDir data;
    if (!probe) {
        qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
        qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
        qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    }
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    if (probe) {
        Dictionary dictionary(nullptr);
        if (!dictionary.openCorpusWithIndex(qEnvironmentVariable("CALD_TEST_CORPUS"), qEnvironmentVariable("CALD_TEST_INDEX"))) return 2;
        QQmlApplicationEngine engine;
        QQuickWindow *window = cald::app::loadMainWindow(engine);
        if (!window) return 3;
        auto *session = window->findChild<SessionState *>(QStringLiteral("sessionState"));
        auto *controller = window->findChild<EntryController *>(QStringLiteral("entryController"));
        auto *lookup = window->findChild<QQuickItem *>(QStringLiteral("lookupPage"));
        std::atomic<bool> presented{false};
        bool earlyEntry = false;
        QObject observations;
        QObject::connect(window, &QQuickWindow::frameSwapped, &observations, [&] { presented.store(true); }, Qt::DirectConnection);
        QObject::connect(controller, &EntryController::opened, &observations, [&] {
            if (!controller->entryId().isEmpty() && !presented.load()) earlyEntry = true;
        });
        if (!session || !controller || !lookup || !QTest::qWaitFor([&] { return session->restored() && !controller->isLoading() && !controller->entryId().isEmpty(); }, 10000)) return 4;
        const auto state = QJsonObject{{QStringLiteral("query"), lookup->property("searchText").toString()},
                                      {QStringLiteral("width"), window->width()}, {QStringLiteral("height"), window->height()},
                                      {QStringLiteral("x"), window->x()}, {QStringLiteral("y"), window->y()},
                                      {QStringLiteral("entryId"), controller->entryId()}, {QStringLiteral("forward"), controller->canGoForward()},
                                      {QStringLiteral("history"), QJsonObject::fromVariantMap(controller->historyState())},
                                      {QStringLiteral("scroll"), controller->scrollPosition()},
                                      {QStringLiteral("entryBeforeFirstFrame"), earlyEntry}};
        QTextStream(stdout) << QJsonDocument(state).toJson(QJsonDocument::Compact);
        return 0;
    }
    SessionStateTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_sessionstate.moc"
