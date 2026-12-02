#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "corpuserror.h"
#include "dictionarybackend.h"
#include "lexicon.h"
#include "entrylinks.h"
#include "fixtures.h"
#include "oed2data.h"
#include "oed2fixtures.h"
#include "oed2index.h"
#include "oed2phonetics.h"
#include "oed2render.h"
#include "searchindex.h"

using namespace cald;
using namespace cald::index;

namespace {

// The 88 tag names the supplied disc uses.
const QStringList DiscTags = {
    QStringLiteral("a"),    QStringLiteral("b"),    QStringLiteral("ba"),   QStringLiteral("bch"),  QStringLiteral("bib"),  QStringLiteral("bl"),
    QStringLiteral("bo"),   QStringLiteral("bu"),   QStringLiteral("cb"),   QStringLiteral("cf"),   QStringLiteral("chem"), QStringLiteral("co"),
    QStringLiteral("cu"),   QStringLiteral("dat"),  QStringLiteral("db"),   QStringLiteral("dn"),   QStringLiteral("e"),    QStringLiteral("ed"),
    QStringLiteral("et"),   QStringLiteral("etym"), QStringLiteral("form"), QStringLiteral("fq"),   QStringLiteral("fr"),   QStringLiteral("frac"),
    QStringLiteral("gk"),   QStringLiteral("gr"),   QStringLiteral("hg"),   QStringLiteral("hm"),   QStringLiteral("hw"),   QStringLiteral("i"),
    QStringLiteral("il"),   QStringLiteral("in"),   QStringLiteral("l"),    QStringLiteral("la"),   QStringLiteral("lc"),   QStringLiteral("n"),
    QStringLiteral("nu"),   QStringLiteral("ov"),   QStringLiteral("p"),    QStringLiteral("par"),  QStringLiteral("ph"),   QStringLiteral("pi"),
    QStringLiteral("pqp"),  QStringLiteral("pr"),   QStringLiteral("ps"),   QStringLiteral("pt"),   QStringLiteral("q"),    QStringLiteral("qd"),
    QStringLiteral("qig"),  QStringLiteral("qla"),  QStringLiteral("qp"),   QStringLiteral("qsn"),  QStringLiteral("qt"),   QStringLiteral("r"),
    QStringLiteral("rx"),   QStringLiteral("s"),    QStringLiteral("s0"),   QStringLiteral("s1"),   QStringLiteral("s2"),   QStringLiteral("s3"),
    QStringLiteral("s4"),   QStringLiteral("s5"),   QStringLiteral("s6"),   QStringLiteral("s7a"),  QStringLiteral("s7n"),  QStringLiteral("sc"),
    QStringLiteral("sgk"),  QStringLiteral("sn"),   QStringLiteral("ss"),   QStringLiteral("ssb"),  QStringLiteral("ssi"),  QStringLiteral("su"),
    QStringLiteral("sub"),  QStringLiteral("table"), QStringLiteral("tt"),  QStringLiteral("ve"),   QStringLiteral("vd"),   QStringLiteral("verse"),
    QStringLiteral("vf"),   QStringLiteral("vfl"),  QStringLiteral("w"),    QStringLiteral("x"),    QStringLiteral("xd"),   QStringLiteral("xhd"),
    QStringLiteral("xi"),   QStringLiteral("xid"),  QStringLiteral("xr"),   QStringLiteral("xs"),
};

// Each group of elements in one entry, invented text in the disc's markup.
const QByteArray Groups[] = {
    // 0: head, status, pronunciation, homograph, label.
    "<e st=obs><hg><hw>amper</hw> <pr><ph>&mp@+~</ph></pr>, <ps>n.<hm>2</hm></ps></hg>. <la>rare</la><fq>1</fq>.</e>",
    // 1: senses at every level, status signs and a spurious sense.
    "<e><hg><hw>beta</hw></hg> <s1 num=A><s2 num=I><s4 num=1>One.<s6 num=a>Sub a.</s6><s6 st=obs num=b>Sub b.</s6>"
    "<s7a num=c>Seven a.</s7a><s7n num=ii>Seven n.</s7n></s4></s2></s1><s4 st=spu num=2>Spurious.</s4><sgk num=b>Greek beta.</sgk></e>",
    // 2: etymology, variant forms, cited forms, Greek, a note, an editorial insertion.
    "<e><hg><hw>gamma</hw></hg> <vfl>Also <vd>4&en.5</vd> <vf>gamme</vf>.</vfl> <etym>a. Gr. <gk>gamma</gk>; cf. <cf>gam</cf>.</etym> "
    "<s4>A letter <ed>sic</ed>.<n>See also <i>delta</i>.<p>A second note.</p></n></s4></e>",
    // 3: quotations in their styles.
    "<e><hg><hw>delta</hw></hg> <s4>Sense.</s4><qp><q><qd>1600</qd> <a>Doe</a> <w>Songs</w> <lc>ii. 3</lc> <qt>A delta here.</qt></q>"
    "<q><qd>&c.1700</qd> <bib>in <ba>Roe</ba></bib> <w>Notes</w> <lc>(<tt>title</tt>) 4</lc> <qt>Another.</qt></q></qp></e>",
    // 4: a table, a fraction, sub- and superscripts, sans serif letters, verse.
    "<e><hg><hw>epsilon</hw></hg> <s4>Forms: <table cols=3><xhd>Head.</xhd><l>&tab.One&tab.Two</l><l>A&tab.b&tab.c</l></table> "
    "3<fr><nu>1</nu><dn>2</dn></fr> volts; H<in>2</in>O; 10<su>&min.7</su>; an <ss>L</ss>-shape; <ov>q</ov>."
    "<verse><l>First line,</l><l>second line.</l></verse></s4></e>",
    // 5: cross-references: resolved by headword and sense, and unresolved.
    "<e><hg><hw>zeta</hw></hg> <s4>See <xr><x>beta</x> <xs>A</xs> <xs>I</xs> <xs>1</xs></xr>, <xr><x>nothing</x></xr> and <xr><rx>prec.</rx></xr>.</s4></e>",
};

QByteArray groupsSgml()
{
    QByteArray sgml;
    for (const QByteArray &group : Groups) {
        sgml += group;
    }
    return sgml;
}

}

