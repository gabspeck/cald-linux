#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtEndian>

#include <cctype>
#include <functional>
#include <QTemporaryDir>
#include <QTest>

#include "blockcache.h"
#include "corpuserror.h"
#include "oed2data.h"
#include "oed2entities.h"
#include "oed2validation.h"
#include "fixtures.h"
#include "oed2fixtures.h"
#include "oed2source.h"

using cald::CorpusError;
using cald::Oed2Data;
using cald::Oed2Entities;
using cald::Oed2Discovery;
using cald::Oed2Location;

namespace {

QString errorOf(const std::function<void()> &call)
{
    try {
        call();
    } catch (const CorpusError &error) {
        return error.message();
    }
    return {};
}

}

class Oed2DataTest : public QObject
{
    Q_OBJECT

    // The supplied disc (image, folder or OED2.DAT); full-disc cases skip without it.
    static QString suppliedDisc()
    {
        return qEnvironmentVariable("CALD_TEST_OED");
    }

    QTemporaryDir m_dir;
    int m_serial = 0;

    QString path(const QString &name)
    {
        return m_dir.filePath(QStringLiteral("%1/%2").arg(++m_serial).arg(name));
    }

    QString writeData(const oed2fixtures::Text &text, const oed2fixtures::Layout &layout = {})
    {
        const QString file = path(QStringLiteral("OED2.DAT"));
        fixtures::write(file, oed2fixtures::dataFile(text, layout));
        return file;
    }

    // 319 words "w<i> " over 40 tokens, 128 words per block: blocks of 128,
    // 128 and 64 words (the text ends with an empty word, the 320th).
    static oed2fixtures::Text standardText()
    {
        return oed2fixtures::sampleText(319, 40, 128);
    }

    // The SGML of words [first, end) of standardText().
    static QByteArray standardWords(int first, int end)
    {
        QByteArray sgml = first == 0 ? QByteArray("<e>") : QByteArray();
        for (int i = first; i < end && i < 319; ++i) {
            sgml += QByteArray("w") + QByteArray::number((i * 7) % 40) + ' ';
        }
        return sgml;
    }

    // Offset of block `index`'s code table in a synthetic block.
    static qsizetype codeTable(const QByteArray &block)
    {
        return 16 + qFromBigEndian<quint32>(block.constData() + 8);
    }

    static void setBigEndian(QByteArray &bytes, qsizetype at, quint32 value)
    {
        bytes.replace(at, 4, oed2fixtures::bigEndian32(value));
    }

    QString openError(const QString &file)
    {
        return errorOf([&] { Oed2Data::open(file); });
    }

    QString writeImage(const QList<oed2fixtures::IsoFile> &files, bool primary = true)
    {
        const QString file = path(QStringLiteral("disc.iso"));
        fixtures::write(file, oed2fixtures::isoImage(files, primary));
        return file;
    }

private Q_SLOTS:
    void cleanup()
    {
        qunsetenv("CALD_OED");
    }

    // 2.2: data file inside a disc image, a folder, or given directly.

