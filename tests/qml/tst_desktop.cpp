#include <KDBusService>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QClipboard>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "activation.h"
#include "application.h"
#include "cald3config.h"
#include "desktopcontrol.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entryview.h"
#include "searchmodel.h"

class DesktopTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<KDBusService> m_service;
    std::unique_ptr<cald::app::Activation> m_activation;
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    DesktopControl *m_desktop = nullptr;
    EntryController *controller() const { return m_desktop->activeWindow()->findChild<EntryController *>(QStringLiteral("entryController")); }
    QString query() const { return m_desktop->activeWindow()->findChild<QObject *>(QStringLiteral("lookupPage"))->property("searchText").toString(); }
    void command(const QStringList &arguments, int code = 0)
    {
        QProcess child;
        child.start(QStringLiteral(CALD_EXECUTABLE), arguments);
        QVERIFY(child.waitForStarted());
        QTRY_COMPARE_WITH_TIMEOUT(child.state(), QProcess::NotRunning, 15000);
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QVERIFY2(child.exitCode() == code, child.readAllStandardError().constData());
    }
private Q_SLOTS:
    void initTestCase()
    {
        if (qEnvironmentVariableIsEmpty("CALD_TEST_CORPUS")) QSKIP("Full corpus required");
        QVERIFY(QDBusConnection::sessionBus().isConnected());
        m_service = std::make_unique<KDBusService>(KDBusService::Unique);
        QCOMPARE(m_service->serviceName(), QStringLiteral(CALD3_APP_ID));
        m_activation = std::make_unique<cald::app::Activation>(*m_service);
        // An initial activation arriving before corpus/QML creation is retained.
        QVERIFY(m_activation->request({QStringLiteral("cald"), QStringLiteral("--lookup"), QStringLiteral("dictionary")}));
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(qEnvironmentVariable("CALD_TEST_CORPUS"), qEnvironmentVariable("CALD_TEST_INDEX")));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        m_desktop = m_window->findChild<DesktopControl *>(QStringLiteral("desktopControl"));
        QVERIFY(m_desktop);
        m_activation->setDesktop(m_desktop);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QTRY_COMPARE(controller()->title(), QStringLiteral("dictionary"));
    }
    void secondInvocationAndDesktopActions()
    {
        const auto pid = QDBusConnection::sessionBus().interface()->servicePid(QStringLiteral(CALD3_APP_ID)).value();
        command({QStringLiteral("--lookup"), QStringLiteral("cat")});
        QTRY_COMPARE(controller()->title(), QStringLiteral("cat"));
        QCOMPARE(query(), QStringLiteral("cat"));
        command({QStringLiteral("--lookup"), QStringLiteral("dog"), QStringLiteral("--quickfind")});
        QTRY_VERIFY(m_desktop->compactWindow(1));
        QTRY_COMPARE(controller()->title(), QStringLiteral("dog"));
        QVERIFY(m_desktop->activeWindow() != m_window);
        QCOMPARE(QDBusConnection::sessionBus().interface()->servicePid(QStringLiteral(CALD3_APP_ID)).value(), pid);

        QGuiApplication::clipboard()->setText(QStringLiteral("  elephant  "));
        command({QStringLiteral("--clipboard")});
        QTRY_COMPARE(controller()->title(), QStringLiteral("elephant"));
        command({QStringLiteral("--clipboard"), QStringLiteral("--lookup"), QStringLiteral("cat")}, 64);
        QCOMPARE(controller()->title(), QStringLiteral("elephant"));

        m_desktop->returnToMain();
        auto action = QDBusMessage::createMethodCall(QStringLiteral(CALD3_APP_ID), QStringLiteral("/io/gabriels/cald3"),
            QStringLiteral("org.freedesktop.Application"), QStringLiteral("ActivateAction"));
        action << QStringLiteral("QUICKfind") << QVariantList() << QVariantMap();
        // Asynchronous so the host event loop can dispatch its own D-Bus call.
        auto reply = QDBusConnection::sessionBus().asyncCall(action);
        QTRY_VERIFY(reply.isFinished());
        QVERIFY2(!reply.isError(), qPrintable(reply.error().message()));
        QTRY_VERIFY(m_desktop->activeWindow() == m_desktop->compactWindow(1));
    }
    void compactModesPreserveLookupAndIndependentGeometry()
    {
        m_desktop->returnToMain();
        m_window->resize(740, 620);
        const QSize mainSize = m_window->size();
        for (int mode : {1, 2}) {
            m_desktop->showMode(mode);
            auto *compact = m_desktop->compactWindow(mode);
            QVERIFY(compact);
            QVERIFY(QTest::qWaitForWindowExposed(compact));
            QVERIFY(compact->flags().testFlag(Qt::WindowStaysOnTopHint));
            const QString word = QStringLiteral("run");
            auto *lookup = compact->findChild<QObject *>(QStringLiteral("lookupPage"));
            auto *results = qobject_cast<SearchModel *>(lookup->property("results").value<QObject *>());
            QVERIFY(results);
            QSignalSpy searched(results, &SearchModel::finished);
            m_desktop->activate(word, false, false);
            QTRY_VERIFY(!searched.isEmpty());
            QTRY_VERIFY(!results->isSearching());
            QTRY_COMPARE(controller()->title(), word);
            QTRY_VERIFY(!controller()->isLoading());
            const QString id = controller()->entryId();
            QCOMPARE(controller()->options().mode, mode == 1 ? cald::EntryOptions::Mode::QuickFind : cald::EntryOptions::Mode::SuperWrite);
            if (mode == 1) {
                QVERIFY(controller()->document()->supplements.empty());
                QVERIFY(!controller()->document()->plainText().contains(QStringLiteral("/rʌn/")));
            } else {
                const auto &links = controller()->document()->links;
                const auto writing = std::find_if(links.begin(), links.end(), [](const auto &link) {
                    return link.href.startsWith(u"cald:action/supplement?");
                });
                QVERIFY(writing != links.end());
                const QString href = writing->href;
                controller()->activateLink(href);
                QTRY_VERIFY2(controller()->entryId().startsWith(u"extra/"), qPrintable(href + u' ' + controller()->errorMessage()));
                QVERIFY(!controller()->document()->plainText().isEmpty());
                controller()->back();
                QTRY_COMPARE(controller()->entryId(), id);
            }
            const QSize size(mode == 1 ? 390 : 510, mode == 1 ? 570 : 490);
            compact->resize(size);
            m_desktop->returnToMain();
            QTRY_COMPARE(controller()->entryId(), id);
            QCOMPARE(query(), word);
            QCOMPARE(m_window->size(), mainSize);
            QVERIFY(!compact->isVisible());
            m_desktop->showMode(mode);
            QCOMPARE(compact->size(), size);
            QTRY_COMPARE(controller()->entryId(), id);
            const KConfigGroup saved(KSharedConfig::openStateConfig(QStringLiteral("cald3staterc")),
                mode == 1 ? QStringLiteral("QUICKfind") : QStringLiteral("SUPERwrite"));
            QCOMPARE(saved.readEntry("Size", QSize()), size);
            // Explicitly selecting text elsewhere (clipboard changes here)
            // cannot launch another lookup without an activation request.
            QGuiApplication::clipboard()->setText(QStringLiteral("zebra"));
            QTest::qWait(80);
            QCOMPARE(query(), word);
            compact->close();
            QTRY_VERIFY(m_window->isVisible());
        }
    }
    void oversizedAndEmptyClipboardAreExplained()
    {
        const QString before = controller()->entryId();
        QGuiApplication::clipboard()->clear();
        m_desktop->activate({}, true, false);
        QTRY_VERIFY(!m_desktop->errorMessage().isEmpty());
        QCOMPARE(controller()->entryId(), before);
        m_desktop->activate(QString(257, u'x'), false, false);
        QTest::qWait(20);
        QVERIFY(!m_desktop->errorMessage().isEmpty());
        QCOMPARE(controller()->entryId(), before);
    }
    void newWindowsRestoreEachCompactGeometry()
    {
        m_desktop->returnToMain();
        m_engine.reset();
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        m_desktop = m_window->findChild<DesktopControl *>(QStringLiteral("desktopControl"));
        QVERIFY(m_desktop);
        m_activation->setDesktop(m_desktop);
        QVERIFY(!m_desktop->compactWindow(1) && !m_desktop->compactWindow(2));
        for (int mode : {1, 2}) {
            m_desktop->showMode(mode);
            QCOMPARE(m_desktop->activeWindow()->size(), mode == 1 ? QSize(390, 570) : QSize(510, 490));
            m_desktop->returnToMain();
        }
    }
    void cleanupTestCase()
    {
        m_activation.reset();
        m_engine.reset();
        m_dictionary.reset();
        m_service.reset();
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir isolated;
    qputenv("XDG_CONFIG_HOME", isolated.filePath(QStringLiteral("config")).toLocal8Bit());
    qputenv("XDG_DATA_HOME", isolated.filePath(QStringLiteral("data")).toLocal8Bit());
    qputenv("XDG_STATE_HOME", isolated.filePath(QStringLiteral("state")).toLocal8Bit());
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    DesktopTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_desktop.moc"
