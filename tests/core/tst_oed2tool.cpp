#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <algorithm>
#include <csignal>

#include "fixtures.h"
#include "oed2fixtures.h"

namespace {

struct Result {
    int status = -1;
    QByteArray out;
    QString err;
};

}

class Oed2ToolTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_serial = 0;

    // The application's cache folder for the tool: XDG_CACHE_HOME/cald3.
    QString cacheFolder() const
    {
        return m_dir.filePath(QStringLiteral("cache/cald3"));
    }

    QProcessEnvironment environment(const QString &environmentOed = {}) const
    {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.remove(QStringLiteral("CALD_OED"));
        environment.insert(QStringLiteral("XDG_CACHE_HOME"), m_dir.filePath(QStringLiteral("cache")));
        if (!environmentOed.isEmpty()) {
            environment.insert(QStringLiteral("CALD_OED"), environmentOed);
        }
        return environment;
    }

    Result run(const QStringList &arguments, const QString &environmentOed = {})
    {
        QProcess tool;
        tool.setProcessEnvironment(environment(environmentOed));
        tool.start(QStringLiteral(CALD_TOOL_PATH), arguments);
        if (!tool.waitForFinished(60000)) {
            qFatal("cald-tool did not finish");
        }
        return {tool.exitCode(), tool.readAllStandardOutput(), QString::fromUtf8(tool.readAllStandardError())};
    }

    // 319 words over 40 tokens in blocks of 128, 128 and 64 words, closed by
    // "</e>" so its tags balance.
    static oed2fixtures::Text text()
    {
        oed2fixtures::Text text = oed2fixtures::sampleText(319, 40, 128);
        text.tokens.append("</e>");
        text.symbols.insert(text.symbols.size() - 1, int(text.tokens.size() - 1));
        return text;
    }

    // Three entries: homographs and a cross-reference entry.
    static QByteArray entries()
    {
        return "<e><hg><hw>set</hw> <pr><ph>sEt</ph></pr>, <ps>n.<hm>1</hm></ps></hg> <s4 num=1>A group; <bl>set piece</bl>.</s4>"
               "<qp><q><qd>1590</qd> <a>Spenser</a> <qt>A set of Momus jests.</qt></q></qp></e>"
               "<e><hg><hw>set</hw>, <ps>v.<hm>1</hm></ps></hg> <s4 num=1>To put; see <xr><x>set</x> <ps>n.<hm>1</hm></ps> <xs>1</xs></xr>.</s4>"
               "<s4 num=2>To fix; cf. <xr><x>nowhere</x></xr>.</s4></e>"
               "<ve><hg><hw>sette</hw></hg>, obs. form of <xr><x>set</x> <ps>v.<hm>1</hm></ps></xr>.</ve>";
    }

    QString write(const oed2fixtures::Text &content, const oed2fixtures::Layout &layout = {})
    {
        const QString folder = m_dir.filePath(QString::number(++m_serial));
        const QString file = folder + QStringLiteral("/OED2.DAT");
        fixtures::write(file, oed2fixtures::dataFile(content, layout));
        return file;
    }

    static QByteArray words(int first, int end)
    {
        QByteArray sgml = first == 0 ? QByteArray("<e>") : QByteArray();
        for (int i = first; i < end && i < 319; ++i) {
            sgml += QByteArray("w") + QByteArray::number((i * 7) % 40) + ' ';
        }
        return sgml;
    }

