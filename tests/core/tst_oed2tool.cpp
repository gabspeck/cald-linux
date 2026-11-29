#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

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

    Result run(const QStringList &arguments, const QString &environmentOed = {})
    {
        QProcess tool;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.remove(QStringLiteral("CALD_OED"));
        if (!environmentOed.isEmpty()) {
            environment.insert(QStringLiteral("CALD_OED"), environmentOed);
        }
        tool.setProcessEnvironment(environment);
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
};

QTEST_GUILESS_MAIN(Oed2ToolTest)
#include "tst_oed2tool.moc"
