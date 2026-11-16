#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTest>

class BenchLaunchTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void usableSearchAcceptsTheImmediateFirstQuery_data()
    {
        QTest::addColumn<QString>("word");
        QTest::newRow("get") << QStringLiteral("get");
        QTest::newRow("set") << QStringLiteral("set");
        QTest::newRow("run") << QStringLiteral("run");
    }
    void usableSearchAcceptsTheImmediateFirstQuery()
    {
        if (qEnvironmentVariable("CALD_TEST_INDEX").isEmpty()) QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX");
        QFETCH(QString, word);
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        environment.insert(QStringLiteral("QT_QUICK_BACKEND"), QStringLiteral("software"));
        child.setProcessEnvironment(environment);
        child.start(QStringLiteral(CALD_BENCH_PATH), {QStringLiteral("--child"), QStringLiteral("launch"),
            QStringLiteral("--corpus"), qEnvironmentVariable("CALD_TEST_CORPUS"),
            QStringLiteral("--index"), qEnvironmentVariable("CALD_TEST_INDEX"), QStringLiteral("--first-query"), word});
        QVERIFY(child.waitForFinished(15000));
        QVERIFY2(child.exitCode() == 0, child.readAllStandardError().constData());
        const auto result = QJsonDocument::fromJson(child.readAllStandardOutput()).object();
        QCOMPARE(result.value(QStringLiteral("query")).toString(), word);
        QVERIFY(result.value(QStringLiteral("launch_ms")).toDouble() > 0);
        QVERIFY(result.value(QStringLiteral("first_lookup_ms")).toDouble() > 0);
        QVERIFY(!result.value(QStringLiteral("entry_id")).toString().isEmpty());
        QVERIFY(result.value(QStringLiteral("original_io_verified")).toBool());
        QVERIFY(result.value(QStringLiteral("original_files_opened")).toArray().isEmpty());
        QVERIFY(result.value(QStringLiteral("read_call_bytes")).toInteger() >= 0);
        QVERIFY(result.value(QStringLiteral("storage_read_bytes")).toInteger() >= 0);
        QVERIFY(result.value(QStringLiteral("result_delegate_count")).toInt() < 50);
        // Functional contract here; tier benchmarks enforce latency budgets.
    }
    void invalidIndexIsRefusedWithoutStartingABuild()
    {
        if (qEnvironmentVariable("CALD_TEST_CORPUS").isEmpty()) QSKIP("Set CALD_TEST_CORPUS");
        QTemporaryDir temp;
        const QString path = temp.filePath(QStringLiteral("bad.cidx"));
        QFile invalid(path);
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        invalid.write("invalid");
        invalid.close();
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        child.setProcessEnvironment(environment);
        child.start(QStringLiteral(CALD_BENCH_PATH), {QStringLiteral("--child"), QStringLiteral("launch"),
            QStringLiteral("--corpus"), qEnvironmentVariable("CALD_TEST_CORPUS"), QStringLiteral("--index"), path});
        QVERIFY(child.waitForFinished(15000));
        QCOMPARE(child.exitCode(), 5);
        QVERIFY(invalid.open(QIODevice::ReadOnly));
        QCOMPARE(invalid.readAll(), QByteArray("invalid"));
    }
};
QTEST_GUILESS_MAIN(BenchLaunchTest)
#include "tst_benchlaunch.moc"
