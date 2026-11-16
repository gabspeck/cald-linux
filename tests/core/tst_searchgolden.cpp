#include <QSet>
#include <QTest>

#include "golden.h"

// The golden file covers every query class documented in docs/search-index.md.
class SearchGoldenTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void coversDocumentedClasses()
    {
        const QList<golden::Query> queries = golden::load();
        QVERIFY(queries.size() >= 2000);

        QHash<QString, int> classes;
        QSet<QString> collections;
        int malformed = 0;
        int withResults = 0;
        for (const golden::Query &query : queries) {
            ++classes[query.queryClass];
            collections.insert(query.collection);
            malformed += query.malformed;
            withResults += !query.rows.isEmpty();
            QVERIFY(std::is_sorted(query.rows.cbegin(), query.rows.cend()));
        }
        // words, inflections, case and accent normalization, punctuation
        // stripping, intersection, alternatives, quoted adjacency, `*` and
        // `?` wildcards, malformed expressions, SMART codes, advanced filters
        for (const char *name : {"word", "inflection", "case and accents", "punctuation", "intersection", "explicit and", "alternatives",
                                 "mixed operators", "phrase", "prefix wildcard", "suffix wildcard", "infix wildcard",
                                 "single-character wildcard", "wildcard phrase", "malformed", "no results", "SMART code", "SMART prefix",
                                 "advanced word", "advanced filter", "advanced filter combination", "advanced filter with word"}) {
            QVERIFY2(classes.value(QLatin1String(name)) > 0, name);
        }
        QCOMPARE(collections, (QSet<QString>{QStringLiteral("fs"), QStringLiteral("as"), QStringLiteral("st")}));
        QVERIFY(malformed >= 10);
        QVERIFY(withResults > queries.size() / 2);
    }
};

QTEST_GUILESS_MAIN(SearchGoldenTest)
#include "tst_searchgolden.moc"
