#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include "corpus.h"
#include "corpuserror.h"
#include "fixtures.h"
#include "validation.h"

namespace {

// A complete synthetic corpus: every collection has one resource, and the
// entry references an include, a pronunciation, a SMART page, a word-building
// page and a verb-ending page that exist.
void writeSyntheticCorpus(const QString &root, const QByteArray &entry)
{
    fixtures::writeCorpusMarkers(root);
    const QList<std::pair<QByteArray, int>> flat{{"", 0}};
    auto single = [&](const QString &collection, const QByteArray &name, const QByteArray &payload) {
        fixtures::writeCollection(root, collection, flat, {{name, 0, payload + '\0'}});
    };
    fixtures::writeCollection(root, QStringLiteral("fs"), {{"", 0}, {"00000", 0}, {"0000000", 1}}, {{"000000001.xml", 2, entry + '\0'}});
    single(QStringLiteral("fs/include"), "inc.xml", "<head/>");
    single(QStringLiteral("popup_fs"), "p.xml", "<entry/>");
    single(QStringLiteral("as"), "a.xml", "<entry/>");
    fixtures::writeCollection(root, QStringLiteral("st"), {{"", 0}, {"ABC_", 0}}, {{"ABC.xml", 1, fixtures::raw("<category/>\0")}});
    single(QStringLiteral("sound"), "uk.mp3", QByteArray("ID3\0\x01", 5));
    single(QStringLiteral("pict"), "p.htm", "<html/>");
    single(QStringLiteral("thumb"), "t.jpg", "\xff\xd8\xff\xd9");
    single(QStringLiteral("study_pages"), "s.pdf", "%PDF-1.4");
    single(QStringLiteral("exercises"), "e.htm", "<html/>");
    single(QStringLiteral("help"), "h.htm", "<html/>");
    single(QStringLiteral("extra/wordbuild"), "WB1.HTM", "<html/>");
    single(QStringLiteral("extra/vending"), "V1.HTM", "<html/>");
}

const QByteArray GoodEntry = "<entry id=\"000000001\"><include path=\"inc.xml\"/><spoken-pron file=\"uk.mp3\"/>"
                             "<x ref_entry=\"000000001\">self</x><cat-xref code=\"ABC\"/>"
                             "<word-building><sk_img file=\"wordbuild/WB1\"/></word-building>"
                             "<verb-endings><sk_img file=\"vendings/V1\"/></verb-endings></entry>";

int runTool(const QStringList &arguments, QByteArray *output = nullptr)
{
    QProcess tool;
    tool.start(QStringLiteral(CALD_TOOL_PATH), arguments);
    if (!tool.waitForFinished(60000)) {
        return -1;
    }
    if (output) {
        *output = tool.readAllStandardOutput();
    }
    return tool.exitCode();
}

}

class ValidationTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

