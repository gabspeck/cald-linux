#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

class ToolTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_temp;
    QByteArray invoke(const QStringList &arguments, int expected = 0)
    {
        QProcess process;
        process.start(QStringLiteral(CALD_TOOL_PATH), arguments);
        if (!process.waitForFinished(120000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != expected) {
            QTest::qFail(process.readAllStandardError().constData(), __FILE__, __LINE__);
            return {};
        }
        return process.readAllStandardOutput();
    }
    QStringList corpusArgs() const { return {QStringLiteral("--corpus"), qEnvironmentVariable("CALD_TEST_CORPUS")}; }
private Q_SLOTS:
    void initTestCase()
    {
        if (qEnvironmentVariableIsEmpty("CALD_TEST_CORPUS")) QSKIP("Full corpus required");
    }
    void smokeTestReadsTheCurrentIndexAndEntry()
    {
        const auto json = QJsonDocument::fromJson(invoke(corpusArgs() + QStringList{QStringLiteral("smoke-test"), QStringLiteral("--index"), qEnvironmentVariable("CALD_TEST_INDEX")})).object();
        QVERIFY(json.value(QStringLiteral("ok")).toBool());
        QCOMPARE(json.value(QStringLiteral("entry_count")).toInt(), 36840);
        QVERIFY(json.value(QStringLiteral("result_count")).toInt() > 0);
        QVERIFY(json.value(QStringLiteral("entry_xml_readable")).toBool());
    }
    void inventoryKeepsEveryReviewedSourceIdentity()
    {
        const auto markdown = invoke(corpusArgs() + QStringList{QStringLiteral("inventory"), QStringLiteral("--evidence"), QStringLiteral(CALD_SOURCE_DIR "/docs/parity-evidence.json")});
        QStringList keys;
        QStringList exclusions;
        for (const auto &line : QString::fromUtf8(markdown).split(u'\n')) {
            if (!line.startsWith(u"| ")) continue;
            const auto cells = line.split(u'|');
            if (cells.size() < 10 || cells[1].trimmed().size() != 16) continue;
            keys.append(cells[1].trimmed());
            if (cells[7].trimmed() == u"excluded") exclusions.append(cells[1].trimmed());
        }
        keys.sort();
        exclusions.sort();
        QCOMPARE(keys.size(), 2011);
        QCOMPARE(exclusions.size(), 39);
        QCOMPARE(QCryptographicHash::hash(keys.join(u'\n').toUtf8(), QCryptographicHash::Sha256).toHex(), QByteArray(CALD_INVENTORY_KEYS_SHA));
        QCOMPARE(QCryptographicHash::hash(exclusions.join(u'\n').toUtf8(), QCryptographicHash::Sha256).toHex(), QByteArray(CALD_EXCLUSION_KEYS_SHA));
        QVERIFY(!QString::fromUtf8(markdown).contains(QStringLiteral(" | pending | ")));
    }
    void malformedAndUnknownEvidenceIsRejected()
    {
        const QString path = m_temp.filePath(QStringLiteral("bad-evidence.json"));
        for (const auto &bytes : {QByteArray("{invalid"), QByteArray("{\"unknown\":{\"status\":\"verified\",\"evidence\":\"unreviewed\"}}")}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(bytes);
            file.close();
            invoke(corpusArgs() + QStringList{QStringLiteral("inventory"), QStringLiteral("--evidence"), path}, 65);
        }
    }
    void fullCorpus()
    {
        const QString report = m_temp.filePath(QStringLiteral("full-check.json"));
        const auto response = QJsonDocument::fromJson(invoke(corpusArgs() + QStringList{QStringLiteral("full-check"), report,
            QStringLiteral("--index"), qEnvironmentVariable("CALD_TEST_INDEX")})).object();
        QVERIFY(response.value(QStringLiteral("ok")).toBool());
        QFile file(report);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto result = QJsonDocument::fromJson(file.readAll()).object();
        QVERIFY(result.value(QStringLiteral("ok")).toBool());
        QVERIFY(result.value(QStringLiteral("failures")).toArray().isEmpty());
        const auto checks = result.value(QStringLiteral("checks")).toObject();
        const auto validation = checks.value(QStringLiteral("validation")).toObject();
        QCOMPARE(validation.value(QStringLiteral("known_source_gaps")).toArray().size(), 34);
        QVERIFY(validation.value(QStringLiteral("unexpected_errors")).toArray().isEmpty());
        QCOMPARE(checks.value(QStringLiteral("entry_rendering")).toObject().value(QStringLiteral("entries")).toInt(), 36840);
        QVERIFY(checks.value(QStringLiteral("manifest_after")).toObject().value(QStringLiteral("unchanged")).toBool());
    }
};
QTEST_GUILESS_MAIN(ToolTest)
#include "tst_tool.moc"
