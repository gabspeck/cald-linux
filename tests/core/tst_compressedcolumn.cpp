#include <QTemporaryDir>
#include <QTest>

#include "compressedcolumn.h"
#include "corpuserror.h"
#include "fixtures.h"

using cald::CompressedColumn;
using cald::CorpusError;

class CompressedColumnTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_serial = 0;

    QString path()
    {
        return m_dir.filePath(QStringLiteral("c%1.tda").arg(++m_serial));
    }

    static QList<QByteArray> sampleBlocks()
    {
        return {QByteArray(70000, 'a') + "first", QByteArray("second block"), QByteArray(1000, 'z')};
    }

    // Writes an archive whose catalog lists (uncompressed, compressed) lengths
    // as given, for malformed cases.
    QString writeRaw(const QByteArray &archive, const QList<std::pair<quint32, quint32>> &catalog)
    {
        const QString file = path();
        QByteArray tdz;
        for (const auto &[length, compressed] : catalog) {
            tdz += fixtures::littleEndian(length, 4) + fixtures::littleEndian(compressed, 4);
        }
        fixtures::write(file, archive);
        fixtures::write(file + QStringLiteral(".tdz"), tdz);
        return file;
    }

private Q_SLOTS:
    void readsAcrossBlocks()
    {
        const QString file = path();
        const QList<QByteArray> blocks = sampleBlocks();
        fixtures::writeCompressedColumn(file, blocks);
        const QByteArray all = blocks.join();
        CompressedColumn column(file, file + QStringLiteral(".tdz"));
        QCOMPARE(column.size(), all.size());
        QCOMPARE(column.blockCount(), 3);
        QCOMPARE(column.read(0, column.size()), all);
        QCOMPARE(column.read(69995, 70011), all.mid(69995, 16)); // spans blocks 0 and 1
        QCOMPARE(column.read(70005, 70010), QByteArray("secon")); // inside block 1
        QCOMPARE(column.read(column.size(), column.size()), QByteArray(""));
        QCOMPARE(column.read(column.size() - 1, column.size()), QByteArray("z"));
        // Cached and uncached reads agree.
        cald::BlockCache::clearThread();
        QCOMPARE(column.read(10, 20), all.mid(10, 10));
        cald::BlockCache::setThreadBudget(0);
        QCOMPARE(column.read(69990, 70020), all.mid(69990, 30));
        cald::BlockCache::setThreadBudget(4 * 1024 * 1024);
    }

    void invalidRanges()
    {
        const QString file = path();
        fixtures::writeCompressedColumn(file, sampleBlocks());
        CompressedColumn column(file, file + QStringLiteral(".tdz"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, column.read(-1, 3));
        QVERIFY_THROWS_EXCEPTION(CorpusError, column.read(5, 4));
        QVERIFY_THROWS_EXCEPTION(CorpusError, column.read(0, column.size() + 1));
        QVERIFY_THROWS_EXCEPTION(CorpusError, column.block(3));
    }

    void catalogNotMultipleOfEight()
    {
        const QString file = path();
        fixtures::write(file, fixtures::deflate("abc"));
        fixtures::write(file + QStringLiteral(".tdz"), "1234567");
        QVERIFY_THROWS_EXCEPTION(CorpusError, CompressedColumn(file, file + QStringLiteral(".tdz")));
    }

    void truncatedArchive()
    {
        const QByteArray compressed = fixtures::deflate("hello world");
        const QString file = writeRaw(compressed.left(compressed.size() - 2), {{11, quint32(compressed.size())}});
        QVERIFY_THROWS_EXCEPTION(CorpusError, CompressedColumn(file, file + QStringLiteral(".tdz")));
    }

    void overlongArchive()
    {
        const QByteArray compressed = fixtures::deflate("hello world");
        const QString file = writeRaw(compressed + "extra", {{11, quint32(compressed.size())}});
        QVERIFY_THROWS_EXCEPTION(CorpusError, CompressedColumn(file, file + QStringLiteral(".tdz")));
    }

    void trailingCompressedData()
    {
        // The catalog's compressed length includes bytes after the zlib stream end.
        const QByteArray compressed = fixtures::deflate("hello world") + "junk";
        const QString file = writeRaw(compressed, {{11, quint32(compressed.size())}});
        CompressedColumn column(file, file + QStringLiteral(".tdz"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, column.read(0, 11));
    }

    void misSizedBlocks_data()
    {
        QTest::addColumn<quint32>("declared");
        QTest::newRow("declared longer than the stream") << quint32(20);
        QTest::newRow("declared shorter than the stream") << quint32(5);
    }

    void misSizedBlocks()
    {
        QFETCH(quint32, declared);
        const QByteArray compressed = fixtures::deflate("hello world");
        const QString file = writeRaw(compressed, {{declared, quint32(compressed.size())}});
        CompressedColumn column(file, file + QStringLiteral(".tdz"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, column.read(0, declared));
    }

    void invalidLengthsInCatalog()
    {
        const QByteArray compressed = fixtures::deflate("hello");
        QString file = writeRaw(compressed, {{0, quint32(compressed.size())}});
        QVERIFY_THROWS_EXCEPTION(CorpusError, CompressedColumn(file, file + QStringLiteral(".tdz")));
        file = writeRaw(compressed, {{quint32(cald::MaxBlockBytes + 1), quint32(compressed.size())}});
        QVERIFY_THROWS_EXCEPTION(CorpusError, CompressedColumn(file, file + QStringLiteral(".tdz")));
    }

    void corruptStream()
    {
        QByteArray compressed = fixtures::deflate(QByteArray(4000, 'q'));
        compressed[4] = char(compressed[4] ^ 0x5a);
        compressed[5] = char(compressed[5] ^ 0xa5);
        const QString file = writeRaw(compressed, {{4000, quint32(compressed.size())}});
        CompressedColumn column(file, file + QStringLiteral(".tdz"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, column.read(0, 10));
    }
};

QTEST_GUILESS_MAIN(CompressedColumnTest)
#include "tst_compressedcolumn.moc"