    void findsDataFileInDiscImage()
    {
        const QByteArray data = QByteArray("payload-") + QByteArray(5000, 'x');
        const QString image = writeImage({{"SETUP.EXE;1", QByteArray(3000, 's')}, {"OED2.DAT;1", data}});
        const Oed2Location location = cald::locateOed2(image);
        QCOMPARE(location.form, Oed2Location::Form::DiscImage);
        QCOMPARE(location.path, QFileInfo(image).canonicalFilePath());
        QCOMPARE(location.size, data.size());
        QCOMPARE(location.offset, (19 + 2) * oed2fixtures::Sector); // after SETUP.EXE's two sectors
        QVERIFY(location.label.contains(u"OED2.DAT in"));
        const auto region = cald::mapOed2(location);
        QCOMPARE(region->size(), data.size());
        QCOMPARE(region->bytes(0, 8).toByteArray(), QByteArray("payload-"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, region->bytes(0, data.size() + 1));
    }

    void imageNamesWithoutVersionOrInLowerCaseAreFound()
    {
        for (const QByteArray &identifier : {QByteArray("OED2.DAT"), QByteArray("oed2.dat;1"), QByteArray("OED2.DAT.;1")}) {
            const QString image = writeImage({{identifier, QByteArray(10, 'd')}});
            QCOMPARE(cald::locateOed2(image).size, 10);
        }
    }

    void imageWithoutDataFileIsRefused()
    {
        const QString image = writeImage({{"SETUP.EXE;1", QByteArray(10, 's')}});
        const QString message = errorOf([&] { cald::locateOed2(image); });
        QVERIFY2(message.contains(u"OED2.DAT is missing"), qPrintable(message));
    }

    void imageWithoutPrimaryDescriptorIsRefused()
    {
        const QString image = writeImage({{"OED2.DAT;1", QByteArray(10, 'd')}}, false);
        const QString message = errorOf([&] { cald::locateOed2(image); });
        QVERIFY2(message.contains(u"primary volume descriptor"), qPrintable(message));
    }

    void multiExtentAndInterleavedFilesAreRefused()
    {
        oed2fixtures::IsoFile multi{"OED2.DAT;1", QByteArray(10, 'd')};
        multi.flags = 0x80;
        QVERIFY(errorOf([&] { cald::locateOed2(writeImage({multi})); }).contains(u"several extents"));
        oed2fixtures::IsoFile interleaved{"OED2.DAT;1", QByteArray(10, 'd')};
        interleaved.unitSize = 1;
        QVERIFY(errorOf([&] { cald::locateOed2(writeImage({interleaved})); }).contains(u"interleaved"));
    }

    void extentOutsideImageIsRefused()
    {
        oed2fixtures::IsoFile tooLong{"OED2.DAT;1", QByteArray(10, 'd')};
        tooLong.recordedSize = 10 * oed2fixtures::Sector;
        QString message = errorOf([&] { cald::locateOed2(writeImage({tooLong})); });
        QVERIFY2(message.contains(u"truncated"), qPrintable(message));
        oed2fixtures::IsoFile farAway{"OED2.DAT;1", QByteArray(10, 'd')};
        farAway.recordedLba = 5000;
        message = errorOf([&] { cald::locateOed2(writeImage({farAway})); });
        QVERIFY2(message.contains(u"truncated"), qPrintable(message));
    }

    void folderWithDataFileInAnyCaseIsFound()
    {
        const QString file = path(QStringLiteral("oed2.dat"));
        fixtures::write(file, QByteArray(12, 'd'));
        const Oed2Location location = cald::locateOed2(QFileInfo(file).absolutePath());
        QCOMPARE(location.form, Oed2Location::Form::Folder);
        QCOMPARE(location.path, QFileInfo(file).canonicalFilePath());
        QCOMPARE(location.offset, 0);
        QCOMPARE(location.size, 12);
    }

    void folderWithoutDataFileIsRefused()
    {
        const QString other = path(QStringLiteral("README.TXT"));
        fixtures::write(other, "x");
        const QString message = errorOf([&] { cald::locateOed2(QFileInfo(other).absolutePath()); });
        QVERIFY2(message.contains(u"has no OED2.DAT"), qPrintable(message));
    }

    void otherFilesAreTakenAsTheDataFile()
    {
        // Whether it really is OED2 data is decided by its header when opened.
        const QString file = path(QStringLiteral("anything.bin"));
        fixtures::write(file, QByteArray(100, 'z'));
        const Oed2Location location = cald::locateOed2(file);
        QCOMPARE(location.form, Oed2Location::Form::DataFile);
        QCOMPARE(location.size, 100);
    }

    void missingPathIsRefused()
    {
        const QString message = errorOf([&] { cald::locateOed2(m_dir.filePath(QStringLiteral("nowhere.iso"))); });
        QVERIFY2(message.contains(u"does not exist"), qPrintable(message));
    }

    // 2.3: discovery order and symlinks.

    void dataFileLinkedFromOutsideTheFolderIsRefused()
    {
        const QString outside = path(QStringLiteral("real/OED2.DAT"));
        fixtures::write(outside, QByteArray(12, 'd'));
        const QString folder = path(QStringLiteral("disc"));
        QDir().mkpath(folder);
        QVERIFY(QFile::link(outside, folder + QStringLiteral("/OED2.DAT")));
        const QString message = errorOf([&] { cald::locateOed2(folder); });
        QVERIFY2(message.contains(u"escapes"), qPrintable(message));
    }

    void discoveryPrefersExplicitThenEnvironmentThenSaved()
    {
        const QString explicitFile = path(QStringLiteral("a.dat"));
        const QString environmentFile = path(QStringLiteral("b.dat"));
        const QString savedFile = path(QStringLiteral("c.dat"));
        for (const QString &file : {explicitFile, environmentFile, savedFile}) {
            fixtures::write(file, "d");
        }
        qputenv("CALD_OED", environmentFile.toLocal8Bit());
        Oed2Discovery found = cald::discoverOed2(explicitFile, savedFile);
        QCOMPARE(found.source, Oed2Discovery::Source::Explicit);
        QCOMPARE(found.location.path, QFileInfo(explicitFile).canonicalFilePath());
        found = cald::discoverOed2({}, savedFile);
        QCOMPARE(found.source, Oed2Discovery::Source::Environment);
        QCOMPARE(found.location.path, QFileInfo(environmentFile).canonicalFilePath());
        qunsetenv("CALD_OED");
        found = cald::discoverOed2({}, savedFile);
        QCOMPARE(found.source, Oed2Discovery::Source::Saved);
        QVERIFY(found.problem.isEmpty());
        found = cald::discoverOed2({}, {});
        QCOMPARE(found.source, Oed2Discovery::Source::None);
    }

    void unusableRequestedPathStopsDiscovery()
    {
        const QString savedFile = path(QStringLiteral("c.dat"));
        fixtures::write(savedFile, "d");
        const QString missing = m_dir.filePath(QStringLiteral("missing.iso"));
        Oed2Discovery found = cald::discoverOed2(missing, savedFile);
        QCOMPARE(found.source, Oed2Discovery::Source::Explicit);
        QVERIFY(found.problem.contains(u"does not exist"));
        qputenv("CALD_OED", missing.toLocal8Bit());
        found = cald::discoverOed2({}, savedFile);
        QCOMPARE(found.source, Oed2Discovery::Source::Environment);
        QVERIFY(!found.problem.isEmpty());
    }

    // Full disc.

    void suppliedDiscImageLayout()
    {
        const QString disc = suppliedDisc();
        if (disc.isEmpty()) {
            QSKIP("Set CALD_TEST_OED to the OED2 disc image, folder or OED2.DAT to run full-disc tests");
        }
        const Oed2Location location = cald::locateOed2(disc);
        QCOMPARE(location.size, 635400192);
        if (location.form == Oed2Location::Form::DiscImage) {
            QCOMPARE(location.offset, 21 * oed2fixtures::Sector);
        }
    }

    // 3.1: layout checks at open.

    void opensValidData()
    {
        const auto data = Oed2Data::open(writeData(standardText()));
        QCOMPARE(data->header().offset, 0x8000);
        QCOMPARE(data->header().blockSize, 32768u);
        QCOMPARE(data->blockCount(), 3);
        QCOMPARE(data->wordCount(), 320u);
        QCOMPARE(data->header().wordsPerBlock, 128u);
        QVERIFY(!data->truncation());
        QCOMPARE(data->readableBlocks(), 3);
        QCOMPARE(data->blockInfo(1).firstWord, 128u);
        QCOMPARE(data->blockInfo(2).words, 64u);
    }

    void otherFilesAreNotOed2Data()
    {
        const QString file = path(QStringLiteral("random.bin"));
        fixtures::write(file, QByteArray(70000, char(0x5a)));
        QString message = openError(file);
        QVERIFY2(message.contains(u"is not OED2 data") && message.contains(u"section directory"), qPrintable(message));
        fixtures::write(file, QByteArray(2, 'x'));
        QVERIFY(openError(file).contains(u"too short"));
    }

    void wrongSignatureIsRefused()
    {
        oed2fixtures::Layout layout;
        layout.editHeader = [](QByteArray &header) { setBigEndian(header, 0, 0x12345678); };
        const QString message = openError(writeData(standardText(), layout));
        QVERIFY2(message.contains(u"unrecognized text header 0x12345678"), qPrintable(message));
    }

    void changedHeaderConstantIsRefused()
    {
        oed2fixtures::Layout layout;
        layout.editHeader = [](QByteArray &header) { setBigEndian(header, 28, 0x899); };
        const QString message = openError(writeData(standardText(), layout));
        QVERIFY2(message.contains(u"header word 7") && message.contains(u"not supported"), qPrintable(message));
        layout.editHeader = [](QByteArray &header) { setBigEndian(header, 4, 16384); };
        QVERIFY(openError(writeData(standardText(), layout)).contains(u"unsupported block size"));
    }

    void inconsistentFirstOrLastBlockIsRefused()
    {
        oed2fixtures::Layout layout;
        layout.editBlock = [](int index, QByteArray &block) {
            if (index == 0) {
                setBigEndian(block, 0, 5);
            }
        };
        QString message = openError(writeData(standardText(), layout));
        QVERIFY2(message.contains(u"block 0 starts at word 5"), qPrintable(message));
        layout.editBlock = [](int index, QByteArray &block) {
            if (index == 2) {
                setBigEndian(block, 4, 40);
            }
        };
        message = openError(writeData(standardText(), layout));
        QVERIFY2(message.contains(u"last block ends at word 296") && message.contains(u"320 words"), qPrintable(message));
    }

    // 3.2: truncation.

    void truncatedFileKeepsEarlierBlocksReadable()
    {
        const QString file = path(QStringLiteral("OED2.DAT"));
        QByteArray bytes = oed2fixtures::dataFile(standardText());
        const qint64 full = bytes.size();
        bytes.chop(1000); // inside the last block
        fixtures::write(file, bytes);
        const auto data = Oed2Data::open(file);
        QVERIFY(data->truncation());
        QCOMPARE(data->truncation()->first, full);
        QCOMPARE(data->truncation()->second, bytes.size());
        QCOMPARE(data->readableBlocks(), 2);
        const QString message = data->truncationMessage();
        QVERIFY2(message.contains(QString::number(full)) && message.contains(QString::number(bytes.size())), qPrintable(message));
        QCOMPARE(data->text(0, 200), standardWords(0, 200));
        const QString blockMessage = errorOf([&] { data->block(2); });
        QVERIFY2(blockMessage.contains(u"block 2") && blockMessage.contains(u"truncated"), qPrintable(blockMessage));
        QVERIFY(errorOf([&] { data->text(250, 260); }).contains(u"past the end of the file"));
    }

    // 4.1: malformed blocks.

    void malformedBlocksAreRefused_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("expected");
        QTest::newRow("counts") << 0 << QStringLiteral("describes 39 codes for 42 tokens");
        QTest::newRow("max length 0") << 1 << QStringLiteral("invalid maximum code length 0");
        QTest::newRow("max length 32") << 2 << QStringLiteral("invalid maximum code length 32");
        QTest::newRow("lexicon overrun") << 3 << QStringLiteral("fewer than");
        QTest::newRow("marker") << 4 << QStringLiteral("token 0 is not the word marker");
        QTest::newRow("records") << 5 << QStringLiteral("record 5 starts at an invalid bit offset");
        QTest::newRow("kraft") << 6 << QStringLiteral("too many codes of length 1");
        QTest::newRow("padding") << 7 << QStringLiteral("unexpected data after the code lengths");
        QTest::newRow("words") << 8 << QStringLiteral("record 0 holds");
    }

