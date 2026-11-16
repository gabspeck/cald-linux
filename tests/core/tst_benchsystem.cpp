#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include "../../bench/system.h"
#include "../../bench/report.h"

class BenchSystemTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void metadataDoesNotOpenContentsButCachedAndMappedReadsDo()
    {
        QTemporaryDir temp;
        const QString source = temp.filePath(QStringLiteral("original.bin"));
        QFile file(source);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(QByteArray(4096, 'x')), 4096);
        file.close();
        bench::OriginalFileMonitor monitor({source});
        QVERIFY2(monitor.error().isEmpty(), qPrintable(monitor.error()));
        QVERIFY(QFileInfo::exists(source));
        QVERIFY(!QDir(temp.path()).entryList(QDir::Files).isEmpty());
        QVERIFY(monitor.openedFiles().isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll().size(), 4096);
        file.close();
        QCOMPARE(monitor.openedFiles(), QStringList{source});

        bench::OriginalFileMonitor mapped({source});
        QVERIFY(file.open(QIODevice::ReadOnly));
        uchar *bytes = file.map(0, 4096);
        QVERIFY(bytes);
        QCOMPARE(bytes[0], uchar('x'));
        QVERIFY(file.unmap(bytes));
        file.close();
        QCOMPARE(mapped.openedFiles(), QStringList{source});
        QVERIFY(mapped.error().isEmpty());
        QVERIFY(bench::readCallBytes() > 0);
        QVERIFY(bench::storageReadBytes() >= 0);
    }
    void anIoVerificationFailureFailsEvenWithinTheTimeBudget()
    {
        bench::Result result;
        result.budgetMs = 1000;
        result.samplesMs = {10};
        QVERIFY(result.passed());
        result.failures.append(QStringLiteral("Original file opened"));
        QVERIFY(!result.passed());
        bench::Report report;
        report.results.append(result);
        QCOMPARE(bench::exitCode(report), 1);
        QVERIFY(!report.toJson().value(QStringLiteral("budgets_met")).toBool());
    }
    void anUnwatchableFolderDoesNotCertifyNoReads()
    {
        QTemporaryDir temp;
        bench::OriginalFileMonitor monitor({temp.filePath(QStringLiteral("missing/file"))});
        QVERIFY(!monitor.error().isEmpty());
    }
    void memoryFailureFailsEvenWhenLatencyPasses()
    {
        bench::Result result;
        result.budgetMs = 100;
        result.samplesMs = {10};
        bench::Report report;
        report.results.append(result);
        report.memory = {{QStringLiteral("passed"), false}};
        QCOMPARE(bench::exitCode(report), 1);
        QVERIFY(!report.toJson().value(QStringLiteral("memory")).toObject().value(QStringLiteral("passed")).toBool());
    }
    void scrollingEnforcesItsQuantileAndAbsoluteLimit()
    {
        bench::Result result;
        result.budgetMs = bench::FrameIntervalTargetMs;
        result.requiredPercentile = 0.99;
        result.maximumMs = 50;
        result.samplesMs = QList<double>(100, 16);
        result.samplesMs[0] = 49;
        QVERIFY(result.passed());
        result.samplesMs[0] = 51; // still below the 99th-percentile cutoff
        QVERIFY(!result.passed());
        result.samplesMs[0] = 16;
        result.samplesMs[0] = result.samplesMs[1] = 20;
        QVERIFY(!result.passed());
    }
};
QTEST_GUILESS_MAIN(BenchSystemTest)
#include "tst_benchsystem.moc"
