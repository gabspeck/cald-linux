#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

#include "fixtures.h"
#include "golden.h"
#include "oed2fixtures.h"
#include "oed2index.h"
#include "oed2sample.h"
#include "queryengine.h"
#include "testindex.h"

using namespace cald::index;

namespace {

SearchCollection collectionOf(const QString &name)
{
    return name == u"as" ? Advanced : name == u"st" ? Smart : Dictionary;
}

double percentile(QList<double> values, double fraction)
{
    if (values.isEmpty()) {
        return 0;
    }
    std::sort(values.begin(), values.end());
    return values.at(std::clamp<qsizetype>(qsizetype(std::ceil(fraction * double(values.size()))) - 1, 0, values.size() - 1));
}

bool isWildcard(const golden::Query &query)
{
    return query.query.contains(u'*') || query.query.contains(u'?');
}

}

class QueryTest : public QObject
{
    Q_OBJECT

    std::shared_ptr<const cald::SearchIndex> m_index;
    // A synthetic OED2 disc's index (oed2sample.h).
    QTemporaryDir m_dir;
    std::shared_ptr<const cald::SearchIndex> m_oed;

    std::vector<QString> oedIds(const QString &query, SearchCollection collection)
    {
        std::vector<QString> ids;
        for (const cald::SearchResult &result : cald::QueryEngine(*m_oed).search(query, collection)) {
            ids.push_back(m_oed->string(m_oed->anchors()[result.anchor].id));
        }
        return ids;
    }

private Q_SLOTS:
    void initTestCase()
    {
        m_index = openTestIndex();
        const QString disc = m_dir.filePath(QStringLiteral("OED2.DAT"));
        fixtures::write(disc, oed2fixtures::dataFile(oed2fixtures::sgmlText(oed2sample::sgml())));
        cald::buildOed2Index(disc, m_dir.filePath(QStringLiteral("oed2.cidx")));
        m_oed = cald::SearchIndex::open(m_dir.filePath(QStringLiteral("oed2.cidx")), {}, false, IndexKind::Oed2);
    }

    void init()
    {
        if (!m_index && !QByteArray(QTest::currentTestFunction()).startsWith("oed")) {
            QSKIP("Set CALD_TEST_CORPUS (or CALD_TEST_INDEX) to run full-corpus query tests");
        }
    }

    // OED2 lookup: headwords, variant forms and lemmas, with the same syntax.
    void oedForms()
    {
        using Ids = std::vector<QString>;
        QCOMPARE(oedIds(QStringLiteral("deputte"), OedForms), Ids{QStringLiteral("e3")});         // variant form
        QCOMPARE(oedIds(QStringLiteral("big book"), OedForms), Ids{QStringLiteral("e3.3")});      // <il> phrase
        QCOMPARE(oedIds(QStringLiteral("\"big book\""), OedForms), Ids{QStringLiteral("e3.3")});
        QCOMPARE(oedIds(QStringLiteral("*and"), OedForms), Ids{QStringLiteral("e4")});            // wildcard
        QCOMPARE(oedIds(QStringLiteral("alph?"), OedForms), (Ids{QStringLiteral("e0"), QStringLiteral("e1"), QStringLiteral("e0.1")}));
        QCOMPARE(oedIds(QStringLiteral("arrend | errand"), OedForms), (Ids{QStringLiteral("e2"), QStringLiteral("e4")}));
        QCOMPARE(oedIds(QStringLiteral("ENCYCLOPÆDIA"), OedForms), Ids{QStringLiteral("e3")});
        QCOMPARE(cald::QueryEngine(*m_oed).search(QStringLiteral("alpha"), OedForms, 1).size(), size_t(1));
    }

    // OED2 full text: adjacency within one element, every part of the entry.
    void oedFullText()
    {
        using Ids = std::vector<QString>;
        QCOMPARE(oedIds(QStringLiteral("\"land speculations\""), OedText), Ids{QStringLiteral("e3.3")});
        QCOMPARE(oedIds(QStringLiteral("\"speculations land\""), OedText), Ids{});
        QCOMPARE(oedIds(QStringLiteral("land speculations"), OedText), (Ids{QStringLiteral("e3.3"), QStringLiteral("e4.1")}));
        QCOMPARE(oedIds(QStringLiteral("lorde"), OedText), Ids{QStringLiteral("e0.1")});         // quotation text
        QCOMPARE(oedIds(QStringLiteral("errand"), OedText).size(), size_t(3));                    // etymology, cross-reference, headword
        // A phrase does not run from one quotation into the next.
        QCOMPARE(oedIds(QStringLiteral("\"long the\""), OedText), Ids{});
    }

    void oedCancellation()
    {
        QVERIFY_THROWS_EXCEPTION(cald::QueryCancelled, cald::QueryEngine(*m_oed).search(QStringLiteral("*a*"), OedText, 0, [] { return true; }));
        QVERIFY_THROWS_EXCEPTION(cald::QueryCancelled, cald::QueryEngine(*m_oed).search(QStringLiteral("a*"), OedForms, 0, [] { return true; }));
    }

