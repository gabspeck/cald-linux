#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include "../../bench/system.h"
#include "../../bench/report.h"
#include "../../bench/oed.h"
#include "fixtures.h"
#include "oed2fixtures.h"
#include "oed2index.h"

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

    // OED2 budgets without the disc, or with an index that is not current or
    // not of the complete disc, are reported as not comparable, not failed.
    void oedResultsWithoutTheDiscOrItsIndexAreNotComparable()
    {
        QVERIFY(bench::oedProblem(QString(), QString()).contains(u"no OED2 disc"));
        QTemporaryDir temp;
        QVERIFY(bench::oedProblem(temp.filePath(QStringLiteral("missing.iso")), QString()).contains(u"unusable"));
        const QString disc = temp.filePath(QStringLiteral("OED2.DAT"));
        fixtures::write(disc, oed2fixtures::dataFile(oed2fixtures::sgmlText("<e><hg><hw>a</hw></hg> <s4>A.</s4></e>")));
        QVERIFY(bench::oedProblem(disc, temp.filePath(QStringLiteral("absent.cidx"))).contains(u"no current OED2 search index"));
        const QString index = temp.filePath(QStringLiteral("oed2.cidx"));
        cald::buildOed2Index(disc, index);
        QVERIFY(bench::oedProblem(disc, index).contains(u"not of the complete supplied disc"));

        bench::Report report;
        bench::Result measured;
        measured.name = QStringLiteral("lookup");
        measured.budgetMs = 100;
        measured.samplesMs = {10, 20};
        bench::Result oed;
        oed.name = QStringLiteral("oed_lookup");
        oed.budgetMs = 100;
        oed.notMeasured = bench::oedProblem(QString(), QString());
        report.results = {measured, oed};
        report.notComparable << oed.notMeasured;
        QVERIFY(report.budgetsMet());
        QCOMPARE(bench::exitCode(report), 2);
        const QJsonObject json = report.toJson();
        QCOMPARE(json.value(u"comparable").toBool(), false);
        QCOMPARE(json.value(u"results").toArray().at(1).toObject().value(u"comparable").toBool(), false);
    }
};
QTEST_GUILESS_MAIN(BenchSystemTest)
#include "tst_benchsystem.moc"
