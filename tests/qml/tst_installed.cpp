#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include "cald3config.h"
#include "corpuslocation.h"
#include "indexmanager.h"

class InstalledTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void installedLauncherStartsItsHelperAndForwards()
    {
        const QString root = qEnvironmentVariable("CALD_TEST_CORPUS");
        if (root.isEmpty()) QSKIP("Full corpus required");
        const QString prefix = QStringLiteral(CALD_TEST_INSTALL_PREFIX);
        QFile service(prefix + QStringLiteral("/share/dbus-1/services/") + QStringLiteral(CALD3_APP_ID) + QStringLiteral(".service"));
        QVERIFY(service.open(QIODevice::ReadOnly));
        const auto registration = service.readAll();
        QVERIFY(registration.contains(QStringLiteral("Name=" CALD3_APP_ID).toUtf8()));
        QVERIFY(registration.contains((prefix + QStringLiteral("/bin/cald")).toUtf8()));

        QTemporaryDir isolated;
        const QString cache = isolated.filePath(QStringLiteral("cache/cald3"));
        QVERIFY(QDir().mkpath(cache));
        QVERIFY(QFile::link(qEnvironmentVariable("CALD_TEST_INDEX"), cald::indexPath(cache, cald::metadataIdentity(root))));
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("XDG_CONFIG_HOME"), isolated.filePath(QStringLiteral("config")));
        environment.insert(QStringLiteral("XDG_DATA_HOME"), isolated.filePath(QStringLiteral("data")));
        environment.insert(QStringLiteral("XDG_STATE_HOME"), isolated.filePath(QStringLiteral("state")));
        environment.insert(QStringLiteral("XDG_CACHE_HOME"), isolated.filePath(QStringLiteral("cache")));
        QProcess primary;
        primary.setProcessEnvironment(environment);
        primary.start(prefix + QStringLiteral("/bin/cald"), {QStringLiteral("--corpus"), root, QStringLiteral("--lookup"), QStringLiteral("dictionary")});
        QVERIFY(primary.waitForStarted());
        const auto pid = primary.processId();
        auto *bus = QDBusConnection::sessionBus().interface();
        QTRY_VERIFY_WITH_TIMEOUT(bus->isServiceRegistered(QStringLiteral(CALD3_APP_ID)).value(), 15000);
        QCOMPARE(bus->servicePid(QStringLiteral(CALD3_APP_ID)).value(), uint(pid));
        QProcess duplicate;
        duplicate.setProcessEnvironment(environment);
        duplicate.start(prefix + QStringLiteral("/bin/cald"), {QStringLiteral("--lookup"), QStringLiteral("cat"), QStringLiteral("--quickfind")});
        QVERIFY2(duplicate.waitForFinished(15000), duplicate.readAllStandardError().constData());
        QCOMPARE(duplicate.exitCode(), 0);
        QCOMPARE(bus->servicePid(QStringLiteral(CALD3_APP_ID)).value(), uint(pid));
        // Query the actual installed helper after its normal startup path.
        const auto request = QDBusMessage::createMethodCall(QStringLiteral(CALD3_APP_ID), QStringLiteral("/MainApplication"),
            QStringLiteral("org.qtproject.Qt.QCoreApplication"), QStringLiteral("quit"));
        QDBusConnection::sessionBus().asyncCall(request);
        QVERIFY2(primary.waitForFinished(15000), primary.readAllStandardError().constData());
        QCOMPARE(primary.exitStatus(), QProcess::NormalExit);
        QCOMPARE(primary.exitCode(), 0);
        const auto errors = primary.readAllStandardError();
        QVERIFY2(!errors.contains("failed to load component") && !errors.contains("is not installed"), errors.constData());

        QProcess tool;
        tool.start(prefix + QStringLiteral("/bin/cald-tool"), {QStringLiteral("--corpus"), root, QStringLiteral("--index"), qEnvironmentVariable("CALD_TEST_INDEX"), QStringLiteral("smoke-test")});
        QVERIFY(tool.waitForFinished(15000));
        QCOMPARE(tool.exitCode(), 0);
        QVERIFY(QJsonDocument::fromJson(tool.readAllStandardOutput()).object().value(QStringLiteral("ok")).toBool());
    }
};
QTEST_GUILESS_MAIN(InstalledTest)
#include "tst_installed.moc"