    void malformedBlocksAreRefused()
    {
        QFETCH(int, kind);
        QFETCH(QString, expected);
        oed2fixtures::Layout layout;
        layout.editBlock = [kind](int index, QByteArray &block) {
            if (index != 1) {
                return;
            }
            const qsizetype table = codeTable(block);
            const quint32 maxLength = qFromBigEndian<quint32>(block.constData() + table);
            switch (kind) {
            case 0: setBigEndian(block, table + 4 * qsizetype(maxLength), 38); break; // 1 + 38 of 41 + 1 tokens
            case 1: setBigEndian(block, table, 0); break;
            case 2: setBigEndian(block, table, 32); break;
            case 3: setBigEndian(block, 12, 5000); break;
            case 4: block[16] = char(0x80 | 'x'); break;
            case 5: setBigEndian(block, table + 128 + 4 * 5, 1); break;
            case 6: setBigEndian(block, table + 4, 3); break;
            case 7: setBigEndian(block, table + 124, 1); break;
            case 8: setBigEndian(block, 4, 200); setBigEndian(block, 0, 128); break;
            }
        };
        const QString file = writeData(standardText(), layout);
        QString message;
        try {
            const auto data = Oed2Data::open(file);
            QCOMPARE(data->text(0, 10), standardWords(0, 10)); // block 0 is unaffected
            message = errorOf([&] { data->block(1); });
        } catch (const CorpusError &error) {
            message = error.message();
        }
        QVERIFY2(message.contains(expected) && message.contains(u"block 1 at offset 0x18000"), qPrintable(message));
    }

