#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QTest>

#include "application.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "nomodal.h"
#include "personaldata.h"

namespace {
QByteArray databaseHash()
{
    QFile file(cald::PersonalData::defaultPath());
    return file.open(QIODevice::ReadOnly) ? QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256) : QByteArray();
}
}

class PersonalFailureTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void newerPersonalDataDoesNotDisableLookup()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for the storage-failure scenario");
        }
        const QString path = cald::PersonalData::defaultPath();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        {
            QSqlDatabase fixture = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("future-fixture"));
            fixture.setDatabaseName(path);
            QVERIFY(fixture.open());
            cald::PersonalData::execute(fixture, QStringLiteral("CREATE TABLE future_content(value TEXT)"));
            cald::PersonalData::execute(fixture, QStringLiteral("INSERT INTO future_content VALUES('preserve')"));
            cald::PersonalData::execute(fixture, QStringLiteral("PRAGMA user_version = %1").arg(cald::PersonalData::SchemaVersion + 1));
            fixture.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("future-fixture"));
        const QByteArray before = databaseHash();
        QVERIFY(!before.isEmpty());
        {
            Dictionary dictionary(nullptr);
            QVERIFY(dictionary.openCorpusWithIndex(corpus, index));
            QQmlApplicationEngine engine;
            QQuickWindow *window = cald::app::loadMainWindow(engine);
            QVERIFY(window);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QQuickItem *message = window->findChild<QQuickItem *>(QStringLiteral("personalDataError"));
            QVERIFY(message);
            QTRY_VERIFY(message->isVisible());
            QVERIFY(message->property("text").toString().contains(u"newer version"));
            QVERIFY(noModalDialogs(window));
            auto *controller = window->findChild<EntryController *>(QStringLiteral("entryController"));
            QQuickItem *lookup = window->findChild<QQuickItem *>(QStringLiteral("lookupPage"));
            QVERIFY(controller && lookup);
            QQuickItem *field = lookup->property("field").value<QQuickItem *>();
            QVERIFY(field);
            field->forceActiveFocus();
            for (Qt::Key key : {Qt::Key_R, Qt::Key_U, Qt::Key_N}) {
                QTest::keyClick(window, key);
            }
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_VERIFY(controller->title() == u"run" && !controller->isLoading());
            QVERIFY(dictionary.isReady());
            QVERIFY(message->isVisible());
            QVERIFY(noModalDialogs(window));
        }
        QCOMPARE(databaseHash(), before);
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    QTemporaryDir data;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    PersonalFailureTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_personalfailure.moc"
