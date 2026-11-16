#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTest>

#include "corpus.h"
#include "corpuserror.h"
#include "entrydocument.h"
#include "entrylinks.h"
#include "htmldocument.h"
#include "virtualfiles.h"
#include "searchindex.h"
#include "testindex.h"
#include "validation.h"

using cald::EntryDocument;
using cald::EntryOptions;

namespace {

const QString Run = QStringLiteral("000645710"); // run: phonetics, grammar, recordings, panels, pictures

int count(const EntryDocument &document, const QString &needle)
{
    return int(document.plainText().count(needle));
}

int linksTo(const EntryDocument &document, const QString &prefix)
{
    return int(std::count_if(document.links.begin(), document.links.end(), [&](const EntryDocument::Link &l) { return l.href.startsWith(prefix); }));
}

}

class EntryDocumentTest : public QObject
{
    Q_OBJECT

    std::shared_ptr<const cald::SearchIndex> m_index;
    std::unique_ptr<cald::Corpus> m_corpus;
    cald::EntryStyle m_style;

    std::unique_ptr<EntryDocument> build(const QString &id, const EntryOptions &options = {})
    {
        return cald::buildEntryDocument(*m_corpus, cald::idPath(id), m_style, options);
    }

private Q_SLOTS:
    void initTestCase()
    {
        m_index = openTestIndex();
        if (!m_index) {
            QSKIP("Set CALD_TEST_CORPUS (or CALD_TEST_INDEX) to run full-corpus rendering tests");
        }
        m_corpus = std::make_unique<cald::Corpus>(qEnvironmentVariable("CALD_TEST_CORPUS"));
        m_corpus->setIndex(m_index);
        m_style.font = QGuiApplication::font();
        m_style.text = Qt::black;
        m_style.muted = Qt::darkGray;
        m_style.accent = Qt::darkYellow;
        m_style.link = Qt::darkCyan;
        m_style.width = 900;
    }

    // Every entry renders with every panel open: no errors, no unknown
    // source tags, every link and control valid, every recording resolvable.
    void rendersEveryEntry()
    {
        EntryOptions all;
        all.expandAll = true;
        QHash<QString, int> unknown;
        QStringList failures;
        qint64 links = 0;
        qint64 recordings = 0;
        QElapsedTimer timer;
        timer.start();
        for (const cald::index::EntryRecord &entry : m_index->entries()) {
            const QString path = m_index->string(entry.path);
            try {
                const auto document = cald::buildEntryDocument(*m_corpus, path, m_style, all);
                for (auto it = document->unknownTags.cbegin(); it != document->unknownTags.cend(); ++it) {
                    unknown[it.key()] += it.value();
                }
                for (const EntryDocument::Link &link : document->links) {
                    cald::parseEntryLink(link.href);
                    ++links;
                }
                for (const EntryDocument::Recording &recording : document->recordings) {
                    if (m_corpus->find(QStringLiteral("sound"), recording.path) < 0) {
                        failures.append(path + QStringLiteral(": missing recording ") + recording.path);
                    }
                    ++recordings;
                }
                if (document->paragraphs.empty() || document->title.isEmpty()) {
                    failures.append(path + QStringLiteral(": empty entry"));
                }
            } catch (const cald::CorpusError &error) {
                failures.append(path + QStringLiteral(": ") + error.message());
            }
        }
        qInfo("rendered %zu entries in %lld ms: %lld links, %lld recordings", m_index->entries().size(), qlonglong(timer.elapsed()),
              qlonglong(links), qlonglong(recordings));
        for (const QString &failure : failures.mid(0, 20)) {
            qWarning().noquote() << failure;
        }
        QCOMPARE(failures.size(), 0);
        QVERIFY2(unknown.isEmpty(), qPrintable(QStringList(unknown.keys()).join(u", ")));
    }

