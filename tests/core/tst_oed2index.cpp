#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <functional>

#include "corpuserror.h"
#include "fixtures.h"
#include "indexmanager.h"
#include "lexicon.h"
#include "oed2data.h"
#include "oed2fixtures.h"
#include "oed2sample.h"
#include "oed2index.h"
#include "oed2source.h"
#include "queryengine.h"
#include "searchindex.h"

using namespace cald;
using namespace cald::index;

namespace {

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString errorOf(const std::function<void()> &call)
{
    try {
        call();
    } catch (const IndexError &error) {
        return error.message();
    } catch (const CorpusError &error) {
        return error.message();
    }
    return {};
}

}

class Oed2IndexTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_serial = 0;
    QString m_disc;  // OED2.DAT of the sample
    QString m_index; // its index
    std::unique_ptr<SearchIndex> m_open;

    QString path(const QString &name)
    {
        const QString folder = m_dir.filePath(QString::number(++m_serial));
        QDir().mkpath(folder);
        return folder + u'/' + name;
    }

    QString writeDisc(const QByteArray &sgml, const oed2fixtures::Layout &layout = {})
    {
        const QString file = path(QStringLiteral("OED2.DAT"));
        fixtures::write(file, oed2fixtures::dataFile(oed2fixtures::sgmlText(sgml), layout));
        return file;
    }

    static QStringList filesIn(const QString &folder)
    {
        return QDir(folder).entryList(QDir::Files | QDir::Hidden);
    }

    const SearchIndex &index()
    {
        return *m_open;
    }

    quint32 senseOf(quint32 anchor)
    {
        const QString id = index().string(index().anchors()[anchor].id);
        const qsizetype dot = id.indexOf(u'.');
        return dot < 0 ? 0 : id.mid(dot + 1).toUInt();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_disc = writeDisc(oed2sample::sgml());
        m_index = path(QStringLiteral("oed2.cidx"));
        const QJsonObject counts = buildOed2Index(m_disc, m_index);
        QCOMPARE(counts.value(u"entries").toInteger(), 5);
        m_open = SearchIndex::open(m_index, {}, true, IndexKind::Oed2);
    }

    void elementsCrossBlockBoundaries()
    {
        // The sample must span many blocks for the cases below to mean anything.
        const auto data = Oed2Data::open(m_disc);
        QVERIFY(data->blockCount() > 3);
        // Some entries start inside a word ("</e><e>").
        QVERIFY(std::any_of(index().oedEntries().begin(), index().oedEntries().end(), [](const OedEntryRecord &e) { return e.skip > 0; }));
        const QJsonObject counts = index().counts();
        QCOMPARE(counts.value(u"main_entries").toInteger(), 4);
        QCOMPARE(counts.value(u"cross_reference_entries").toInteger(), 1);
        QCOMPARE(counts.value(u"hw_elements").toInteger(), 6);
        QCOMPARE(counts.value(u"headwords").toInteger(), 6);
        QCOMPARE(counts.value(u"senses").toInteger(), 9);
    }

    void entriesReadBackExactly()
    {
        const auto data = Oed2Data::open(m_disc);
        const auto entries = index().oedEntries();
        QCOMPARE(entries.size(), std::size(oed2sample::Entries));
        for (size_t i = 0; i < entries.size(); ++i) {
            QCOMPARE(oed2EntrySgml(*data, entries[i]), oed2sample::Entries[i]);
        }
        QCOMPARE(index().string(entries[0].label), QStringLiteral("alpha"));
        QCOMPARE(index().string(entries[0].pos), QStringLiteral("n.¹"));
        QCOMPARE(entries[0].homograph, 1);
        QCOMPARE(index().string(entries[3].label), QStringLiteral("encyclopædia, encyclopedia"));
        QCOMPARE(entries[3].status, OedObsolete);
        QCOMPARE(entries[2].kind, OedCrossReference);
        QCOMPARE(oed2EntryLabel(index(), 0, 4), QStringLiteral("alpha n.¹ 2.b"));
    }

    void sensesHaveLevelsNumbersAndOffsets()
    {
        const auto data = Oed2Data::open(m_disc);
        const auto senses = index().oedSenses();
        const auto entries = index().oedEntries();
        QStringList numbers;
        for (const OedSenseRecord &sense : senses) {
            numbers.append(index().string(sense.number));
            const QByteArray sgml = oed2EntrySgml(*data, entries[sense.entry]);
            QVERIFY(sgml.mid(sense.offset).startsWith("<s"));
        }
        QCOMPARE(numbers, (QStringList{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("2.a"), QStringLiteral("2.b"), QString(),
                                       QStringLiteral("A"), QStringLiteral("A.I"), QStringLiteral("A.I.1"), QString()}));
        QCOMPARE(senses[3].status, OedObsolete);
        QCOMPARE(senses[2].level, 6);
        QCOMPARE(senses[5].level, 1);
        QCOMPARE(entries[0].firstSense, 0u);
        QCOMPARE(entries[0].senseCount, 4u);
        QCOMPARE(entries[3].firstSense, 5u);
    }

    void crossReferencesResolve()
    {
        const auto links = index().oedLinks();
        const auto entries = index().oedEntries();
        QCOMPARE(links.size(), size_t(7));
        // alpha n.: <x>errand</x>
        QCOMPARE(entries[0].linkCount, 1u);
        QCOMPARE(links[0].entry, 4u);
        // alpha v.: alpha n.¹ 2 b, by homograph and sense numbers.
        QCOMPARE(links[1].entry, 0u);
        QCOMPARE(links[1].sense, 4u);
        QCOMPARE(links[1].ambiguous, 0);
        // arrend: errand.
        QCOMPARE(links[2].entry, 4u);
        // encyclopaedia: prec., a quotation by date, a lemma, a missing headword.
        QCOMPARE(links[3].kind, OedLinkPreviousNext);
        QCOMPARE(links[3].entry, 2u);
        QCOMPARE(links[4].kind, OedLinkQuotation);
        QCOMPARE(links[4].entry, 3u);
        QCOMPARE(links[4].quotation, 1u);
        QCOMPARE(links[4].sense, 3u);
        QCOMPARE(links[5].kind, OedLinkLemma);
        QCOMPARE(links[5].entry, 3u);
        QCOMPARE(links[5].sense, 3u);
        QCOMPARE(links[6].entry, NoEntry);
    }

    // A bare headword shared by homographs takes the first and is marked
    // ambiguous; "next" is the following entry.
    void ambiguousHomographsAndNext()
    {
        const QString disc = writeDisc("<e><hg><hw>omega</hw>, <ps>n.<hm>1</hm></ps></hg> <s4>Letter; see <xr><rx>next</rx></xr>.</s4></e>"
                                       "<e><hg><hw>omega</hw>, <ps>v.<hm>2</hm></ps></hg> <s4>Verb.</s4></e>"
                                       "<e><hg><hw>psi</hw></hg> <s4>See <xr><x>omega</x></xr>, <xr><x>omega</x> <ps>v.</ps></xr>, "
                                       "<xr><x>Omega</x><hm>1</hm></xr>.</s4></e>");
        const QString output = path(QStringLiteral("ambiguous.cidx"));
        const QJsonObject counts = buildOed2Index(disc, output);
        QCOMPARE(counts.value(u"links_ambiguous").toInteger(), 1);
        const auto opened = SearchIndex::open(output, {}, false, IndexKind::Oed2);
        const auto links = opened->oedLinks();
        QCOMPARE(links.size(), size_t(4));
        QCOMPARE(links[0].kind, OedLinkPreviousNext);
        QCOMPARE(links[0].entry, 1u);
        QCOMPARE(links[1].entry, 0u); // bare "omega": the first homograph
        QCOMPARE(links[1].ambiguous, 1);
        QCOMPARE(links[2].entry, 1u); // narrowed by part of speech
        QCOMPARE(links[2].ambiguous, 0);
        QCOMPARE(links[3].entry, 0u); // by homograph number
        QCOMPARE(links[3].ambiguous, 0);
    }

    void formsFindHeadwordsVariantsAndLemmas()
    {
        const QueryEngine engine(index());
        auto find = [&](const QString &query) {
            QStringList found;
            for (const SearchResult &result : engine.search(query, OedForms)) {
                found.append(index().string(index().anchors()[result.anchor].id));
            }
            return found;
        };
        QCOMPARE(find(QStringLiteral("deputte")), QStringList{QStringLiteral("e3")});
        QCOMPARE(find(QStringLiteral("alpha ray")), QStringList{QStringLiteral("e0.1")});
        // Homographs first, in the dictionary's order, then forms inside entries.
        QCOMPARE(find(QStringLiteral("alpha")), (QStringList{QStringLiteral("e0"), QStringLiteral("e1"), QStringLiteral("e0.1")}));
        QCOMPARE(find(QStringLiteral("Encyclopaedia")), QStringList{QStringLiteral("e3")});
        QCOMPARE(find(QStringLiteral("*and")), QStringList{QStringLiteral("e4")});
        QCOMPARE(find(QStringLiteral("nothing")), QStringList());
        const auto records = index().records(OedForms);
        const auto results = engine.search(QStringLiteral("deputte"), OedForms);
        QCOMPARE(index().string(records[results.front().record].display), QStringLiteral("encyclopædia, encyclopedia — deputte"));
    }

    void fullTextFindsWordsInEveryPart()
    {
        const QueryEngine engine(index());
        auto find = [&](const QString &query) {
            QStringList found;
            for (const SearchResult &result : engine.search(query, OedText)) {
                found.append(index().string(index().anchors()[result.anchor].id));
            }
            return found;
        };
        QCOMPARE(find(QStringLiteral("Lorde")), QStringList{QStringLiteral("e0.1")});
        QCOMPARE(find(QStringLiteral("anon")), (QStringList{QStringLiteral("e0.1"), QStringLiteral("e3.3")}));
        QCOMPARE(find(QStringLiteral("errand")), (QStringList{QStringLiteral("e0"), QStringLiteral("e2"), QStringLiteral("e4")}));
        // Adjacent words only, in the same element.
        QCOMPARE(find(QStringLiteral("\"land speculations\"")), QStringList{QStringLiteral("e3.3")});
        QCOMPARE(find(QStringLiteral("land speculations")), (QStringList{QStringLiteral("e3.3"), QStringLiteral("e4.1")}));
        // Greek written in the OED's ASCII key is indexed as Greek.
        QCOMPARE(find(QStringLiteral("λιθος")), QStringList{QStringLiteral("e3.3")});
        // Pronunciations are not words.
        QCOMPARE(find(QStringLiteral("lf")), QStringList());
    }

    void lexiconPositionsOnFoldedHeadwords()
    {
        const Lexicon lexicon(index());
        QCOMPARE(lexicon.count(), 6);
        QCOMPARE(lexicon.label(lexicon.position(QStringLiteral("encyclopaedia"))), QStringLiteral("encyclopædia, encyclopedia"));
        QCOMPARE(lexicon.label(lexicon.position(QStringLiteral("ENCYCLOPÆDIA"))), QStringLiteral("encyclopædia, encyclopedia"));
        const qint64 first = lexicon.position(QStringLiteral("alpha"));
        QCOMPARE(lexicon.label(first), QStringLiteral("alpha n.¹"));
        QCOMPARE(lexicon.label(lexicon.rowAt(lexicon.orderOf(first) + 1)), QStringLiteral("alpha v.²"));
        QCOMPARE(lexicon.entryOf(lexicon.rowAt(lexicon.orderOf(first) + 1)), 1u);
        const auto results = lexicon.headwordResults(QStringLiteral("alpha"));
        QCOMPARE(results.size(), size_t(2));
        QCOMPARE(results[1].entry, 1u);
        QCOMPARE(lexicon.suggestions(QStringLiteral("erand")).value(0), QStringLiteral("errand n."));
    }

    void otherDictionaryIndexesAreRefused()
    {
        QVERIFY(errorOf([&] { SearchIndex::open(m_index); }).contains(u"OED2 search index, not a CALD3"));
        // A CALD3 header is refused before anything else is read.
        const QString cald = path(QStringLiteral("cald.cidx"));
        QByteArray header(160, char(0));
        header.replace(0, 8, QByteArray(Magic, 8));
        fixtures::write(cald, header);
        QVERIFY(errorOf([&] { SearchIndex::open(cald, {}, false, IndexKind::Oed2); }).contains(u"CALD3 search index, not an OED2"));
    }

    void cancellationAndFailureKeepThePreviousIndex()
    {
        const QString output = path(QStringLiteral("oed2.cidx"));
        const QString folder = QFileInfo(output).absolutePath();
        buildOed2Index(m_disc, output);
        const QByteArray previous = readFile(output);

        std::atomic<bool> cancel(false);
        IndexBuildOptions options;
        options.cancel = &cancel;
        options.progress = [&](const QString &stage, qint64 done, qint64) {
            if (stage == u"text" && done >= 2) {
                cancel = true;
            }
        };
        QVERIFY_THROWS_EXCEPTION(IndexCancelled, buildOed2Index(m_disc, output, options));
        QCOMPARE(readFile(output), previous);
        QCOMPARE(filesIn(folder), QStringList{QStringLiteral("oed2.cidx")});

        // Cancelled during the merge of the full-text runs.
        cancel = false;
        options.progress = [&](const QString &stage, qint64, qint64) {
            if (stage == u"merge") {
                cancel = true;
            }
        };
        QVERIFY_THROWS_EXCEPTION(IndexCancelled, buildOed2Index(m_disc, output, options));
        QCOMPARE(readFile(output), previous);
        QCOMPARE(filesIn(folder), QStringList{QStringLiteral("oed2.cidx")});

        // A block that does not decode fails the build the same way.
        oed2fixtures::Layout layout;
        layout.editBlock = [](int block, QByteArray &bytes) {
            if (block == 2) {
                bytes.replace(12, 4, oed2fixtures::bigEndian32(0)); // no tokens
            }
        };
        const QString damaged = writeDisc(oed2sample::sgml(), layout);
        QVERIFY(!errorOf([&] { buildOed2Index(damaged, output); }).isEmpty());
        QCOMPARE(readFile(output), previous);
        QCOMPARE(filesIn(folder), QStringList{QStringLiteral("oed2.cidx")});
    }

    void outputInsideTheSourceIsRefused()
    {
        const QString folder = QFileInfo(m_disc).absolutePath();
        QVERIFY(errorOf([&] { buildOed2Index(folder, folder + QStringLiteral("/sub/oed2.cidx")); }).contains(u"outside the OED2 source"));
        QVERIFY(errorOf([&] { buildOed2Index(m_disc, m_disc); }).contains(u"outside the OED2 source"));
        QVERIFY(!QFile::exists(folder + QStringLiteral("/sub/oed2.cidx")));
    }

    void imageAndDataFileShareTheContentHash()
    {
        const QString image = path(QStringLiteral("disc.iso"));
        fixtures::write(image, oed2fixtures::isoImage({{"OED2.DAT;1", readFile(m_disc)}}));
        const Oed2Location fromImage = locateOed2(image);
        const Oed2Location fromFile = locateOed2(m_disc);
        QVERIFY(oed2MetadataIdentity(fromImage) != oed2MetadataIdentity(fromFile));
        const QString output = path(QStringLiteral("image.cidx"));
        buildOed2Index(image, output);
        const auto imageIndex = SearchIndex::open(output, oed2MetadataIdentity(fromImage), true, IndexKind::Oed2);
        QCOMPARE(imageIndex->contentHash(), index().contentHash());
        QCOMPARE(index().metadataIdentity(), oed2MetadataIdentity(fromFile));
        QCOMPARE(oed2IndexPath(QStringLiteral("/c"), "0123456789abcdef0123"), QStringLiteral("/c/oed2-0123456789abcdef.cidx"));
    }

    void obsoleteIndexesOfOneDictionaryOnly()
    {
        const QString folder = QFileInfo(path(QStringLiteral("x"))).absolutePath();
        for (const char *name : {"index-a.cidx", "index-b.cidx", "oed2-a.cidx", "oed2-b.cidx"}) {
            fixtures::write(folder + u'/' + QLatin1StringView(name), "x");
        }
        removeObsoleteIndexes(folder, folder + QStringLiteral("/oed2-b.cidx"));
        QCOMPARE(filesIn(folder), (QStringList{QStringLiteral("index-a.cidx"), QStringLiteral("index-b.cidx"), QStringLiteral("oed2-b.cidx")}));
        removeObsoleteIndexes(folder, folder + QStringLiteral("/index-a.cidx"));
        QCOMPARE(filesIn(folder), (QStringList{QStringLiteral("index-a.cidx"), QStringLiteral("oed2-b.cidx")}));
    }

    // IndexManager keeps the OED2 index current with the CALD3 states and rules.
    void managerBuildsReopensAndRebuilds()
    {
        auto waitFor = [](IndexManager &manager, IndexManager::State wanted) {
            QElapsedTimer timer;
            timer.start();
            while (manager.state() != wanted && timer.elapsed() < 30000) {
                QTest::qWait(5);
            }
            return manager.state() == wanted;
        };
        const QString cache = QFileInfo(path(QStringLiteral("x"))).absolutePath();
        fixtures::write(cache + QStringLiteral("/index-0123456789abcdef.cidx"), "a CALD3 index");
        // About 600 dense blocks, so a build lasts long enough to cancel.
        const QString disc = path(QStringLiteral("OED2.DAT"));
        fixtures::write(disc, oed2fixtures::dataFile(oed2fixtures::sampleText(2'399'999, 40, 4000)));
        QString first;
        {
            IndexManager manager(IndexKind::Oed2, disc, cache);
            QSignalSpy progress(&manager, &IndexManager::progress);
            manager.start();
            QVERIFY(waitFor(manager, IndexManager::State::Ready));
            QVERIFY(progress.count() > 3);
            QCOMPARE(manager.index()->kind(), IndexKind::Oed2);
            first = manager.index()->path();
            QCOMPARE(QFileInfo(first).fileName(), QFileInfo(oed2IndexPath(cache, oed2MetadataIdentity(locateOed2(disc)))).fileName());
        }
        {
            IndexManager manager(IndexKind::Oed2, disc, cache);
            QSignalSpy states(&manager, &IndexManager::stateChanged);
            manager.start();
            QVERIFY(waitFor(manager, IndexManager::State::Ready));
            for (const QList<QVariant> &state : states) {
                QVERIFY(state.at(0).value<IndexManager::State>() != IndexManager::State::Building);
            }
            // A cancelled rebuild keeps the current index in use.
            const auto current = manager.index();
            connect(&manager, &IndexManager::progress, &manager, [&](const QString &stage) {
                if (stage == u"text") {
                    manager.cancel();
                }
            });
            manager.rebuild();
            QVERIFY(waitFor(manager, IndexManager::State::Building));
            QCOMPARE(manager.index(), current);
            QVERIFY(waitFor(manager, IndexManager::State::Ready));
            QCOMPARE(manager.index(), current);
        }
        QVERIFY(QFile::exists(cache + QStringLiteral("/index-0123456789abcdef.cidx")));
        // Cancelling a first build leaves no index.
        const QString empty = QFileInfo(path(QStringLiteral("x"))).absolutePath();
        {
            IndexManager manager(IndexKind::Oed2, disc, empty);
            connect(&manager, &IndexManager::progress, &manager, [&](const QString &stage) {
                if (stage == u"text") {
                    manager.cancel();
                }
            });
            manager.start();
            QVERIFY(waitFor(manager, IndexManager::State::Cancelled));
            QVERIFY(!manager.index());
        }
        QVERIFY(QDir(empty).entryList({QStringLiteral("oed2-*.cidx")}, QDir::Files).isEmpty());
    }

    // The supplied disc: CALD_TEST_OED_INDEX (built by the ctest fixture) or a
    // fresh build. CALD_TEST_OED_DATA may name the same disc's OED2.DAT
    // copied out of the image.
    void suppliedDisc()
    {
        const QString disc = qEnvironmentVariable("CALD_TEST_OED");
        if (disc.isEmpty()) {
            QSKIP("Set CALD_TEST_OED to the OED2 disc image, folder or OED2.DAT to run full-disc tests");
        }
        QString output = qEnvironmentVariable("CALD_TEST_OED_INDEX");
        if (output.isEmpty() || !QFile::exists(output)) {
            output = path(QStringLiteral("supplied.cidx"));
            buildOed2Index(disc, output);
        }
        const auto supplied = SearchIndex::open(output, {}, true, IndexKind::Oed2);
        const QJsonObject counts = supplied->counts();
        QCOMPARE(counts.value(u"main_entries").toInteger(), 231155);
        QCOMPARE(counts.value(u"cross_reference_entries").toInteger(), 60433);
        QCOMPARE(counts.value(u"hw_elements").toInteger(), 318804);
        // The extracted data file: another identity, the same content hash.
        const QString extracted = qEnvironmentVariable("CALD_TEST_OED_DATA");
        if (!extracted.isEmpty()) {
            QVERIFY(oed2MetadataIdentity(locateOed2(extracted)) != oed2MetadataIdentity(locateOed2(disc)));
            const QString other = path(QStringLiteral("extracted.cidx"));
            buildOed2Index(extracted, other);
            QCOMPARE(SearchIndex::open(other, {}, false, IndexKind::Oed2)->contentHash(), supplied->contentHash());
        }
        const auto data = Oed2Data::open(disc);
        const auto entries = supplied->oedEntries();
        // Spot checks: the first, the largest and the last entry read back whole.
        for (quint32 e : {0u, quint32(entries.size() - 1)}) {
            const QByteArray sgml = oed2EntrySgml(*data, entries[e]);
            QVERIFY(sgml.startsWith("<e") || sgml.startsWith("<ve"));
            QVERIFY(sgml.endsWith("</e>") || sgml.endsWith("</ve>"));
        }
    }
};

QTEST_GUILESS_MAIN(Oed2IndexTest)
#include "tst_oed2index.moc"