    // 4.2: decoding.

    void decodesTheWholeText()
    {
        const auto data = Oed2Data::open(writeData(standardText()));
        QCOMPARE(data->text(0, data->wordCount()), standardWords(0, 319));
        const Oed2Data::DecodedBlock block = data->block(0);
        QCOMPARE(block.wordStarts.size(), 128);
        QCOMPARE(block.wordStarts.first(), 3u); // after "<e>"
        QVERIFY(block.text.startsWith("<e>w0 w7 "));
        QVERIFY(!block.text.contains('\n'));
    }

    void decodesCodesLongerThanTheFastTable()
    {
        // 1,500 tokens need 12-bit codes, past the decoder's 10-bit table.
        oed2fixtures::Text text = oed2fixtures::sampleText(1087, 1500, 512); // blocks of 512, 512 and 64 words
        const auto data = Oed2Data::open(writeData(text));
        QCOMPARE(data->text(0, data->wordCount()), oed2fixtures::sampleSgml(1087, 1500));
    }

    void cachedAndUncachedDecodingAgree()
    {
        const auto data = Oed2Data::open(writeData(standardText()));
        cald::BlockCache::clearThread();
        const QByteArray first = data->text(100, 290);
        const QByteArray second = data->text(100, 290);
        QCOMPARE(first, second);
        cald::BlockCache::setThreadBudget(0);
        QCOMPARE(data->text(100, 290), first);
        cald::BlockCache::setThreadBudget(4 * 1024 * 1024);
    }