private Q_SLOTS:
    void paths()
    {
        QCOMPARE(cald::idPath(QStringLiteral("000123456")), QStringLiteral("00012/0001234/000123456.xml"));
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::idPath(QStringLiteral("12345")));
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::idPath(QStringLiteral("00012345x")));
        QCOMPARE(cald::categoryPath(QStringLiteral("IID")), QStringLiteral("IID_/IID.xml"));
        QCOMPARE(cald::categoryPath(QStringLiteral("F+B")), QStringLiteral("F+B_/F+B.xml"));
        QCOMPARE(cald::categoryPath(QStringLiteral("KJAAB")), QStringLiteral("KJAA/KJAAB.xml"));
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::categoryPath(QStringLiteral("../x")));
    }

    void cleanCorpus()
    {
        const QString root = m_dir.filePath(QStringLiteral("clean"));
        writeSyntheticCorpus(root, GoodEntry);
        QBuffer resources;
        resources.open(QIODevice::WriteOnly);
        const QJsonObject report = cald::validateCorpus(cald::Corpus(root), &resources);
        QVERIFY2(report.value(u"ok").toBool(), QJsonDocument(report).toJson().constData());
        QCOMPARE(report.value(u"collections").toObject().size(), 13);
        const QJsonObject counts = report.value(u"reference_counts").toObject();
        for (const char *kind : {"include", "pronunciation", "entry reference", "SMART category", "word building", "verb endings"}) {
            QCOMPARE(counts.value(QLatin1String(kind)).toInteger(), 1);
        }
        QCOMPARE(resources.data().count('\n'), 13);
        const QJsonObject line = QJsonDocument::fromJson(resources.data().split('\n').constFirst()).object();
        QCOMPARE(line.value(u"collection").toString(), QStringLiteral("fs"));
        QCOMPARE(line.value(u"path").toString(), QStringLiteral("00000/0000000/000000001.xml"));
        QCOMPARE(line.value(u"sha256").toString().size(), 64);
    }

    void unresolvedReference()
    {
        const QString root = m_dir.filePath(QStringLiteral("unresolved"));
        writeSyntheticCorpus(root, "<entry><cat-xref code=\"ZZZ\"/></entry>");
        const QJsonObject report = cald::validateCorpus(cald::Corpus(root));
        QVERIFY(!report.value(u"ok").toBool());
        const QJsonArray errors = report.value(u"errors").toArray();
        QCOMPARE(errors.size(), 1);
        QCOMPARE(errors.at(0)[u"resource"].toString(), QStringLiteral("00000/0000000/000000001.xml"));
        QVERIFY(errors.at(0)[u"message"].toString().contains(u"st/ZZZ_/ZZZ.xml"));
        QVERIFY(!errors.at(0)[u"recovery"].toString().isEmpty());
    }

    void forbiddenDocumentType()
    {
        const QString root = m_dir.filePath(QStringLiteral("doctype"));
        writeSyntheticCorpus(root, "<!DOCTYPE entry [<!ENTITY e \"x\">]><entry>&e;</entry>");
        const QJsonObject report = cald::validateCorpus(cald::Corpus(root));
        QCOMPARE(report.value(u"errors").toArray().size(), 1);
    }

    // A truncated archive fails its collection; the others are still counted.
    void truncatedArchive()
    {
        const QString root = m_dir.filePath(QStringLiteral("truncated"));
        writeSyntheticCorpus(root, GoodEntry);
        QFile archive(root + QStringLiteral("/cald3.data/sound.skn/files.skn/CONTENT.tda"));
        QVERIFY(archive.resize(archive.size() - 3));
        const QJsonObject report = cald::validateCorpus(cald::Corpus(root));
        QVERIFY(!report.value(u"ok").toBool());
        const QJsonObject collections = report.value(u"collections").toObject();
        QCOMPARE(collections.value(u"sound").toObject().value(u"errors").toInteger(), 1);
        QCOMPARE(collections.value(u"pict").toObject().value(u"resources").toInteger(), 1);
        QCOMPARE(collections.value(u"pict").toObject().value(u"errors").toInteger(), 0);
        bool soundError = false;
        for (const QJsonValue &error : report.value(u"errors").toArray()) {
            if (error[u"collection"].toString() == u"sound") {
                soundError = error[u"message"].toString().contains(u"Truncated");
            }
        }
        QVERIFY(soundError);
        // The entry's pronunciation still resolves: the file is listed, only
        // its payload archive is damaged, which the sound collection reports.
        QCOMPARE(collections.value(u"fs").toObject().value(u"errors").toInteger(), 0);

        QByteArray output;
        QCOMPARE(runTool({QStringLiteral("validate"), QStringLiteral("--corpus"), root}, &output), 1);
        QVERIFY(!QJsonDocument::fromJson(output).object().value(u"ok").toBool());
    }

    void toolExitCodes()
    {
        const QString root = m_dir.filePath(QStringLiteral("tool"));
        writeSyntheticCorpus(root, GoodEntry);
        QCOMPARE(runTool({QStringLiteral("validate"), QStringLiteral("--corpus"), root}), 0);
        // The resource manifest must not be written into the corpus.
        QCOMPARE(runTool({QStringLiteral("validate"), QStringLiteral("--corpus"), root, QStringLiteral("--resource-manifest"),
                          root + QStringLiteral("/x.jsonl")}),
                 64);
        QCOMPARE(runTool({QStringLiteral("validate"), QStringLiteral("--corpus"), m_dir.filePath(QStringLiteral("none"))}), 66);
        QCOMPARE(runTool({QStringLiteral("unknown"), QStringLiteral("--corpus"), root}), 64);
    }

    void manifests()
    {
        const QString root = m_dir.filePath(QStringLiteral("manifest"));
        writeSyntheticCorpus(root, GoodEntry);
        QByteArray output;
        QCOMPARE(runTool({QStringLiteral("manifest"), QStringLiteral("--corpus"), root}, &output), 0);
        const QJsonObject manifest = QJsonDocument::fromJson(output).object();
        QCOMPARE(manifest.value(u"format").toInt(), 1);
        const QJsonObject files = manifest.value(u"files").toObject();
        QVERIFY(files.contains(u"chrome/cald3.jar"));
        QCOMPARE(files.value(u"chrome/cald3.jar")[u"sha256"].toString(),
                 QStringLiteral("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")); // empty file
        const QString manifestPath = m_dir.filePath(QStringLiteral("manifest.json"));
        fixtures::write(manifestPath, output);
        QCOMPARE(runTool({QStringLiteral("verify-manifest"), manifestPath, QStringLiteral("--corpus"), root}), 0);

        fixtures::write(root + QStringLiteral("/chrome/cald3.jar"), "changed");
        fixtures::write(root + QStringLiteral("/added.txt"), "new");
        QFile::remove(root + QStringLiteral("/cald3.data/help.skn/config.cff"));
        QCOMPARE(runTool({QStringLiteral("verify-manifest"), manifestPath, QStringLiteral("--corpus"), root}, &output), 1);
        const QJsonObject difference = QJsonDocument::fromJson(output).object();
        QCOMPARE(difference.value(u"changed").toArray(), QJsonArray{QStringLiteral("chrome/cald3.jar")});
        QCOMPARE(difference.value(u"added").toArray(), QJsonArray{QStringLiteral("added.txt")});
        QCOMPARE(difference.value(u"missing").toArray(), QJsonArray{QStringLiteral("cald3.data/help.skn/config.cff")});
    }
};

QTEST_GUILESS_MAIN(ValidationTest)
#include "tst_validation.moc"
