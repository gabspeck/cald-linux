#include <QElapsedTimer>
#include <QTest>

#include <algorithm>

#include "golden.h"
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

private Q_SLOTS:
    void initTestCase()
    {
        m_index = openTestIndex();
        if (!m_index) {
            QSKIP("Set CALD_TEST_CORPUS (or CALD_TEST_INDEX) to run full-corpus query tests");
        }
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