    void invalidCodeNamesBlockAndBit()
    {
        oed2fixtures::Layout layout;
        layout.editBlock = [](int index, QByteArray &block) {
            if (index == 0) {
                // All ones is not a valid code: 41 of the 64 seven-bit "1xxxxxx" codes are used.
                const qsizetype stream = codeTable(block) + 128 + 256;
                block[stream + 40] = char(0xff);
                block[stream + 41] = char(0xff);
            }
        };
        const auto data = Oed2Data::open(writeData(standardText(), layout));
        const QString message = errorOf([&] { data->block(0); });
        QVERIFY2(message.contains(u"block 0 at offset 0x10000") && message.contains(u"bit"), qPrintable(message));
        QCOMPARE(data->text(128, 140), standardWords(128, 140)); // other blocks still read
    }

    void recordsDecodeOnTheirOwn()
    {
        const auto data = Oed2Data::open(writeData(standardText()));
        QByteArray joined;
        for (int r = 0; r < 64; ++r) {
            joined += data->record(0, r);
        }
        QCOMPARE(joined, data->block(0).text);
        // Two words per record; a record ends right after its last marker, so the
        // second word's text is in the next record.
        QCOMPARE(data->record(0, 0), QByteArray("<e>w0 "));
        QCOMPARE(data->record(0, 1), QByteArray("w7 w14 "));
        QVERIFY(errorOf([&] { data->record(0, 64); }).contains(u"records are 0 to 63"));
        QVERIFY(errorOf([&] { data->record(3, 0); }).contains(u"blocks are 0 to 2"));
    }

    // 4.3: word ranges.

    void wordRangesCrossBlockBoundaries()
    {
        const auto data = Oed2Data::open(writeData(standardText()));
        QCOMPARE(data->text(120, 140), standardWords(120, 140));
        QCOMPARE(data->text(127, 129), standardWords(127, 129));
        QCOMPARE(data->text(128, 256), standardWords(128, 256));
        QCOMPARE(data->text(250, 320), standardWords(250, 319));
        QCOMPARE(data->text(5, 5), QByteArray(""));
        QCOMPARE(data->blockOfWord(127), 0);
        QCOMPARE(data->blockOfWord(128), 1);
        QCOMPARE(data->blockOfWord(319), 2);
        QVERIFY(errorOf([&] { data->blockOfWord(320); }).contains(u"words are 0 to 319"));
        QVERIFY(errorOf([&] { data->text(10, 321); }).contains(u"invalid word range"));
        QVERIFY(errorOf([&] { data->text(10, 9); }).contains(u"invalid word range"));
    }