private Q_SLOTS:
    // 6.1: oed-decode.

    void decodesBlocksRecordsAndWordRanges()
    {
        const QString file = write(text());
        Result result = run({QStringLiteral("oed-decode"), QStringLiteral("--oed"), file, QStringLiteral("--block"), QStringLiteral("0")});
        QCOMPARE(result.status, 0);
        QVERIFY(result.out.startsWith("<e>w0 w7 "));
        result = run({QStringLiteral("oed-decode"), QStringLiteral("--oed"), file, QStringLiteral("--block"), QStringLiteral("0"),
                      QStringLiteral("--record"), QStringLiteral("0")});
        QCOMPARE(result.out, QByteArray("<e>w0 "));
        result = run({QStringLiteral("oed-decode"), QStringLiteral("--words"), QStringLiteral("120:140")}, file);
        QCOMPARE(result.status, 0);
        QCOMPARE(result.out, words(120, 140));
        result = run({QStringLiteral("oed-decode"), QStringLiteral("--oed"), file, QStringLiteral("--words"), QStringLiteral("0:320")});
        QCOMPARE(result.out, words(0, 319) + "</e>");
    }

    void unicodeOptionMapsEntitiesAcrossBlocks()
    {
        // An entity split by the boundary between blocks 0 and 1.
        oed2fixtures::Text content = text();
        content.tokens.append("Linn&");
        content.tokens.append("ae.an ");
        content.symbols[1 + 2 * 126 + 1] = int(content.tokens.size() - 2);
        content.symbols[1 + 2 * 127 + 1] = int(content.tokens.size() - 1);
        const QString file = write(content);
        const Result result = run({QStringLiteral("oed-decode"), QStringLiteral("--oed"), file, QStringLiteral("--words"), QStringLiteral("120:140"),
                                   QStringLiteral("--unicode")});
        QCOMPARE(result.status, 0);
        QVERIFY2(QString::fromUtf8(result.out).contains(u"Linnæan "), result.out.constData());
    }

    void outOfRangeRequestsAreUsageErrors()
    {
        const QString file = write(text());
        Result result = run({QStringLiteral("oed-decode"), QStringLiteral("--oed"), file, QStringLiteral("--block"), QStringLiteral("3")});
        QCOMPARE(result.status, 64);
        QVERIFY2(result.err.contains(u"blocks are 0 to 2"), qPrintable(result.err));
        result = run({QStringLiteral("oed-decode"), QStringLiteral("--oed"), file, QStringLiteral("--block"), QStringLiteral("1"),
                      QStringLiteral("--record"), QStringLiteral("64")});
        QCOMPARE(result.status, 64);
        QVERIFY(result.err.contains(u"records are 0 to 63"));
        result = run({QStringLiteral("oed-decode"), QStringLiteral("--oed"), file, QStringLiteral("--words"), QStringLiteral("10:400")});
        QCOMPARE(result.status, 64);
        QVERIFY(result.err.contains(u"B <= 320"));
        result = run({QStringLiteral("oed-decode"), QStringLiteral("--oed"), file});
        QCOMPARE(result.status, 64);
    }

    void missingSourceIsNoInput()
    {
        Result result = run({QStringLiteral("oed-decode"), QStringLiteral("--block"), QStringLiteral("0")});
        QCOMPARE(result.status, 66);
        QVERIFY(result.err.contains(u"CALD_OED"));
        result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), m_dir.filePath(QStringLiteral("nowhere.iso"))});
        QCOMPARE(result.status, 66);
        QVERIFY(result.err.contains(u"does not exist"));
    }

    void otherDataIsUnreadable()
    {
        const QString file = m_dir.filePath(QStringLiteral("random.bin"));
        fixtures::write(file, QByteArray(70000, char(0x5a)));
        const Result result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), file});
        QCOMPARE(result.status, 65);
        QVERIFY(result.err.contains(u"is not OED2 data"));
    }

    // 6.2: oed-validate.

    void validDataPasses()
    {
        const QString file = write(text());
        const Result result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), file});
        QCOMPARE(result.status, 0);
        const QJsonObject report = QJsonDocument::fromJson(result.out).object();
        QCOMPARE(report.value(u"ok").toBool(), true);
        QCOMPARE(report.value(u"blocks").toInt(), 3);
        QCOMPARE(report.value(u"words").toInt(), 320);
        QCOMPARE(report.value(u"entries").toInt(), 1);
        QCOMPARE(report.value(u"tag_error_count").toInt(), 0);
        QCOMPARE(report.value(u"errors").toArray().size(), 0);
    }

    void corruptedBlockIsReportedAndTheRestChecked()
    {
        oed2fixtures::Layout layout;
        layout.editBlock = [](int index, QByteArray &block) {
            if (index == 1) {
                const qsizetype table = 16 + qFromBigEndian<quint32>(block.constData() + 8);
                block.replace(table, 4, oed2fixtures::bigEndian32(0)); // invalid maximum code length
            }
        };
        const QString file = write(text(), layout);
        const Result result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), file});
        QCOMPARE(result.status, 1);
        const QJsonObject report = QJsonDocument::fromJson(result.out).object();
        const QJsonArray errors = report.value(u"errors").toArray();
        QCOMPARE(errors.size(), 1);
        QCOMPARE(errors.at(0).toObject().value(u"block").toInt(), 1);
        QCOMPARE(errors.at(0).toObject().value(u"offset").toInteger(), 0x18000);
        QVERIFY(errors.at(0).toObject().value(u"message").toString().contains(u"invalid maximum code length"));
        QCOMPARE(report.value(u"words").toInt(), 128 + 64); // blocks 0 and 2 were decoded
        QVERIFY(result.err.contains(u"1 blocks have errors"));
    }

    void unbalancedTagsAreReported()
    {
        const QString file = write(oed2fixtures::sampleText(319, 40, 128)); // "<e>" is never closed
        const Result result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), file});
        QCOMPARE(result.status, 1);
        const QJsonObject report = QJsonDocument::fromJson(result.out).object();
        QCOMPARE(report.value(u"tag_error_count").toInt(), 1);
        QVERIFY(report.value(u"tag_errors").toArray().at(0).toObject().value(u"message").toString().contains(u"<e> is never closed"));
    }

    void reportIsWrittenOutsideTheSource()
    {
        const QString file = write(text());
        const QString report = m_dir.filePath(QStringLiteral("report.json"));
        Result result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), file, QStringLiteral("--report"), report});
        QCOMPARE(result.status, 0);
        QFile written(report);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(written.readAll()).object().value(u"words").toInt(), 320);

        const QString folder = QFileInfo(file).absolutePath();
        result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), folder, QStringLiteral("--report"), folder + QStringLiteral("/r.json")});
        QCOMPARE(result.status, 64);
        QVERIFY(result.err.contains(u"outside the OED2 source"));
        result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), file, QStringLiteral("--report"), file});
        QCOMPARE(result.status, 64);
        result = run({QStringLiteral("oed-validate"), QStringLiteral("--oed"), file, QStringLiteral("--report"),
                      m_dir.filePath(QStringLiteral("missing/folder/report.json"))});
        QCOMPARE(result.status, 73);
    }

    // 3.5: oed-build-index.

    void buildsTheIndexOnceUnlessForced()
    {
        const QString file = write(oed2fixtures::sgmlText(entries()));
        Result result = run({QStringLiteral("oed-build-index"), QStringLiteral("--oed"), file});
        QCOMPARE(result.status, 0);
        const QJsonObject counts = QJsonDocument::fromJson(result.out).object();
        QCOMPARE(counts.value(u"entries").toInt(), 3);
        QCOMPARE(counts.value(u"cross_reference_entries").toInt(), 1);
        QCOMPARE(counts.value(u"links_resolved").toInt(), 2);
        QCOMPARE(counts.value(u"links_unresolved").toInt(), 1);
        const QStringList indexes = QDir(cacheFolder()).entryList({QStringLiteral("oed2-*.cidx")});
        QCOMPARE(indexes.size(), 1);

        result = run({QStringLiteral("oed-build-index")}, file);
        QCOMPARE(result.status, 0);
        QVERIFY(result.err.contains(u"is current"));
        QVERIFY(result.out.isEmpty());

        result = run({QStringLiteral("oed-build-index"), QStringLiteral("--force")}, file);
        QCOMPARE(result.status, 0);
        QCOMPARE(QJsonDocument::fromJson(result.out).object().value(u"entries").toInt(), 3);
        QCOMPARE(QDir(cacheFolder()).entryList({QStringLiteral("oed2-*.cidx")}), indexes);

        // A separate output is always built and leaves the cache alone.
        const QString output = m_dir.filePath(QStringLiteral("separate.cidx"));
        result = run({QStringLiteral("oed-build-index"), QStringLiteral("--output"), output}, file);
        QCOMPARE(result.status, 0);
        QVERIFY(QFile::exists(output));
    }

    void outputInsideTheSourceIsAUsageError()
    {
        const QString file = write(oed2fixtures::sgmlText(entries()));
        const QString folder = QFileInfo(file).absolutePath();
        Result result = run({QStringLiteral("oed-build-index"), QStringLiteral("--oed"), folder, QStringLiteral("--output"),
                             folder + QStringLiteral("/oed2.cidx")});
        QCOMPARE(result.status, 64);
        QVERIFY(result.err.contains(u"outside the OED2 source"));
        result = run({QStringLiteral("oed-build-index"), QStringLiteral("--oed"), file, QStringLiteral("--output"), file});
        QCOMPARE(result.status, 64);
        QVERIFY(!QFile::exists(folder + QStringLiteral("/oed2.cidx")));
    }

    void interruptedBuildLeavesNoFiles()
    {
        // About 600 dense blocks: long enough to interrupt during the build.
        const QString file = write(oed2fixtures::sampleText(2'399'999, 40, 4000));
        const QString output = m_dir.filePath(QStringLiteral("interrupted/oed2.cidx"));
        QDir().mkpath(QFileInfo(output).absolutePath());
        fixtures::write(output, "previous");
        QProcess tool;
        tool.setProcessEnvironment(environment(file));
        tool.start(QStringLiteral(CALD_TOOL_PATH), {QStringLiteral("oed-build-index"), QStringLiteral("--output"), output});
        QVERIFY(tool.waitForStarted());
        tool.setReadChannel(QProcess::StandardError); // progress is written there
        QByteArray err;
        while (!err.contains("text:") && tool.state() == QProcess::Running) {
            tool.waitForReadyRead(10000);
            err += tool.readAllStandardError();
        }
        QVERIFY(tool.state() == QProcess::Running);
        ::kill(pid_t(tool.processId()), SIGINT);
        QVERIFY(tool.waitForFinished(60000));
        QCOMPARE(tool.exitStatus(), QProcess::NormalExit);
        QCOMPARE(tool.exitCode(), 128 + SIGINT);
        QVERIFY(QString::fromUtf8(err + tool.readAllStandardError()).contains(u"previous index is unchanged"));
        QFile previous(output);
        QVERIFY(previous.open(QIODevice::ReadOnly));
        QCOMPARE(previous.readAll(), QByteArray("previous"));
        QCOMPARE(QDir(QFileInfo(output).absolutePath()).entryList(QDir::Files | QDir::Hidden), QStringList{QStringLiteral("oed2.cidx")});
    }

    // 4.3: oed-search.

    void searchPrintsHeadwordPartOfSpeechAndSense()
    {
        const QString file = write(oed2fixtures::sgmlText(entries()));
        QCOMPARE(run({QStringLiteral("oed-build-index")}, file).status, 0);
        Result result = run({QStringLiteral("oed-search"), QStringLiteral("set")}, file);
        QCOMPARE(result.status, 0);
        QCOMPARE(result.out, QByteArray("e0\tset n.¹\ne1\tset v.¹\ne0.1\tset n.¹ 1 — set piece\n"));
        QVERIFY(result.err.contains(u"3 results"));
        result = run({QStringLiteral("oed-search"), QStringLiteral("sette")}, file);
        QCOMPARE(result.out, QByteArray("e2\tsette\n"));
        result = run({QStringLiteral("oed-search"), QStringLiteral("momus"), QStringLiteral("--full-text")}, file);
        QCOMPARE(result.status, 0);
        QCOMPARE(result.out, QByteArray("e0.1\tset n.¹ 1\n"));
        result = run({QStringLiteral("oed-search"), QStringLiteral("nothing-at-all")}, file);
        QCOMPARE(result.status, 0);
        QVERIFY(result.out.isEmpty());
        // A malformed query is a data error; a missing index means no input.
        QCOMPARE(run({QStringLiteral("oed-search"), QStringLiteral("set |")}, file).status, 65);
        QCOMPARE(run({QStringLiteral("oed-search")}, file).status, 64);
        const QString other = write(oed2fixtures::sgmlText(entries() + "<e><hg><hw>x</hw></hg></e>"));
        result = run({QStringLiteral("oed-search"), QStringLiteral("set")}, other);
        QCOMPARE(result.status, 66);
        QVERIFY(result.err.contains(u"oed-build-index"));
    }

    // 5.4: oed-entry and oed-validate --render.

    void entryPrintsTheRenderedText()
    {
        const QString file = write(oed2fixtures::sgmlText(entries()));
        QCOMPARE(run({QStringLiteral("oed-build-index")}, file).status, 0);
        Result result = run({QStringLiteral("oed-entry"), QStringLiteral("e2")}, file);
        QCOMPARE(result.status, 0);
        QCOMPARE(QString::fromUtf8(result.out), QStringLiteral("== e2 sette\nsette, obs. form of set v.1.\n"));
        result = run({QStringLiteral("oed-entry"), QStringLiteral("set")}, file);
        QCOMPARE(result.status, 0);
        const QStringList lines = QString::fromUtf8(result.out).split(u'\n', Qt::SkipEmptyParts);
        QCOMPARE(lines.value(0), QStringLiteral("== e0 set n.¹"));
        QCOMPARE(lines.value(1), QStringLiteral("set (sɛt), n.1"));
        QCOMPARE(lines.value(2), QStringLiteral("  1. A group; set piece."));
        QVERIFY(lines.contains(QStringLiteral("== e1 set v.¹")));
        QCOMPARE(run({QStringLiteral("oed-entry"), QStringLiteral("e99")}, file).status, 65);
        QCOMPARE(run({QStringLiteral("oed-entry")}, file).status, 64);
    }

    void renderingCheckFindsDroppedTags()
    {
        const QString file = write(oed2fixtures::sgmlText(entries()));
        QCOMPARE(run({QStringLiteral("oed-build-index")}, file).status, 0);
        Result result = run({QStringLiteral("oed-validate"), QStringLiteral("--render")}, file);
        QCOMPARE(result.status, 0);
        QJsonObject report = QJsonDocument::fromJson(result.out).object();
        QCOMPARE(report.value(u"entries").toInt(), 3);
        QVERIFY(report.value(u"ok").toBool());
        // A tag the style table lacks fails the check.
        const QString other = write(oed2fixtures::sgmlText("<e><hg><hw>odd</hw></hg> <s4>An <zz>unknown</zz> tag.</s4></e>"));
        QCOMPARE(run({QStringLiteral("oed-build-index")}, other).status, 0);
        result = run({QStringLiteral("oed-validate"), QStringLiteral("--render")}, other);
        QCOMPARE(result.status, 1);
        report = QJsonDocument::fromJson(result.out).object();
        QCOMPARE(report.value(u"unknown_tags").toObject().value(u"zz").toInt(), 1);
        QVERIFY(!report.value(u"ok").toBool());
    }

    // 6.2: oed-links.

    void linkReportCountsAndListsReferences()
    {
        const QString file = write(oed2fixtures::sgmlText(entries()));
        QCOMPARE(run({QStringLiteral("oed-build-index")}, file).status, 0);
        const Result result = run({QStringLiteral("oed-links")}, file);
        QCOMPARE(result.status, 0);
        const QJsonObject report = QJsonDocument::fromJson(result.out).object();
        QCOMPARE(report.value(u"links").toInt(), 3);
        QCOMPARE(report.value(u"resolved").toInt(), 2);
        QCOMPARE(report.value(u"unresolved").toInt(), 1);
        const QJsonObject unresolved = report.value(u"unresolved_references").toArray().at(0).toObject();
        QCOMPARE(unresolved.value(u"entry").toString(), QStringLiteral("e1"));
        QCOMPARE(unresolved.value(u"label").toString(), QStringLiteral("set v.¹"));
        QCOMPARE(unresolved.value(u"text").toString(), QStringLiteral("nowhere"));
        QCOMPARE(report.value(u"by_kind").toObject().value(u"headword").toObject().value(u"resolved").toInt(), 2);
        QVERIFY(result.err.contains(u"2 of 3 cross-references resolve"));
        QCOMPARE(run({QStringLiteral("oed-links"), QStringLiteral("extra")}, file).status, 64);
    }

    // The supplied disc, with the index the ctest fixture builds.
    void searchesTheSuppliedDisc()
    {
        const QString disc = qEnvironmentVariable("CALD_TEST_OED");
        const QString index = qEnvironmentVariable("CALD_TEST_OED_INDEX");
        if (disc.isEmpty() || index.isEmpty() || !QFile::exists(index)) {
            QSKIP("Set CALD_TEST_OED to run full-disc tests");
        }
        auto search = [&](const QStringList &arguments) {
            const Result result = run(QStringList{QStringLiteral("oed-search")} + arguments + QStringList{QStringLiteral("--index"), index}, disc);
            return QString::fromUtf8(result.out).split(u'\n', Qt::SkipEmptyParts);
        };
        QStringList lines = search({QStringLiteral("deputte")});
        QVERIFY(std::any_of(lines.cbegin(), lines.cend(), [](const QString &line) { return line.section(u'\t', 1).startsWith(u"depute "); }));
        lines = search({QStringLiteral("iterative function")});
        QVERIFY(std::any_of(lines.cbegin(), lines.cend(), [](const QString &line) {
            return line.section(u'\t', 0, 0).contains(u'.') && line.section(u'\t', 1).startsWith(u"iterative ");
        }));
        lines = search({QStringLiteral("set")});
        QCOMPARE(lines.mid(0, 4), (QStringList{lines.value(0).section(u'\t', 0, 0) + QStringLiteral("\tset n.¹"),
                                               lines.value(1).section(u'\t', 0, 0) + QStringLiteral("\tset n.²"),
                                               lines.value(2).section(u'\t', 0, 0) + QStringLiteral("\tset v.¹"),
                                               lines.value(3).section(u'\t', 0, 0) + QStringLiteral("\tset v.²")}));
        // Status signs and pronunciation, as docs/entry-rendering.md shows them.
        auto entry = [&](const QString &name) {
            return QString::fromUtf8(run({QStringLiteral("oed-entry"), name, QStringLiteral("--index"), index}, disc).out);
        };
        QVERIFY(entry(QStringLiteral("momurdotes")).contains(u"\n†ˈmomurdotes, n. pl. Obs."));
        QVERIFY(entry(QStringLiteral("Momus")).contains(u"\n‖Momus"));
        QVERIFY(entry(QStringLiteral("acceptably")).contains(u"acceptably (ækˈsɛptəblɪ), adv."));
        const QJsonObject links = QJsonDocument::fromJson(run({QStringLiteral("oed-links"), QStringLiteral("--index"), index}, disc).out).object();
        QVERIFY(links.value(u"resolved_percent").toDouble() >= 95.0);
        lines = search({QStringLiteral("Momus"), QStringLiteral("--full-text")});
        QVERIFY(lines.size() > 10);
        QVERIFY(std::count_if(lines.cbegin(), lines.cend(), [](const QString &line) { return !line.section(u'\t', 1).startsWith(u"Momus"); }) > 10);
    }
};

QTEST_GUILESS_MAIN(Oed2ToolTest)
#include "tst_oed2tool.moc"