class Oed2EntryTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    EntryStyle m_style;

    struct Disc {
        QString data;
        std::unique_ptr<SearchIndex> index;
        std::unique_ptr<Oed2Data> oed;
    };
    Disc m_groups;

    Disc build(const QByteArray &sgml, const QString &name)
    {
        Disc disc;
        disc.data = m_dir.filePath(name + QStringLiteral(".DAT"));
        fixtures::write(disc.data, oed2fixtures::dataFile(oed2fixtures::sgmlText(sgml, 512)));
        const QString path = m_dir.filePath(name + QStringLiteral(".cidx"));
        buildOed2Index(disc.data, path);
        disc.index = SearchIndex::open(path, {}, false, IndexKind::Oed2);
        disc.oed = Oed2Data::open(disc.data);
        return disc;
    }

    std::unique_ptr<EntryDocument> render(const Disc &disc, quint32 entry, const EntryOptions &options = {}, const QString &focus = {},
                                          bool firstPart = false)
    {
        const QByteArray sgml = oed2EntrySgml(*disc.oed, disc.index->oedEntries()[entry]);
        return buildOed2EntryDocument(sgml, *disc.index, entry, m_style, options, focus, firstPart);
    }

    static QStringList lines(const EntryDocument &document)
    {
        QStringList out;
        for (const EntryParagraph &paragraph : document.paragraphs) {
            QString text = paragraph.text;
            while (text.startsWith(u' ')) {
                text.remove(0, 1);
            }
            while (text.endsWith(u' ')) {
                text.chop(1);
            }
            out.append(QString(qRound(paragraph.indent / 14) * 2, u' ') + text);
        }
        return out;
    }

    // The format of the first occurrence of `text` in the document.
    static QTextCharFormat formatOf(const EntryDocument &document, const QString &text)
    {
        for (const EntryParagraph &paragraph : document.paragraphs) {
            const qsizetype at = paragraph.text.indexOf(text);
            if (at < 0) {
                continue;
            }
            for (const auto &range : paragraph.formats) {
                if (range.start <= at && at < range.start + range.length) {
                    return range.format;
                }
            }
        }
        return {};
    }