    void readingAWordDecodesOnlyItsBlocks()
    {
        oed2fixtures::Layout layout;
        layout.editBlock = [](int index, QByteArray &block) {
            if (index == 2) {
                setBigEndian(block, codeTable(block), 0); // block 2 cannot be decoded
            }
        };
        const auto data = Oed2Data::open(writeData(standardText(), layout));
        QCOMPARE(data->text(10, 20), standardWords(10, 20));
        QCOMPARE(data->text(130, 255), standardWords(130, 255));
        QVERIFY(errorOf([&] { data->text(130, 260); }).contains(u"block 2"));
    }

    // 5.1: the entity table.

    void builtinTableLoads()
    {
        const Oed2Entities &table = Oed2Entities::builtin();
        QVERIFY(table.size() > 700);
        const Oed2Entities::Entity *ae = table.find("ae");
        QVERIFY(ae);
        QCOMPARE(ae->replacement, QStringLiteral("æ"));
        QCOMPARE(ae->kind, Oed2Entities::Kind::Char);
        QVERIFY(!ae->evidence.isEmpty());
        QCOMPARE(table.find("tab")->replacement, QStringLiteral("\t"));
        QCOMPARE(table.find("bslash")->replacement, QStringLiteral("\\"));
        QCOMPARE(table.find("acu")->kind, Oed2Entities::Kind::Combining);
        QCOMPARE(table.find("fs")->kind, Oed2Entities::Kind::Marker);
        QCOMPARE(table.find("egiota")->kind, Oed2Entities::Kind::Described);
        QCOMPARE(table.find("1on4th")->kind, Oed2Entities::Kind::Unknown);
        QVERIFY(!table.find("nosuchentity"));
        for (auto it = table.entities().cbegin(); it != table.entities().cend(); ++it) {
            QVERIFY2(!it->evidence.isEmpty(), it.key().constData());
        }
    }

    void malformedTablesAreRefused_data()
    {
        QTest::addColumn<QByteArray>("tsv");
        QTest::addColumn<QString>("expected");
        QTest::newRow("duplicate") << QByteArray("ae\tæ\tchar\tx\nae\tæ\tchar\ty\n") << QStringLiteral("line 2: duplicate entity \"ae\"");
        QTest::newRow("kind") << QByteArray("ae\tæ\tletter\tx\n") << QStringLiteral("unknown kind \"letter\"");
        QTest::newRow("fields") << QByteArray("# comment\nae\tæ\tchar\n") << QStringLiteral("line 2: expected name");
        QTest::newRow("name") << QByteArray("a-e\tæ\tchar\tx\n") << QStringLiteral("expected name");
        QTest::newRow("no replacement") << QByteArray("ae\t\tchar\tx\n") << QStringLiteral("mapped entity has no replacement");
        QTest::newRow("unknown with replacement") << QByteArray("ae\tæ\tunknown\tx\n") << QStringLiteral("unknown entity has a replacement");
        QTest::newRow("marker with replacement") << QByteArray("fs\t-\tmarker\tx\n") << QStringLiteral("marker has a replacement");
        QTest::newRow("description without brackets") << QByteArray("mord\tmordent\tdescribed\tx\n") << QStringLiteral("in square brackets");
        QTest::newRow("empty description") << QByteArray("mord\t[]\tdescribed\tx\n") << QStringLiteral("in square brackets");
    }

    void malformedTablesAreRefused()
    {
        QFETCH(QByteArray, tsv);
        QFETCH(QString, expected);
        const QString message = errorOf([&] { Oed2Entities::parse(tsv); });
        QVERIFY2(message.contains(expected), qPrintable(message));
    }

    // 5.2: mapping.

