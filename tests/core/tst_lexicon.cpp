#include <QElapsedTimer>
#include <QRegularExpression>
#include <QTest>

#include <QTemporaryDir>

#include "fixtures.h"
#include "lexicon.h"
#include "normalize.h"
#include "oed2fixtures.h"
#include "oed2index.h"
#include "oed2sgml.h"
#include "testindex.h"

using namespace cald::index;

class LexiconTest : public QObject
{
    Q_OBJECT

    std::shared_ptr<const cald::SearchIndex> m_index;
    std::unique_ptr<cald::Lexicon> m_lexicon;
    QTemporaryDir m_dir;
    std::shared_ptr<const cald::SearchIndex> m_oed;

    // OED2 headwords: homographs of "set", a ligature, a stress mark.
    static QByteArray oedEntries()
    {
        return "<e><hg><hw>set</hw>, <ps>n.<hm>1</hm></ps></hg> <s4>A group.</s4></e>"
               "<e><hg><hw>set</hw>, <ps>n.<hm>2</hm></ps></hg> <s4>A burrow.</s4></e>"
               "<e><hg><hw>set</hw>, <ps>v.<hm>1</hm></ps></hg> <s4>To put.</s4></e>"
               "<e><hg><hw>setter</hw>, <ps>n.</ps></hg> <s4>A dog.</s4></e>"
               "<e><hg><hw>encyclop&ae.dia</hw>, <hw>encyclopedia</hw></hg> <s4>A book.</s4></e>"
               "<e><hg><hw>ampli&sm.tude</hw>, <ps>n.</ps></hg> <s4>Size.</s4></e>"
               "<ve><hg><hw>&Ae.on</hw></hg>, var. of <xr><x>eon</x></xr>.</ve>";
    }

private Q_SLOTS:
    void initTestCase()
    {
        m_index = openTestIndex();
        if (m_index) {
            m_lexicon = std::make_unique<cald::Lexicon>(*m_index);
        }
        const QString disc = m_dir.filePath(QStringLiteral("OED2.DAT"));
        fixtures::write(disc, oed2fixtures::dataFile(oed2fixtures::sgmlText(oedEntries())));
        cald::buildOed2Index(disc, m_dir.filePath(QStringLiteral("oed2.cidx")));
        m_oed = cald::SearchIndex::open(m_dir.filePath(QStringLiteral("oed2.cidx")), {}, false, IndexKind::Oed2);
    }

    void init()
    {
        if (!m_index && !QByteArray(QTest::currentTestFunction()).startsWith("oed")) {
            QSKIP("Set CALD_TEST_CORPUS (or CALD_TEST_INDEX) to run full-corpus lexicon tests");
        }
    }

    // OED2 keys fold case, accents, stress marks and ligatures.
    void oedKeys()
    {
        QCOMPARE(cald::oed2BrowseKey(u"Æon"), QStringLiteral("aeon"));
        QCOMPARE(cald::oed2BrowseKey(u"encyclopædia"), QStringLiteral("encyclopaedia"));
        QCOMPARE(cald::oed2BrowseKey(u"ampliˈtude"), QStringLiteral("amplitude"));
        QCOMPARE(cald::oed2BrowseKey(u"Café-au-lait"), QStringLiteral("cafeaulait"));
        QCOMPARE(cald::foldOed2(u"Œdipus"), QStringLiteral("oedipus"));
    }

    void oedPositioning()
    {
        const cald::Lexicon lexicon(*m_oed);
        QCOMPARE(lexicon.count(), 8);
        QCOMPARE(lexicon.label(lexicon.position(QStringLiteral("encyclopaedia"))), QStringLiteral("encyclopædia, encyclopedia"));
        for (const QString &typed : {QStringLiteral("aeon"), QStringLiteral("æon"), QStringLiteral("AEON")}) {
            QCOMPARE(lexicon.label(lexicon.position(typed)), QStringLiteral("Æon"));
        }
        QCOMPARE(lexicon.label(lexicon.position(QStringLiteral("amplitude"))), QStringLiteral("ampliˈtude n."));
        // Homographs are separate rows in the dictionary's order, each with its
        // homograph number and part of speech, opening its own entry.
        const qint64 first = lexicon.orderOf(lexicon.position(QStringLiteral("set")));
        QStringList labels;
        std::vector<quint32> entries;
        for (qint64 order = first; order < first + 4; ++order) {
            labels.append(lexicon.label(lexicon.rowAt(order)));
            entries.push_back(lexicon.entryOf(lexicon.rowAt(order)));
        }
        QCOMPARE(labels, (QStringList{QStringLiteral("set n.¹"), QStringLiteral("set n.²"), QStringLiteral("set v.¹"), QStringLiteral("setter n.")}));
        QCOMPARE(entries, (std::vector<quint32>{0, 1, 2, 3}));
    }

    void oedSuggestions()
    {
        const cald::Lexicon lexicon(*m_oed);
        QCOMPARE(lexicon.suggestions(QStringLiteral("encyclopeadia")).value(0), QStringLiteral("encyclopædia, encyclopedia"));
        QCOMPARE(lexicon.suggestions(QStringLiteral("seter")).value(0), QStringLiteral("setter n."));
        QVERIFY(lexicon.suggestions(QStringLiteral("set")).isEmpty() || !lexicon.suggestions(QStringLiteral("set")).contains(u"set n.¹"));
    }

    // The supplied disc, when its index is available.
    void oedSuppliedDisc()
    {
        const QString path = qEnvironmentVariable("CALD_TEST_OED_INDEX");
        if (path.isEmpty() || !QFile::exists(path)) {
            QSKIP("Set CALD_TEST_OED to run full-disc tests");
        }
        const auto index = cald::SearchIndex::open(path, {}, false, IndexKind::Oed2);
        const cald::Lexicon lexicon(*index);
        QCOMPARE(lexicon.label(lexicon.position(QStringLiteral("encyclopaedia"))), QStringLiteral("encyclopædia, encyclopedia"));
        const qint64 first = lexicon.orderOf(lexicon.position(QStringLiteral("set")));
        QStringList labels;
        for (qint64 order = first; order < first + 6; ++order) {
            labels.append(lexicon.label(lexicon.rowAt(order)));
        }
        QCOMPARE(labels, (QStringList{QStringLiteral("set n.¹"), QStringLiteral("set n.²"), QStringLiteral("set v.¹"), QStringLiteral("set v.²"),
                                      QStringLiteral("set ppl. a."), QStringLiteral("set conj.")}));
        QElapsedTimer timer;
        timer.start();
        const QStringList suggestions = lexicon.suggestions(QStringLiteral("encyclopeadia"));
        qInfo("first OED2 suggestions in %lld ms (key table built)", qlonglong(timer.elapsed()));
        QVERIFY(suggestions.contains(QStringLiteral("encyclopædia, encyclopedia")));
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
