#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

#include "application.h"
#include "dictionary.h"
#include "nomodal.h"

// The window before the dictionary is ready: choosing the folder and
// preparing the search index, with Cancel and Resume, in place.
class StartupTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;

    QQuickItem *find(const char *name) const
    {
        return m_window->findChild<QQuickItem *>(QString::fromLatin1(name));
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (qEnvironmentVariable("CALD_TEST_CORPUS").isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS to run startup tests");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    void asksForTheFolderWithoutACorpus()
    {
        QVERIFY(find("startup")->isVisible());
        QVERIFY(find("chooseCorpus")->isVisible());
        QVERIFY(!find("preparing")->isVisible());
        QVERIFY(noModalDialogs(m_window));
        // A folder that is not CALD3 is explained in place.
        m_dictionary->openCorpus(QDir::tempPath());
        QTRY_VERIFY(find("startupError")->isVisible());
        QVERIFY(find("chooseCorpus")->isVisible());
        QVERIFY(noModalDialogs(m_window));
    }

    void preparesWithProgressCancelAndResume()
    {
        // The cache folder is private to this test (XDG_CACHE_HOME), so the
        // index is built.
        m_dictionary->openCorpus(qEnvironmentVariable("CALD_TEST_CORPUS"));
        QTRY_VERIFY(find("preparing")->isVisible());
        QVERIFY(!find("startupError")->isVisible());
        QTRY_VERIFY(m_dictionary->progress() > 0);
        QVERIFY(noModalDialogs(m_window));
        QMetaObject::invokeMethod(find("cancelPreparing"), "clicked");
        QTRY_VERIFY(find("cancelled")->isVisible());
        QCOMPARE(m_dictionary->state(), Dictionary::State::Cancelled);
        QVERIFY(noModalDialogs(m_window));
        m_dictionary->resume();
        QTRY_VERIFY_WITH_TIMEOUT(m_dictionary->isReady(), 60000);
        QTRY_VERIFY(!find("startup")->isVisible());
        QQuickItem *lookup = find("lookupPage");
        QTRY_VERIFY(lookup->property("field").value<QQuickItem *>()->hasActiveFocus());
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    QTemporaryDir data;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir cache;
    qputenv("XDG_CACHE_HOME", cache.path().toLocal8Bit());
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    StartupTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_startup.moc"