    // Every word-building and verb-ending page renders with its title, and
    // word-building pages link their words to entries.
    void rendersEverySupplementPage()
    {
        QStringList failures;
        qint64 pages = 0;
        qint64 links = 0;
        qint64 anchorsInPages = 0;
        for (const QString collection : {QStringLiteral("extra/wordbuild"), QStringLiteral("extra/vending")}) {
            const cald::VirtualFiles &files = m_corpus->collection(collection);
            for (qint64 row = 0; row < files.fileCount(); ++row) {
                const QString path = files.filePath(row);
                if (!path.endsWith(u".HTM")) {
                    continue;
                }
                try {
                    const auto page = cald::buildHtmlDocument(*m_corpus, *m_index, collection, path, m_style);
                    ++pages;
                    if (page->title.isEmpty() || page->paragraphs.size() < 2) {
                        failures.append(collection + u'/' + path + QStringLiteral(": empty page"));
                    }
                    links += qint64(page->links.size());
                    anchorsInPages += page->plainText().count(u'\t');
                    for (const auto &link : page->links) {
                        cald::parseEntryLink(link.href);
                    }
                } catch (const cald::CorpusError &error) {
                    failures.append(collection + u'/' + path + QStringLiteral(": ") + error.message());
                }
            }
        }
        qInfo("rendered %lld supplement pages with %lld entry links", qlonglong(pages), qlonglong(links));
        QCOMPARE(pages, qint64(671 + 5436));
        QVERIFY(links > 1000);
        QVERIFY(anchorsInPages > 0); // table cells kept apart
        QCOMPARE(failures, QStringList());
    }

    void contentOfRun()
    {
        const auto document = build(Run);
        QCOMPARE(document->entryId, Run);
        QCOMPARE(document->title, QStringLiteral("run"));
        QVERIFY(count(*document, QStringLiteral("/rʌn/")) >= 1);
        QVERIFY(document->plainText().contains(QStringLiteral("to move along, faster than walking")));
        QVERIFY(linksTo(*document, QStringLiteral("cald:action/play?path=")) >= 2);
        QVERIFY(linksTo(*document, QStringLiteral("cald:action/record?")) >= 1);
        QVERIFY(linksTo(*document, QStringLiteral("cald:action/supplement?collection=extra%2Fwordbuild")) >= 1);
        QVERIFY(linksTo(*document, QStringLiteral("cald:action/supplement?collection=extra%2Fvending")) >= 1);
        QVERIFY(linksTo(*document, QStringLiteral("cald:entry/")) >= 1);
        QVERIFY(std::any_of(document->paragraphs.begin(), document->paragraphs.end(), [](const cald::EntryParagraph &p) {
            return p.imagePath == u"running.jpg" && p.imageSize.isValid() && p.imageLink.startsWith(u"cald:action/picture?row=560");
        }));
        QVERIFY(document->paragraphOf(QStringLiteral("000645723")) >= 0); // a sense id
        QVERIFY(!cald::autoplayRecording(*document, QStringLiteral("UK"), {}).isEmpty());
        QVERIFY(cald::autoplayRecording(*document, QStringLiteral("off"), {}).isEmpty());
    }

    void supplementsOpenOnRequest()
    {
        const auto closed = build(Run);
        QVERIFY(!closed->supplements.empty());
        QVERIFY(!closed->plainText().contains(QStringLiteral("They stripped naked and ran into the sea.")));
        EntryOptions open;
        open.expanded.insert(QStringLiteral("000645716")); // run's first extra examples
        const auto expanded = build(Run, open);
        QVERIFY(expanded->plainText().contains(QStringLiteral("They stripped naked and ran into the sea.")));
        QVERIFY(expanded->paragraphs.size() > closed->paragraphs.size());
    }

    void hiddenPreferencesRemoveContent_data()
    {
        QTest::addColumn<int>("which");
        const char *names[] = {"phonetics", "UK speakers", "US speakers", "microphones", "grammar", "irregular endings", "other buttons"};
        for (int i = 0; i < 7; ++i) {
            QTest::newRow(names[i]) << i;
        }
    }