    void entitiesMapToUnicode()
    {
        const auto mapped = cald::mapOed2Entities("Linn&ae.an, <gk>&kappa.</gk>, caf&eacu., e&acu., <gk>&alenis.&acu.mh</gk>, &oq.x&cq.");
        QCOMPARE(mapped.text, QStringLiteral("Linnæan, <gk>κ</gk>, café, é, <gk>ἄmh</gk>, ‘x’"));
        QVERIFY(mapped.unmapped.isEmpty());
        // Combining marks compose with the letter before them.
        QCOMPARE(cald::mapOed2Entities("c&breve.").text, QStringLiteral("c̆"));
        // A marker the original viewer drew as nothing; a sign Unicode lacks.
        QCOMPARE(cald::mapOed2Entities("Chald. &fs.<cf>'bb</cf>").text, QStringLiteral("Chald. <cf>'bb</cf>"));
        QCOMPARE(cald::mapOed2Entities("forms &egiota. and &egxi1.").text, QStringLiteral("forms [early Greek iota] and +"));
        QCOMPARE(cald::mapOed2Entities("&hasper.&isub.&frown.").text, QStringLiteral("ᾗ"));
    }

    void unmappedEntitiesStayVisibleAndAreCounted()
    {
        const auto mapped = cald::mapOed2Entities("&1on4th. of an &1on4th.inch &nosuch. <ph>m&n</ph> R&D.");
        QCOMPARE(mapped.text, QStringLiteral("&1on4th. of an &1on4th.inch &nosuch. <ph>m&n</ph> R&D."));
        QCOMPARE(mapped.unmapped.value("1on4th"), 2);
        QCOMPARE(mapped.unmapped.value("nosuch"), 1);
        QCOMPARE(mapped.unmapped.value("D"), 1); // "&D." looks like an entity and is not one
        QCOMPARE(mapped.unmapped.size(), 3);
    }

    void entitiesAtBlockBoundariesMap()
    {
        // Block 0 ends right after word 127's marker, so the text of word 126
        // ends block 0 and the text of word 127 starts block 1. An entity
        // split between them must still map.
        oed2fixtures::Text text = standardText();
        text.tokens.append("Linn&");
        text.tokens.append("ae.an ");
        text.symbols[1 + 2 * 126 + 1] = int(text.tokens.size() - 2);
        text.symbols[1 + 2 * 127 + 1] = int(text.tokens.size() - 1);
        const auto data = Oed2Data::open(writeData(text));
        QVERIFY(data->block(0).text.endsWith("Linn&"));
        QVERIFY(data->block(1).text.startsWith("ae.an "));
        const QByteArray sgml = data->text(126, 129);
        QVERIFY2(sgml.startsWith("Linn&ae.an "), sgml.constData());
        QVERIFY(cald::mapOed2Entities(sgml).text.startsWith(u"Linnæan "));
    }

    // Full disc: header page and blocks.

    void suppliedDiscText()
    {
        const QString disc = suppliedDisc();
        if (disc.isEmpty()) {
            QSKIP("Set CALD_TEST_OED to the OED2 disc image, folder or OED2.DAT to run full-disc tests");
        }
        const auto data = Oed2Data::open(disc);
        QCOMPARE(data->header().offset, 0x16701000);
        QCOMPARE(data->blockCount(), 7829);
        QCOMPARE(data->wordCount(), 61060280u);
        QCOMPARE(data->header().wordsPerBlock, 7800u);
        QVERIFY(!data->truncation());
        QVERIFY(data->block(0).text.startsWith("<e><hg><hw>A</hw>"));
        QVERIFY(data->text(0, 10).startsWith("<e><hg><hw>A</hw>"));
        const quint32 boundary = data->blockInfo(1).firstWord;
        QCOMPARE(boundary, 7800u);
        const QByteArray across = data->text(boundary - 3, boundary + 3);
        QVERIFY2(across.contains("each letter is pronounced"), across.constData());
        QVERIFY(data->text(data->wordCount() - 20, data->wordCount()).endsWith("</ve>"));
    }