private Q_SLOTS:
    void initTestCase()
    {
        m_style.font = QFont(QStringLiteral("serif"));
        m_style.font.setPointSizeF(10);
        m_style.width = 700;
        m_style.link = QColor(0, 0x6d, 0x62);
        m_style.accent = QColor(0xac, 0x6b, 0x24);
        m_groups = build(groupsSgml(), QStringLiteral("groups"));
    }

    void everyDiscTagHasAStyle()
    {
        QStringList expected = DiscTags;
        expected.sort();
        QCOMPARE(DiscTags.size(), 88);
        QCOMPARE(oed2RenderedTags(), expected);
    }

    void phoneticsTable()
    {
        const Oed2Phonetics &table = Oed2Phonetics::builtin();
        QCOMPARE(table.size(), 62);
        QCOMPARE(table.map("&k\"sEpt@blI"), QStringLiteral("ækˈsɛptəblɪ"));
        QCOMPARE(table.map("A+~"), QStringLiteral("ɑ̃"));
        QByteArray missing;
        QCOMPARE(table.map("a<b", &missing), QStringLiteral("a<b"));
        QCOMPARE(missing, QByteArray("<"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, Oed2Phonetics::parse("a\tb\tone\na\tc\ttwo\n"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, Oed2Phonetics::parse("ab\tc\tlong\n"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, Oed2Phonetics::parse("a\tb\t\n"));
        QCOMPARE(Oed2Phonetics::parse("\\s\t \tspace\n").map(" "), QStringLiteral(" "));
    }

    void headStatusPronunciationAndHomograph()
    {
        const auto document = render(m_groups, 0);
        QCOMPARE(lines(*document), QStringList{QStringLiteral("†amper (æmpə̃), n.2. rare−1.")});
        QCOMPARE(document->title, QStringLiteral("amper n.²"));
        QCOMPARE(formatOf(*document, QStringLiteral("amper")).fontWeight(), int(QFont::Bold));
        QCOMPARE(formatOf(*document, QStringLiteral("2")).verticalAlignment(), QTextCharFormat::AlignSuperScript);
        QVERIFY(formatOf(*document, QStringLiteral("n.")).fontItalic());
        QVERIFY(formatOf(*document, QStringLiteral("rare")).fontItalic());
    }

    void sensesShowNumbersLevelsAndStatus()
    {
        const auto document = render(m_groups, 1);
        QCOMPARE(lines(*document), (QStringList{QStringLiteral("beta"), QStringLiteral("  A."), QStringLiteral("    I."),
                                                 QStringLiteral("      1. One."), QStringLiteral("        a. Sub a."),
                                                 QStringLiteral("        †b. Sub b."), QStringLiteral("        (c) Seven a."),
                                                 QStringLiteral("        (ii) Seven n."), QStringLiteral("  spurious 2. Spurious."),
                                                 QStringLiteral("  β. Greek beta.")}));
        QStringList anchors;
        for (const auto &anchor : document->anchors) {
            anchors.append(anchor.id);
        }
        QCOMPARE(anchors, (QStringList{QStringLiteral("e1"), QStringLiteral("e1.1"), QStringLiteral("e1.2"), QStringLiteral("e1.3"),
                                       QStringLiteral("e1.4"), QStringLiteral("e1.5"), QStringLiteral("e1.6"), QStringLiteral("e1.7"),
                                       QStringLiteral("e1.8"), QStringLiteral("e1.9")}));
        QCOMPARE(document->paragraphOf(QStringLiteral("e1.4")), 4);
        // A sense's anchor runs to the next sense.
        const auto *sense = document->anchor(QStringLiteral("e1.3"));
        QCOMPARE(sense->endParagraph, 3);
        QCOMPARE(document->anchor(QStringLiteral("e1.4"))->endParagraph, 4);
        QCOMPARE(formatOf(*document, QStringLiteral("1.")).foreground().color(), m_style.accent);
    }

    void etymologyFormsGreekAndNotes()
    {
        const auto document = render(m_groups, 2);
        QCOMPARE(lines(*document), (QStringList{QStringLiteral("gamma"), QStringLiteral("Also 4–5 gamme."),
                                                 QStringLiteral("[a. Gr. γαμμα; cf. gam.]"), QStringLiteral("  A letter [sic]."),
                                                 QStringLiteral("  See also delta."), QStringLiteral("  A second note.")}));
        QCOMPARE(formatOf(*document, QStringLiteral("gamme")).fontWeight(), int(QFont::Bold));
        QVERIFY(formatOf(*document, QStringLiteral("gam.")).fontItalic());
        QVERIFY(formatOf(*document, QStringLiteral("delta")).fontItalic());
    }

    void quotationsHaveTheirStyles()
    {
        const auto document = render(m_groups, 3);
        QCOMPARE(lines(*document), (QStringList{QStringLiteral("delta"), QStringLiteral("  Sense."),
                                                 QStringLiteral("    1600 Doe Songs ii. 3 A delta here."),
                                                 QStringLiteral("    c1700 in Roe Notes (title) 4 Another.")}));
        QCOMPARE(formatOf(*document, QStringLiteral("1600")).fontWeight(), int(QFont::Bold));
        QCOMPARE(formatOf(*document, QStringLiteral("Doe")).fontCapitalization(), QFont::SmallCaps);
        QVERIFY(formatOf(*document, QStringLiteral("Songs")).fontItalic());
        QVERIFY(!formatOf(*document, QStringLiteral("ii. 3")).fontItalic());
        QVERIFY(!formatOf(*document, QStringLiteral("A delta here.")).fontItalic());
        QVERIFY(formatOf(*document, QStringLiteral("1600")).fontPointSize() < 10);
        QVERIFY(document->anchor(QStringLiteral("e3.q1")));
        QCOMPARE(document->paragraphOf(QStringLiteral("e3.q2")), 3);
    }

    void tablesFormulasAndVerse()
    {
        const auto document = render(m_groups, 4);
        const QStringList text = lines(*document);
        QCOMPARE(text.mid(0, 5), (QStringList{QStringLiteral("epsilon"), QStringLiteral("  Forms:"), QStringLiteral("    Head."),
                                               QStringLiteral("    \tOne\tTwo"), QStringLiteral("    A\tb\tc")}));
        QCOMPARE(document->paragraphs[3].tabs.size(), 2);
        QCOMPARE(text.value(5), QStringLiteral("  31⁄2 volts; H2O; 10−7; an L-shape; q."));
        QCOMPARE(text.mid(6), (QStringList{QStringLiteral("      First line,"), QStringLiteral("      second line.")}));
        QCOMPARE(formatOf(*document, QStringLiteral("2 volts")).verticalAlignment(), QTextCharFormat::AlignSubScript);
        QCOMPARE(formatOf(*document, QStringLiteral("−7")).verticalAlignment(), QTextCharFormat::AlignSuperScript);
        QVERIFY(formatOf(*document, QStringLiteral("q.")).fontOverline());
    }

    void crossReferencesLinkOrStayPlain()
    {
        const auto document = render(m_groups, 5);
        QCOMPARE(lines(*document).value(1), QStringLiteral("  See beta A I 1, nothing and prec.."));
        QCOMPARE(document->links.size(), size_t(2));
        const QString &text = document->paragraphs[size_t(document->links[0].paragraph)].text;
        QCOMPARE(text.mid(document->links[0].start, document->links[0].end - document->links[0].start), QStringLiteral("beta A I 1"));
        QCOMPARE(document->links[0].href, oedEntryLink(QStringLiteral("e1"), QStringLiteral("e1.3")));
        QCOMPARE(document->links[1].href, oedEntryLink(QStringLiteral("e4")));
        QCOMPARE(formatOf(*document, QStringLiteral("beta")).foreground().color(), m_style.link);
        QVERIFY(formatOf(*document, QStringLiteral("nothing")).foreground().color() != m_style.link);
        const EntryLink parsed = parseEntryLink(document->links[0].href);
        QVERIFY(parsed.oed);
        QCOMPARE(parsed.target, QStringLiteral("e1"));
        QCOMPARE(parsed.fragment, QStringLiteral("e1.3"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, parseEntryLink(QStringLiteral("cald:oed/e1#e2.3")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, parseEntryLink(QStringLiteral("cald:oed/x1")));
    }

    void fullTextWordsAreHighlighted()
    {
        EntryOptions options;
        options.highlightTerms = {QStringLiteral("delta"), QStringLiteral("anoth*")};
        const auto document = render(m_groups, 3, options);
        QStringList words;
        for (const auto &highlight : document->highlights) {
            words.append(document->paragraphs[size_t(highlight.paragraph)].text.mid(highlight.start, highlight.end - highlight.start));
        }
        QCOMPARE(words, (QStringList{QStringLiteral("delta"), QStringLiteral("delta"), QStringLiteral("Another")}));
    }

    // The OED2 backend: entries, labels and word-list rows by id.
    void backendBuildsAndNamesEntries()
    {
        auto index = std::shared_ptr<const SearchIndex>(SearchIndex::open(m_groups.index->path(), {}, false, IndexKind::Oed2));
        const Oed2Backend backend(m_groups.data, Oed2Data::open(m_groups.data), index);
        QCOMPARE(backend.kind(), DictionaryKind::Oed2);
        QCOMPARE(backend.name(), QStringLiteral("OED2"));
        QVERIFY(backend.capabilities().testFlag(DictionaryBackend::Capability::FullText));
        QVERIFY(!backend.capabilities().testFlag(DictionaryBackend::Capability::Thesaurus));
        QCOMPARE(backend.lookupCollection(), OedForms);
        QCOMPARE(backend.fullTextCollection(), OedText);
        QVERIFY(backend.hasEntry(QStringLiteral("e1")));
        QVERIFY(!backend.hasEntry(QStringLiteral("e99")));
        QVERIFY(!backend.hasEntry(QStringLiteral("e01")));
        QCOMPARE(backend.entryLabel(QStringLiteral("e1"), QStringLiteral("e1.3")), QStringLiteral("beta A.I.1"));
        QCOMPARE(backend.entryLabel(QStringLiteral("e0")), QStringLiteral("amper n.²"));
        QCOMPARE(backend.buildEntry(QStringLiteral("e3"), {}, m_style, {})->title, QStringLiteral("delta"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, backend.buildEntry(QStringLiteral("e99"), {}, m_style, {}));
        const qint64 row = backend.lexicon()->position(QStringLiteral("gamma"));
        QCOMPARE(backend.entryOfHeadwordRow(row), QStringLiteral("e2"));
        QCOMPARE(backend.identity(), m_groups.index->contentHash());
        QVERIFY(!backend.corpus());
    }

    void noTextIsDropped()
    {
        for (quint32 e = 0; e < m_groups.index->oedEntries().size(); ++e) {
            const QByteArray sgml = oed2EntrySgml(*m_groups.oed, m_groups.index->oedEntries()[e]);
            const QString source = oed2SourceText(sgml);
            const QString rendered = oed2RenderedText(*render(m_groups, e));
            qsizetype r = 0;
            for (QChar c : source) {
                if (c.isSpace()) {
                    continue;
                }
                r = rendered.indexOf(c, r);
                QVERIFY2(r >= 0, qPrintable(QStringLiteral("entry %1: %2").arg(e).arg(source)));
                ++r;
            }
        }
    }

    // Every entry of the supplied disc renders whole, with every tag styled
    // and every pronunciation symbol in the table.
    void suppliedDiscRendersWhole()
    {
        const QString disc = qEnvironmentVariable("CALD_TEST_OED");
        const QString path = qEnvironmentVariable("CALD_TEST_OED_INDEX");
        if (disc.isEmpty() || path.isEmpty() || !QFile::exists(path)) {
            QSKIP("Set CALD_TEST_OED to run full-disc tests");
        }
        const auto index = SearchIndex::open(path, {}, false, IndexKind::Oed2);
        const auto data = Oed2Data::open(disc);
        const QJsonObject report = checkOed2Rendering(*data, *index);
        QCOMPARE(report.value(u"entries").toInteger(), 291588);
        QCOMPARE(report.value(u"failed_entries").toInteger(), 0);
        QVERIFY(report.value(u"unknown_tags").toObject().isEmpty());
        QVERIFY(report.value(u"unmapped_phonetics").toObject().isEmpty());
        // The largest entry, opened at its last sense, starts there.
        quint32 largest = 0;
        for (quint32 e = 0; e < index->oedEntries().size(); ++e) {
            if (index->oedEntries()[e].length > index->oedEntries()[largest].length) {
                largest = e;
            }
        }
        QCOMPARE(oed2EntryLabel(*index, largest), QStringLiteral("set v.¹"));
        const OedEntryRecord &record = index->oedEntries()[largest];
        const QByteArray sgml = oed2EntrySgml(*data, record);
        const QString last = oed2SenseId(largest, record.senseCount);
        QElapsedTimer timer;
        timer.start();
        const auto first = buildOed2EntryDocument(sgml, *index, largest, m_style, {}, last, true);
        qInfo("first part of \"set\" at its last sense: %lld ms", qlonglong(timer.elapsed()));
        QCOMPARE(first->anchors.front().id, last);
    }

    // A long entry opened at its last sense: that sense and about a screen
    // beyond first, without building anything before it; the full build
    // holds the same paragraphs from there on.
    void firstPartStartsAtTheTargetSense()
    {
        QByteArray sgml = "<e><hg><hw>long</hw>, <ps>v.</ps></hg> <etym>An etymology.</etym>";
        for (int i = 1; i <= 400; ++i) {
            sgml += "<s4 num=" + QByteArray::number(i) + ">Sense " + QByteArray::number(i) + " of the long entry.</s4><qp>";
            for (int q = 0; q < 6; ++q) {
                sgml += "<q><qd>" + QByteArray::number(1500 + q) + "</qd> <a>Anon.</a> <w>Work</w> <lc>" + QByteArray::number(i)
                    + "</lc> <qt>A quotation of sense " + QByteArray::number(i) + " that runs on for a while with many words.</qt></q>";
            }
            sgml += "</qp>";
        }
        sgml += "</e>";
        QVERIFY(sgml.size() > 300 * 1024);
        const Disc disc = build(sgml, QStringLiteral("long"));
        const QString target = QStringLiteral("e0.200");
        const auto first = render(disc, 0, {}, target, true);
        QVERIFY(first->partial);
        QCOMPARE(first->anchors.front().id, target);
        QCOMPARE(first->paragraphOf(target), 0);
        QVERIFY(first->paragraphs.front().text.startsWith(u"200. Sense 200"));
        QVERIFY(first->paragraphs.size() < 100);
        const auto full = render(disc, 0);
        QVERIFY(!full->partial);
        const int at = full->paragraphOf(target);
        QVERIFY(at > 0);
        for (size_t i = 0; i < first->paragraphs.size(); ++i) {
            QCOMPARE(first->paragraphs[i].text, full->paragraphs[size_t(at) + i].text);
            QCOMPARE(first->paragraphs[i].indent, full->paragraphs[size_t(at) + i].indent);
        }
        // The last sense: everything to the end fits in the first part, which
        // still lacks what comes before the sense, so it stays partial.
        const auto last = render(disc, 0, {}, QStringLiteral("e0.400"), true);
        QVERIFY(last->partial);
        QCOMPARE(last->paragraphs.back().text, full->paragraphs.back().text);
        // Opened at its head: about a screen from the start, the same
        // paragraphs as the full build, partial until the rest is built.
        const auto head = render(disc, 0, {}, {}, true);
        QVERIFY(head->partial);
        QCOMPARE(head->anchors.front().id, QStringLiteral("e0"));
        QVERIFY(head->paragraphs.size() < 100);
        for (size_t i = 0; i < head->paragraphs.size(); ++i) {
            QCOMPARE(head->paragraphs[i].text, full->paragraphs[i].text);
        }
        QVERIFY(render(disc, 0, {}, QStringLiteral("e0"), true)->partial);
        // A build asked to stop gives up early, incomplete and marked
        // partial, so it is never taken for the entry.
        cald::EntryOptions stopping;
        int checks = 0;
        stopping.cancelled = [&checks] { return ++checks > 3; };
        const auto stopped = render(disc, 0, stopping);
        QVERIFY(stopped->partial);
        QVERIFY(stopped->paragraphs.size() < full->paragraphs.size() / 4);
        // A short entry is built whole.
        QVERIFY(!render(m_groups, 1, {}, QStringLiteral("e1.4"), true)->partial);
        QVERIFY(!render(m_groups, 1, {}, {}, true)->partial);
    }
};

QTEST_MAIN(Oed2EntryTest)
#include "tst_oed2entry.moc"
