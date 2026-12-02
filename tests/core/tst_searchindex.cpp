#include <QCryptographicHash>
#include <cstring>
#include <QDir>
#include <QElapsedTimer>
#include <QLockFile>
#include <QTemporaryDir>
#include <QTest>

#include "corpus.h"
#include "corpuserror.h"
#include "corpuslocation.h"
#include "searchindex.h"

using cald::SearchIndex;
using namespace cald::index;

namespace {

QByteArray fileHash(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return hash.result().toHex();
}

}

// Full-corpus index tests; skipped unless CALD_TEST_CORPUS names the corpus.
class SearchIndexTest : public QObject
{
    Q_OBJECT

    QString m_root;
    QTemporaryDir m_dir;
    QString m_index;

private Q_SLOTS:
    void initTestCase()
    {
        m_root = qEnvironmentVariable("CALD_TEST_CORPUS");
        if (m_root.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS to the original CALD3 folder to run full-corpus tests");
        }
        m_index = m_dir.filePath(QStringLiteral("index.cidx"));
        QElapsedTimer timer;
        timer.start();
        const QJsonObject counts = cald::buildIndex(m_root, m_index);
        qInfo("full build in %lld ms", qlonglong(timer.elapsed()));
        QVERIFY(!counts.isEmpty());
    }

    // The coverage figures in docs/search-index.md.
    void countsMatchTheSource()
    {
        const auto index = SearchIndex::open(m_index, {}, true);
        const QJsonObject counts = index->counts();
        const QList<std::pair<const char *, qint64>> expected{
            {"headwords", 41886},    {"entries", 36840},      {"anchors", 767433},     {"fs_records", 134229}, {"as_records", 201681},
            {"st_records", 80250},   {"fs_tokens", 68559},    {"as_tokens", 63375},    {"st_tokens", 1978},    {"fs_postings", 200804},
            {"as_postings", 2304874}, {"st_postings", 91638},
        };
        for (const auto &[name, value] : expected) {
            QCOMPARE(counts.value(QLatin1String(name)).toInteger(), value);
        }
        QCOMPARE(qint64(index->headwords().size()), 41886);
        QCOMPARE(qint64(index->entries().size()), 36840);
        QCOMPARE(qint64(index->anchors().size()), 767433);
        QCOMPARE(qint64(index->records(Dictionary).size()), 134229);
        QCOMPARE(index->tokenCount(Advanced), 63375u);
        QCOMPARE(index->metadataIdentity(), cald::metadataIdentity(cald::corpusRoot(m_root)));
        QCOMPARE(index->contentHash().size(), 64);
    }

    void structuresAreConsistent()
    {
        const auto index = SearchIndex::open(m_index);
        // Headword order is sorted by search key bytes.
        const auto order = index->headwordOrder();
        for (size_t i = 1; i < order.size(); ++i) {
            QVERIFY(index->bytes(index->headwords()[order[i - 1]].search) <= index->bytes(index->headwords()[order[i]].search));
        }
        // Anchors resolve to themselves and entries resolve to their own anchor.
        for (const EntryRecord &entry : index->entries()) {
            const quint32 anchor = index->findAnchor(index->bytes(entry.id));
            QVERIFY(anchor != NoEntry);
            QCOMPARE(&index->entries()[index->anchors()[anchor].entry], &entry);
        }
        // Postings of every collection decode inside their record ranges.
        for (SearchCollection collection : {Dictionary, Advanced, Smart}) {
            qint64 occurrences = 0;
            const quint32 records = quint32(index->records(collection).size());
            for (quint32 token = 0; token < index->tokenCount(collection); ++token) {
                index->forEachPosting(collection, token, [&](const cald::Posting &posting) {
                    ++occurrences;
                    QVERIFY(posting.record < records);
                    QVERIFY(std::is_sorted(posting.positions.begin(), posting.positions.end()));
                });
            }
            QCOMPARE(occurrences, index->counts().value(cald::searchCollectionName(collection) + QStringLiteral("_postings")).toInteger());
        }
    }