    void suppliedDiscEntitiesAreAllListed()
    {
        const QString disc = suppliedDisc();
        if (disc.isEmpty()) {
            QSKIP("Set CALD_TEST_OED to the OED2 disc image, folder or OED2.DAT to run full-disc tests");
        }
        const auto data = Oed2Data::open(disc);
        const Oed2Entities &table = Oed2Entities::builtin();
        QSet<QByteArray> missing;
        qint64 occurrences = 0;
        qint64 unknown = 0;
        for (qsizetype i = 0; i < data->blockCount(); ++i) {
            const QByteArray text = data->block(i).text;
            for (qsizetype at = text.indexOf('&'); at >= 0; at = text.indexOf('&', at + 1)) {
                qsizetype end = at + 1;
                while (end < text.size() && std::isalnum(quint8(text[end]))) {
                    ++end;
                }
                if (end == at + 1 || end >= text.size() || text[end] != '.') {
                    continue;
                }
                const QByteArray name = text.mid(at + 1, end - at - 1);
                ++occurrences;
                const Oed2Entities::Entity *entity = table.find(name);
                if (!entity) {
                    missing.insert(name);
                } else if (entity->kind == Oed2Entities::Kind::Unknown) {
                    ++unknown;
                }
            }
        }
        QVERIFY2(missing.isEmpty(), QList<QByteArray>(missing.cbegin(), missing.cend()).join(' ').constData());
        QCOMPARE(occurrences, 3559404);
        QCOMPARE(unknown, 1); // &1on4th., once
    }

    void suppliedDiscMatchesBaseline()
    {
        const QString disc = suppliedDisc();
        if (disc.isEmpty()) {
            QSKIP("Set CALD_TEST_OED to the OED2 disc image, folder or OED2.DAT to run full-disc tests");
        }
        QFile file(QStringLiteral(CALD_SOURCE_DIR "/docs/oed2-validation-baseline.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject baseline = QJsonDocument::fromJson(file.readAll()).object().value(u"report").toObject();
        const auto data = Oed2Data::open(disc);
        const QJsonObject report = cald::validateOed2(*data);
        for (const QString key : {QStringLiteral("ok"), QStringLiteral("blocks"), QStringLiteral("readable_blocks"), QStringLiteral("words"),
                                  QStringLiteral("header_words"), QStringLiteral("decoded_bytes"), QStringLiteral("full_blocks"),
                                  QStringLiteral("entries"), QStringLiteral("entity_occurrences"), QStringLiteral("entity_names"),
                                  QStringLiteral("unmapped_occurrences"), QStringLiteral("unmapped_entities"), QStringLiteral("tag_error_count"),
                                  QStringLiteral("errors")}) {
            QVERIFY2(report.value(key) == baseline.value(key), qPrintable(key));
        }
    }

    void suppliedDiscOpensQuickly()
    {
        const QString disc = suppliedDisc();
        if (disc.isEmpty()) {
            QSKIP("Set CALD_TEST_OED to the OED2 disc image, folder or OED2.DAT to run full-disc tests");
        }
        Oed2Data::open(disc); // warm the page cache, as at a later launch
        QList<qint64> times;
        for (int i = 0; i < 5; ++i) {
            QElapsedTimer timer;
            timer.start();
            const auto data = Oed2Data::open(disc);
            times.append(timer.nsecsElapsed());
        }
        std::sort(times.begin(), times.end());
        qInfo("median open: %lld us", times.at(2) / 1000);
        QVERIFY2(times.at(2) < 10'000'000, qPrintable(QStringLiteral("median open %1 ns").arg(times.at(2))));
    }

    void suppliedDiscBlockChain()
    {
        const QString disc = suppliedDisc();
        if (disc.isEmpty()) {
            QSKIP("Set CALD_TEST_OED to the OED2 disc image, folder or OED2.DAT to run full-disc tests");
        }
        const auto data = Oed2Data::open(disc);
        quint64 next = 0;
        for (qsizetype i = 0; i < data->blockCount(); ++i) {
            const Oed2Data::BlockInfo info = data->blockInfo(i);
            QCOMPARE(info.firstWord, next);
            next += info.words;
        }
        QCOMPARE(next, quint64(data->wordCount()));
    }

    void unusableSavedPathIsSkipped()
    {
        const Oed2Discovery found = cald::discoverOed2({}, m_dir.filePath(QStringLiteral("unmounted/OED2.DAT")));
        QCOMPARE(found.source, Oed2Discovery::Source::None);
        QVERIFY(found.problem.contains(u"does not exist"));
    }
};

QTEST_GUILESS_MAIN(Oed2DataTest)
#include "tst_oed2data.moc"
