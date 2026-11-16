#include <QElapsedTimer>
#include <QRegularExpression>
#include <QTest>

#include "lexicon.h"
#include "normalize.h"
#include "testindex.h"

using namespace cald::index;

class LexiconTest : public QObject
{
    Q_OBJECT

    std::shared_ptr<const cald::SearchIndex> m_index;
    std::unique_ptr<cald::Lexicon> m_lexicon;

private Q_SLOTS:
    void initTestCase()
    {
        m_index = openTestIndex();
        if (!m_index) {
            QSKIP("Set CALD_TEST_CORPUS (or CALD_TEST_INDEX) to run full-corpus lexicon tests");
        }
        m_lexicon = std::make_unique<cald::Lexicon>(*m_index);
    }

    void browseKeys()
    {
        QCOMPARE(cald::browseKey(QStringLiteral("ice-cream")), QStringLiteral("icecream"));
        QCOMPARE(cald::browseKey(QStringLiteral("CAFÉ")), QStringLiteral("cafe"));
        QCOMPARE(cald::browseKey(QStringLiteral("rock &amp; roll")), QStringLiteral("rock&roll"));
        QCOMPARE(cald::simplify(QStringLiteral("Straße")), QStringLiteral("strasse"));
    }

    void positioning()
    {
        QCOMPARE(m_lexicon->count(), 41886);
        QCOMPARE(m_lexicon->label(m_lexicon->position(QStringLiteral("abominable snowman"))), QStringLiteral("abominable snowman"));
        QCOMPARE(m_lexicon->position(QStringLiteral("CAFÉ")), m_lexicon->position(QStringLiteral("cafe")));
        QCOMPARE(m_lexicon->label(m_lexicon->position(QStringLiteral("aide-mémoire"))), QStringLiteral("aide-mémoire"));
        // Past the last key: the last headword; empty text: the first.
        QCOMPARE(m_lexicon->position(QStringLiteral("zzzzzz")), m_lexicon->rowAt(m_lexicon->count() - 1));
        QCOMPARE(m_lexicon->position(QString()), m_lexicon->rowAt(0));
        // Typing a prefix lands on the first word with it.
        QVERIFY(m_lexicon->label(m_lexicon->position(QStringLiteral("dictio"))).startsWith(u"dictio"));
    }

    // Homographs stay separate rows next to each other, in source order.
    void homographs()
    {
        const qint64 first = m_lexicon->position(QStringLiteral("a"));
        QCOMPARE(m_lexicon->orderOf(first), 0);
        QStringList labels;
        for (qint64 order = 0; order < 2; ++order) {
            labels.append(m_lexicon->label(m_lexicon->rowAt(order)));
        }
        QCOMPARE(labels, (QStringList{QStringLiteral("a"), QStringLiteral("A")}));
        const qint64 bank = m_lexicon->orderOf(m_lexicon->position(QStringLiteral("bank")));
        int banks = 0;
        for (qint64 order = bank; m_lexicon->label(m_lexicon->rowAt(order)).compare(u"bank", Qt::CaseInsensitive) == 0; ++order) {
            ++banks;
        }
        QVERIFY2(banks >= 1, "bank");
        for (qint64 order = 0; order < m_lexicon->count(); ++order) {
            QCOMPARE(m_lexicon->orderOf(m_lexicon->rowAt(order)), order);
        }
    }

    void unreachableHeadwordsOpen_data()
    {
        QTest::addColumn<QString>("label");
        for (const char *label : {"aide-mémoire", "geddit?", "vitamin B12", "$64000 question", "2:1"}) {
            QTest::newRow(label) << QString::fromUtf8(label);
        }
    }

    void unreachableHeadwordsOpen()
    {
        QFETCH(QString, label);
        const cald::QueryEngine engine(*m_index);
        QVERIFY(engine.search(label, Dictionary).empty()); // the query rule cannot reach it
        const auto results = m_lexicon->headwordResults(label);
        QVERIFY(!results.empty());
        for (const cald::SearchResult &result : results) {
            // The word list writes "$64000" where the entry has "$64,000".
            const QString display = cald::plainText(m_index->string(m_index->records(Dictionary)[result.record].display))
                                        .remove(QRegularExpression(QStringLiteral("(?<=\\d),(?=\\d)")));
            QVERIFY2(display.contains(label.left(4)), qPrintable(display));
        }
        QVERIFY(m_lexicon->headwordResults(QString()).empty());
        QVERIFY(m_lexicon->headwordResults(QStringLiteral("no such headword")).empty());
    }

    void suggestions_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("intended");
        const QList<std::pair<const char *, const char *>> cases{
            {"dictionry", "dictionary"}, {"recieve", "receive"},       {"accomodate", "accommodate"}, {"definately", "definitely"},
            {"seperate", "separate"},   {"occurence", "occurrence"}, {"goverment", "government"},   {"wierd", "weird"},
            {"untill", "until"},        {"beleive", "believe"},      {"tommorow", "tomorrow"},
        };
        for (const auto &[typed, intended] : cases) {
            QTest::newRow(typed) << QString::fromUtf8(typed) << QString::fromUtf8(intended);
        }
    }

    void suggestions()
    {
        QFETCH(QString, typed);
        QFETCH(QString, intended);
        m_lexicon->suggestions(QStringLiteral("warm")); // key table built once, outside the timing
        QElapsedTimer timer;
        timer.start();
        const QStringList found = m_lexicon->suggestions(typed);
        const qint64 us = timer.nsecsElapsed() / 1000;
        QVERIFY2(found.contains(intended), qPrintable(found.join(u", ")));
        QVERIFY(found.size() <= 8);
        QVERIFY2(us < 5000, qPrintable(QStringLiteral("%1 us").arg(us)));
    }
};

QTEST_GUILESS_MAIN(LexiconTest)
#include "tst_lexicon.moc"