    void opensQuicklyAndResolvesEveryEntryPath()
    {
        QElapsedTimer timer;
        timer.start();
        const auto index = SearchIndex::open(m_index, cald::metadataIdentity(cald::corpusRoot(m_root)));
        const qint64 openMs = timer.elapsed();
        qInfo("open in %lld ms", qlonglong(openMs));
        QVERIFY2(openMs < 10, qPrintable(QStringLiteral("open took %1 ms").arg(openMs)));

        auto shared = std::shared_ptr<const SearchIndex>(SearchIndex::open(m_index));
        cald::Corpus corpus(m_root);
        corpus.setIndex(shared);
        timer.restart();
        for (const EntryRecord &entry : shared->entries()) {
            QCOMPARE(corpus.find(QStringLiteral("fs"), shared->string(entry.path)), qint64(entry.fileRow));
        }
        qInfo("resolved %zu entry paths in %lld ms", shared->entries().size(), qlonglong(timer.elapsed()));
        // Every collection: every stored path resolves to its own row.
        const QStringList &names = cald::Corpus::collectionNames();
        for (int c = 0; c < names.size(); ++c) {
            const qint64 files = shared->fileCount(c);
            QCOMPARE(files, corpus.collection(names.at(c)).fileCount());
            for (qint64 row = 0; row < files; row += qMax<qint64>(1, files / 2000)) {
                QCOMPARE(corpus.find(names.at(c), shared->filePath(c, row)), row);
            }
        }
        QCOMPARE(corpus.find(QStringLiteral("fs"), QStringLiteral("missing/file.xml")), -1);
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, corpus.find(QStringLiteral("fs"), QStringLiteral("../x")));
        QCOMPARE(corpus.read(QStringLiteral("thumb"), QStringLiteral("zip.jpg")).size(), 42069);
    }

    void cancelledBuildKeepsThePreviousIndex()
    {
        const QByteArray before = fileHash(m_index);
        std::atomic<bool> cancel = false;
        cald::IndexBuildOptions options;
        options.cancel = &cancel;
        options.progress = [&](const QString &stage, qint64, qint64) {
            if (stage == u"as tokens") {
                cancel = true;
            }
        };
        QVERIFY_THROWS_EXCEPTION(cald::IndexCancelled, cald::buildIndex(m_root, m_index, options));
        QCOMPARE(fileHash(m_index), before);
        const QStringList leftovers = QDir(m_dir.path()).entryList({QStringLiteral("*.building")}, QDir::Files);
        QVERIFY2(leftovers.isEmpty(), qPrintable(leftovers.join(u' ')));
        SearchIndex::open(m_index, {}, true); // still a complete, valid index
    }

    void concurrentBuildIsRefused()
    {
        QLockFile lock(m_index + QStringLiteral(".lock"));
        QVERIFY(lock.tryLock(0));
        QVERIFY_THROWS_EXCEPTION(cald::IndexBusy, cald::buildIndex(m_root, m_index));
    }

    void outputInsideCorpusIsRefused()
    {
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, cald::buildIndex(m_root, m_root + QStringLiteral("/cald3.data/index.cidx")));
        QVERIFY(!QFile::exists(m_root + QStringLiteral("/cald3.data/index.cidx")));
    }

    void damagedFilesAreRejected()
    {
        QFile original(m_index);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const QByteArray data = original.readAll();
        auto write = [&](const QString &name, const QByteArray &bytes) {
            const QString path = m_dir.filePath(name);
            QFile file(path);
            file.open(QIODevice::WriteOnly | QIODevice::Truncate);
            file.write(bytes);
            return path;
        };
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, SearchIndex::open(write(QStringLiteral("truncated.cidx"), data.left(data.size() - 1))));
        QByteArray flipped = data;
        flipped[flipped.size() / 2] = char(flipped[flipped.size() / 2] ^ 0xff);
        const QString flippedPath = write(QStringLiteral("flipped.cidx"), flipped);
        SearchIndex::open(flippedPath); // open does not checksum
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, SearchIndex::open(flippedPath, {}, true));
        QByteArray version = data;
        version[8] = char(FormatVersion + 1);
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, SearchIndex::open(write(QStringLiteral("version.cidx"), version)));
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, SearchIndex::open(m_index, QByteArray(64, '0')));
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, SearchIndex::open(m_dir.filePath(QStringLiteral("absent.cidx"))));
    }

    // Each dictionary opens only its own kind of index.
    void indexesOfTheOtherDictionaryAreRefused()
    {
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, SearchIndex::open(m_index, {}, false, IndexKind::Oed2));
        // A hand-built OED2 index with no sections: header only.
        Header header{};
        std::memcpy(header.magic, OedMagic, sizeof(OedMagic));
        header.version = OedFormatVersion;
        header.byteOrder = ByteOrderMark;
        header.fileSize = sizeof(Header);
        const QString path = m_dir.filePath(QStringLiteral("oed2.cidx"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(reinterpret_cast<const char *>(&header), sizeof(header));
        file.close();
        const auto oed = SearchIndex::open(path, {}, true, IndexKind::Oed2);
        QCOMPARE(oed->kind(), IndexKind::Oed2);
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, oed->oedEntries());
        QVERIFY_THROWS_EXCEPTION(cald::IndexError, SearchIndex::open(path));
        QCOMPARE(SearchIndex::open(m_index)->kind(), IndexKind::Cald3);
    }
};

QTEST_GUILESS_MAIN(SearchIndexTest)
#include "tst_searchindex.moc"