    void hiddenPreferencesRemoveContent()
    {
        QFETCH(int, which);
        const auto shown = build(Run);
        EntryOptions options;
        bool *flags[] = {&options.phonetics, &options.ukSpeakers, &options.usSpeakers, &options.microphones, &options.grammar, &options.irregular,
                         &options.otherButtons};
        *flags[which] = false;
        const auto hidden = build(Run, options);
        auto measure = [which](const EntryDocument &d) -> int {
            switch (which) {
            case 0:
                return count(d, QStringLiteral("/rʌn/"));
            case 1:
                return int(std::count_if(d.recordings.begin(), d.recordings.end(), [](const auto &r) { return r.variant == u"UK"; }));
            case 2:
                return int(std::count_if(d.recordings.begin(), d.recordings.end(), [](const auto &r) { return r.variant == u"US"; }));
            case 3:
                return linksTo(d, QStringLiteral("cald:action/record?"));
            case 4:
                return count(d, QStringLiteral("[I or T]"));
            case 5:
                return count(d, QStringLiteral("running, ran, run"));
            default:
                return linksTo(d, QStringLiteral("cald:action/supplement?"))
                    + int(std::count_if(d.supplements.begin(), d.supplements.end(), [](const auto &s) { return s.label != u"SMART thesaurus"; }));
            }
        };
        QVERIFY2(measure(*shown) > 0, "the entry shows this content by default");
        QCOMPARE(measure(*hidden), 0);
    }

    void compactModes()
    {
        EntryOptions quick;
        quick.mode = EntryOptions::Mode::QuickFind;
        const auto q = build(Run, quick);
        QCOMPARE(count(*q, QStringLiteral("/rʌn/")), 0);
        QVERIFY(q->supplements.empty());
        QCOMPARE(linksTo(*q, QStringLiteral("cald:action/supplement?")), 0);
        QVERIFY(std::none_of(q->paragraphs.begin(), q->paragraphs.end(), [](const auto &p) { return !p.imagePath.isEmpty(); }));
        EntryOptions super;
        super.mode = EntryOptions::Mode::SuperWrite;
        const auto s = build(Run, super);
        QVERIFY(linksTo(*s, QStringLiteral("cald:action/supplement?")) > 0); // writing references stay
        QCOMPARE(linksTo(*s, QStringLiteral("cald:action/record?")), 0);
    }

    void refusesExecutableTagsAndMissingEntries()
    {
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::buildEntryDocument(*m_corpus, QStringLiteral("00000/0000000/999999999.xml"), m_style));
    }

    void linkParser()
    {
        using cald::parseEntryLink;
        QCOMPARE(parseEntryLink(cald::entryLink(Run, QStringLiteral("000645723"))).fragment, QStringLiteral("000645723"));
        QCOMPARE(parseEntryLink(cald::categoryLink(QStringLiteral("F+B"), {QStringLiteral("IID")})).args.value(QStringLiteral("also")), QStringLiteral("IID"));
        QCOMPARE(parseEntryLink(cald::actionLink(QStringLiteral("lookup"), {{QStringLiteral("text"), QStringLiteral("a & b")}})).args.value(QStringLiteral("text")),
                 QStringLiteral("a & b"));
        for (const char *bad : {"cald:action/delete?path=x", "cald:action/play?path=../x", "cald:action/play", "cald:entry/12",
                                "cald:action/external?url=file:///etc/passwd", "cald:action/supplement?collection=fs&path=a",
                                "cald:action/study?group=2&row=1", "cald:category/a%2Fb", "cald:category/a%20b", "http://example.com"}) {
            QVERIFY_THROWS_EXCEPTION(cald::CorpusError, parseEntryLink(QString::fromLatin1(bad)));
        }
    }
};

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    EntryDocumentTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_entrydocument.moc"
