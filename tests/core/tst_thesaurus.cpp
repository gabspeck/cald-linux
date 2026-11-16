#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "corpus.h"
#include "corpuserror.h"
#include "entrydocument.h"
#include "entrylinks.h"
#include "fixtures.h"
#include "queryengine.h"
#include "searchindex.h"
#include "testindex.h"
#include "thesaurus.h"
#include "validation.h"

using cald::CorpusError;
using cald::Thesaurus;

class ThesaurusTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<cald::Corpus> m_corpus;
    std::shared_ptr<const cald::SearchIndex> m_index;
    std::shared_ptr<const Thesaurus> m_thesaurus;

    bool full() const
    {
        return m_thesaurus != nullptr;
    }

    static Thesaurus::Evidence evidence(const QString &id, const QString &page, const QString &display = QStringLiteral("<span><DISPLAY><hw>word</hw></DISPLAY></span>"))
    {
        return {1, id, QStringLiteral("x/") + id + QStringLiteral(".xml"), display, page.toUtf8()};
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString root = qEnvironmentVariable("CALD_TEST_CORPUS");
        m_index = openTestIndex();
        if (root.isEmpty() || !m_index) {
            return; // synthetic tests only
        }
        m_corpus = std::make_unique<cald::Corpus>(root);
        m_corpus->setIndex(m_index);
        m_thesaurus = Thesaurus::load(*m_corpus, m_index.get());
    }

    // Every source page plus the three reconstructed ones; every parent chain
    // reaches the root and every relation names a known category.
    void hierarchy()
    {
        if (!full()) QSKIP("Set CALD_TEST_CORPUS");
        QCOMPARE(m_thesaurus->size(), 2177);
        QVERIFY2(m_thesaurus->problems().isEmpty(), qPrintable(m_thesaurus->problems().join(u'\n')));
        int reachable = 0;
        const std::function<void(const QString &)> walk = [&](const QString &code) {
            for (const QString &child : m_thesaurus->children(code)) {
                ++reachable;
                walk(child);
            }
        };
        walk(QString());
        QCOMPARE(reachable, 2177);
        for (const QString &code : m_thesaurus->children(QString())) {
            QVERIFY(m_thesaurus->category(code)->parent.isEmpty() || m_thesaurus->category(code)->reconstructed);
        }
        // Spot check of relations naming known categories.
        const cald::Category *kja = m_thesaurus->category(QStringLiteral("KJA"));
        QVERIFY(kja);
        for (const cald::CategoryRelation &relation : kja->relations) {
            QVERIFY(relation.code.isEmpty() || m_thesaurus->category(relation.code));
        }
    }

    void drawingAndPainting()
    {
        if (!full()) QSKIP("Set CALD_TEST_CORPUS");
        const cald::Category *kja = m_thesaurus->category(QStringLiteral("KJA"));
        QCOMPARE(kja->title, QStringLiteral("Drawing and painting"));
        QCOMPARE(kja->parent, QStringLiteral("KJ"));
        QCOMPARE(m_thesaurus->ancestors(QStringLiteral("KJA")), (QStringList{QStringLiteral("K"), QStringLiteral("KJ")}));
        QCOMPARE(m_thesaurus->children(QStringLiteral("KJA")),
                 (QStringList{QStringLiteral("KJAF"), QStringLiteral("KJAE"), QStringLiteral("KJAB"), QStringLiteral("KJAD"), QStringLiteral("KJAC")}));
        int siblings = 0;
        for (const auto &relation : kja->relations) {
            siblings += relation.kind == u"sibling";
        }
        QCOMPARE(siblings, 9);
        const auto results = cald::QueryEngine(*m_index).search(Thesaurus::query(QStringLiteral("KJA")), cald::index::Smart);
        QCOMPARE(results.size(), size_t(219));
    }

    // All three reconstruction scenarios' full-corpus parts: labels, senses,
    // notice, unavailable hierarchy and provenance.
    void reconstructedPages_data()
    {
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QStringList>("labels");
        QTest::newRow("IID") << QStringLiteral("IID") << QStringLiteral("Physical properties of solids, liquids and gases")
                             << QStringList{QStringLiteral("allotropy"), QStringLiteral("allotropic"), QStringLiteral("atomic number"), QStringLiteral("immiscible"),
                                            QStringLiteral("meniscus"), QStringLiteral("miscible"), QStringLiteral("undiluted")};
        QTest::newRow("KJAA") << QStringLiteral("KJAA") << QStringLiteral("Artistic styles and genres") << QStringList{QStringLiteral("Regency")};
        QTest::newRow("F+B") << QStringLiteral("F+B") << QStringLiteral("Steady, regular and unchanged") << QStringList{QStringLiteral("season creep")};
    }
    void reconstructedPages()
    {
        if (!full()) QSKIP("Set CALD_TEST_CORPUS");
        QFETCH(QString, code);
        QFETCH(QString, title);
        QFETCH(QStringList, labels);
        const cald::Category *category = m_thesaurus->category(code);
        QVERIFY(category);
        QVERIFY(category->reconstructed);
        QCOMPARE(category->title, title);
        QVERIFY(m_thesaurus->children(code).isEmpty());
        const cald::ReconstructedCategory page = Thesaurus::reconstruct(*m_corpus, *m_index, code);
        QStringList found;
        for (const auto &result : page.results) {
            found.append(result.label);
            QCOMPARE(m_corpus->find(QStringLiteral("as"), result.sensePath) >= 0, true);
        }
        QCOMPARE(found, labels);
        const QByteArray xml = page.xml();
        QVERIFY(xml.contains("reconstructed=\"true\""));
        QVERIFY(xml.contains("hierarchy=\"unavailable\""));
        const QJsonObject provenance = QJsonDocument::fromJson(page.provenanceJson()).object();
        QCOMPARE(provenance.value(u"result_count").toInt(), labels.size());
        QCOMPARE(provenance.value(u"hierarchy").toString(), QStringLiteral("unavailable"));
        // Its vocabulary is reachable through the same query as other pages.
        QVERIFY(!cald::QueryEngine(*m_index).search(Thesaurus::query(code), cald::index::Smart).empty());
    }

    void exportRefusesTheCorpusAndWritesProvenance()
    {
        if (!full()) QSKIP("Set CALD_TEST_CORPUS");
        QVERIFY_THROWS_EXCEPTION(CorpusError, Thesaurus::exportReconstructed(*m_corpus, *m_index, m_corpus->root() + QStringLiteral("/recovered")));
        QTemporaryDir out;
        const QStringList codes = Thesaurus::exportReconstructed(*m_corpus, *m_index, out.path());
        QCOMPARE(codes, Thesaurus::reconstructableCodes());
        for (const QString &code : codes) {
            QVERIFY(QFile::exists(out.filePath(cald::categoryPath(code))));
        }
        QFile provenance(out.filePath(QStringLiteral("provenance.json")));
        QVERIFY(provenance.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(provenance.readAll()).object().value(u"pages").toArray().size(), 3);
        QVERIFY_THROWS_EXCEPTION(CorpusError, Thesaurus::reconstruct(*m_corpus, *m_index, QStringLiteral("KJA")));
    }

    // A corpus that supplies an original page uses it instead.
    void originalPageTakesPrecedence()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("corpus"));
        fixtures::writeCorpusMarkers(root);
        fixtures::writeCollection(root, QStringLiteral("st"), {{"", 0}, {"IID_", 0}, {"I___", 0}},
                                  {{"IID.xml", 1,
                                    fixtures::raw("<thes id=\"IID\"><parent><id>I</id><description>Science</description></parent>"
                                                  "<me><id>IID</id><description>Original title</description></me></thes>\0")},
                                   {"I.xml", 2, fixtures::raw("<thes id=\"I\"><me><id>I</id><description>Science</description></me></thes>\0")}});
        cald::Corpus corpus(root);
        const auto thesaurus = Thesaurus::load(corpus, nullptr);
        const cald::Category *iid = thesaurus->category(QStringLiteral("IID"));
        QVERIFY(iid);
        QVERIFY(!iid->reconstructed);
        QCOMPARE(iid->title, QStringLiteral("Original title"));
        QCOMPARE(thesaurus->children(QStringLiteral("I")), QStringList{QStringLiteral("IID")});
        // The other two pages are absent and cannot be reconstructed here.
        QCOMPARE(thesaurus->problems().size(), 2);
        QVERIFY(!thesaurus->category(QStringLiteral("KJAA")));
    }

    // Incomplete or conflicting evidence is reported, never filled in.
    void evidenceProblems()
    {
        const QString code = QStringLiteral("IID");
        const QString good = QStringLiteral("<sense id=\"1\"><cat-xref code=\"IID\">Label</cat-xref></sense>");
        QCOMPARE(Thesaurus::fromEvidence(code, {evidence(QStringLiteral("1"), good)}).title, QStringLiteral("Label"));
        // The page belongs to another sense.
        QVERIFY_THROWS_EXCEPTION(CorpusError, Thesaurus::fromEvidence(code, {evidence(QStringLiteral("2"), good)}));
        // No label for the code.
        QVERIFY_THROWS_EXCEPTION(CorpusError,
                                 Thesaurus::fromEvidence(code, {evidence(QStringLiteral("1"), QStringLiteral("<sense id=\"1\"><cat-xref code=\"X\">L</cat-xref></sense>"))}));
        // An empty label.
        QVERIFY_THROWS_EXCEPTION(CorpusError,
                                 Thesaurus::fromEvidence(code, {evidence(QStringLiteral("1"), QStringLiteral("<sense id=\"1\"><cat-xref code=\"IID\"> </cat-xref></sense>"))}));
        // Two senses disagree on the label.
        QVERIFY_THROWS_EXCEPTION(CorpusError,
                                 Thesaurus::fromEvidence(code, {evidence(QStringLiteral("1"), good),
                                                                evidence(QStringLiteral("2"), QStringLiteral("<sense id=\"2\"><cat-xref code=\"IID\">Other</cat-xref></sense>"))}));
        // No surviving senses.
        QVERIFY_THROWS_EXCEPTION(CorpusError, Thesaurus::fromEvidence(code, {}));
        // Unsafe XML.
        QVERIFY_THROWS_EXCEPTION(CorpusError,
                                 Thesaurus::fromEvidence(code, {evidence(QStringLiteral("1"), QStringLiteral("<!DOCTYPE x [<!ENTITY e \"a\">]><sense id=\"1\">&e;</sense>"))}));
        QVERIFY_THROWS_EXCEPTION(CorpusError, Thesaurus::fromEvidence(QStringLiteral("KJA"), {}));
    }

    // The expanded view: a heading per result linked to the entry at its
    // sense, then the sense content; the rest behind "Show more".
    void resultsDocument()
    {
        if (!full()) QSKIP("Set CALD_TEST_CORPUS");
        const auto results = cald::QueryEngine(*m_index).search(Thesaurus::query(QStringLiteral("KJA")), cald::index::Smart);
        std::vector<cald::ResultItem> items;
        const auto records = m_index->records(cald::index::Smart);
        for (const auto &result : results) {
            const auto &record = records[result.record];
            items.push_back({m_index->string(m_index->entries()[result.entry].id), m_index->string(record.sourceId), m_index->string(record.resource),
                             QStringLiteral("item")});
        }
        cald::EntryStyle style;
        style.font = QFont();
        const auto document = cald::buildResultsDocument(*m_corpus, items, QStringLiteral("Drawing and painting"), style, {}, 50);
        QCOMPARE(document->title, QStringLiteral("Drawing and painting"));
        QVERIFY2(document->unknownTags.isEmpty(), qPrintable(QStringList(document->unknownTags.keys()).join(u',')));
        int headings = 0;
        QString more;
        for (const auto &link : document->links) {
            if (link.href == cald::entryLink(items[0].entryId, items[0].senseId)) {
                ++headings;
            }
            if (link.href.startsWith(u"cald:action/more")) {
                more = link.href;
            }
        }
        QVERIFY(headings >= 1);
        QCOMPARE(cald::parseEntryLink(more).args.value(QStringLiteral("count")), QStringLiteral("100"));
        QVERIFY(document->plainText().contains(QStringLiteral("Showing 50 of 219 matches.")));
        // Every result fits when the limit allows.
        const auto all = cald::buildResultsDocument(*m_corpus, items, QString(), style, {}, 500);
        QVERIFY(!all->plainText().contains(QStringLiteral("Showing")));
    }
};

QTEST_GUILESS_MAIN(ThesaurusTest)
#include "tst_thesaurus.moc"
