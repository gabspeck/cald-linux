#include <QTest>

#include "catalogs.h"
#include "corpus.h"
#include "corpuserror.h"

// The catalogs read from the original custom scripts (custom.jar).
class CatalogsTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // The advanced-search form offers exactly the source's filters and values.
    void advancedFilters()
    {
        const QString root = qEnvironmentVariable("CALD_TEST_CORPUS");
        if (root.isEmpty()) QSKIP("Set CALD_TEST_CORPUS");
        const cald::Corpus corpus(root);
        const auto filters = cald::advancedFilters(corpus);
        QStringList names;
        int values = 0;
        for (const auto &filter : filters) {
            names.append(filter.name);
            values += int(filter.values.size());
        }
        QCOMPARE(names, (QStringList{QStringLiteral("Category"), QStringLiteral("Frequency"), QStringLiteral("Part of speech"), QStringLiteral("Grammar"),
                                     QStringLiteral("Usage"), QStringLiteral("Region"), QStringLiteral("Topic")}));
        QCOMPARE(values, 99);
        // Tokens |1| to |99| in source order.
        int expected = 1;
        for (const auto &filter : filters) {
            for (const auto &[label, token] : filter.values) {
                QCOMPARE(token, QStringLiteral("|%1|").arg(expected++));
            }
        }
        QCOMPARE(filters[0].values[0].first, QStringLiteral("headwords"));
        QCOMPARE(filters[6].values.back().first, QStringLiteral("Weather & climate"));
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::sourceArray(corpus, QStringLiteral("as.js"), QStringLiteral("g_missing")));
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::sourceArray(corpus, QStringLiteral("../as.js"), QStringLiteral("g_AS_Array")));
    }

    void queries()
    {
        QCOMPARE(cald::advancedQuery(QStringLiteral(" lake "), {QStringLiteral("|1|"), QStringLiteral("|15|")}), QStringLiteral("lake |1| |15|"));
        QCOMPARE(cald::advancedQuery(QString(), {QStringLiteral("|7|")}), QStringLiteral("|7|"));
        QCOMPARE(cald::advancedQuery(QStringLiteral("  "), {}), QString());
    }
};

QTEST_GUILESS_MAIN(CatalogsTest)
#include "tst_catalogs.moc"