    // Every golden query returns the prototype's records, in the same order,
    // or the same error.
    void matchesGolden()
    {
        const QList<golden::Query> queries = golden::load();
        QVERIFY(!queries.isEmpty());
        const cald::QueryEngine engine(*m_index);
        QList<double> plain;
        QList<double> wildcard;
        QStringList mismatches;
        for (const golden::Query &query : queries) {
            QElapsedTimer timer;
            timer.start();
            try {
                const auto results = engine.search(query.query, collectionOf(query.collection));
                (isWildcard(query) ? wildcard : plain).append(double(timer.nsecsElapsed()) / 1e6);
                QList<qint64> rows;
                for (const cald::SearchResult &result : results) {
                    rows.append(result.record);
                }
                if (query.malformed) {
                    mismatches.append(QStringLiteral("%1 [%2]: expected error \"%3\"").arg(query.query, query.queryClass, query.error));
                } else if (rows != query.rows) {
                    mismatches.append(QStringLiteral("%1 [%2 %3]: %4 rows, expected %5")
                                          .arg(query.query, query.queryClass, query.collection)
                                          .arg(rows.size())
                                          .arg(query.rows.size()));
                }
            } catch (const cald::QueryError &error) {
                if (!query.malformed || error.message() != query.error) {
                    mismatches.append(QStringLiteral("%1 [%2]: error \"%3\", expected \"%4\"").arg(query.query, query.queryClass, error.message(), query.error));
                }
            }
        }
        qInfo("%lld queries; p95 %.2f ms (max %.2f) without wildcards, %.2f ms (max %.2f) with wildcards", qlonglong(queries.size()),
              percentile(plain, 0.95), percentile(plain, 1.0), percentile(wildcard, 0.95), percentile(wildcard, 1.0));
        for (const QString &mismatch : mismatches.mid(0, 40)) {
            qWarning().noquote() << mismatch;
        }
        QCOMPARE(mismatches.size(), 0);
    }

    void documentedErrors_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("message");
        QTest::newRow("lone quote") << QStringLiteral("\"") << QStringLiteral("Unclosed quotation mark or malformed expression.");
        QTest::newRow("empty phrase") << QStringLiteral("\"\"") << QStringLiteral("A quoted phrase cannot be empty.");
        QTest::newRow("trailing or") << QStringLiteral("dictionary |") << QStringLiteral("A search operator needs a word on each side.");
        QTest::newRow("leading or") << QStringLiteral("| dictionary") << QStringLiteral("A search operator needs a word on each side.");
        QTest::newRow("double and") << QStringLiteral("cat && dog") << QStringLiteral("A search operator needs a word on each side.");
        QTest::newRow("too long") << QString(1001, u'x') << QStringLiteral("The query is too long.");
    }

    void documentedErrors()
    {
        QFETCH(QString, query);
        QFETCH(QString, message);
        const cald::QueryEngine engine(*m_index);
        try {
            engine.search(query, Dictionary);
            QFAIL("no error");
        } catch (const cald::QueryError &error) {
            QCOMPARE(error.message(), message);
        }
    }

    void normalization()
    {
        const cald::QueryEngine engine(*m_index);
        auto rows = [&](const QString &q, SearchCollection c = Dictionary) {
            std::vector<quint32> out;
            for (const auto &r : engine.search(q, c)) {
                out.push_back(r.record);
            }
            return out;
        };
        QCOMPARE(rows(QStringLiteral("CAFÉ")), rows(QStringLiteral("cafe")));
        QCOMPARE(rows(QStringLiteral("dictionary.")), rows(QStringLiteral("dictionary")));
        QCOMPARE(rows(QStringLiteral("look/up")), rows(QStringLiteral("look up")));
        QVERIFY(!rows(QStringLiteral("\"IID*\""), Smart).empty());
        QVERIFY(rows(QStringLiteral("\"iid*\""), Smart).empty()); // SMART codes are case sensitive
        QVERIFY(rows(QStringLiteral("|10|"), Advanced).size() > 1000);
        const auto phrase = rows(QStringLiteral("\"look up\""));
        const auto both = rows(QStringLiteral("look up"));
        QVERIFY(!phrase.empty());
        QVERIFY(std::includes(both.begin(), both.end(), phrase.begin(), phrase.end()));
    }

    void cancellation()
    {
        const cald::QueryEngine engine(*m_index);
        QVERIFY_THROWS_EXCEPTION(cald::QueryCancelled, engine.search(QStringLiteral("*ing"), Dictionary, 0, [] { return true; }));
    }

    void limit()
    {
        const cald::QueryEngine engine(*m_index);
        QCOMPARE(engine.search(QStringLiteral("run*"), Dictionary, 5).size(), size_t(5));
    }
};

QTEST_GUILESS_MAIN(QueryTest)
#include "tst_query.moc"
