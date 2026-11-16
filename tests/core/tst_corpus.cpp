#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QTest>

#include "corpus.h"
#include "corpuserror.h"

using cald::Corpus;
using cald::CorpusError;

namespace {

struct Resource {
    qint64 row;
    QString path;
    qint64 size;
    const char *sha256;
};

struct Expected {
    QString collection;
    qint64 files;
    qsizetype blocks;
    Resource first;
    Resource last;
};

// From the supplied distribution (docs/validation-baseline.json totals 12,556 blocks).
const QList<Expected> expected{
    {QStringLiteral("fs"), 36840, 1631, {0, QStringLiteral("00000/0000000/000000000.xml"), 6079, "bd351ebd84e75bd13b362f08617530c35a8858437ca09e52f45116fa95468e6d"}, {36839, QStringLiteral("00086/0008696/000869698.xml"), 1235, "229ec41b6b05ac0493b5795e7d3dff60bc85e5e9d967b8de9072cba9b2971cea"}},
    {QStringLiteral("popup_fs"), 108004, 2847, {0, QStringLiteral("00000/0000000/000000001.xml"), 6216, "f861b22f58e03602a8515d480028e82873d37977e9cd231ff5446bc2a9cde7a3"}, {108003, QStringLiteral("00086/0008697/000869702.xml"), 898, "adb451cebf891fe5497e919e92a24093e45ec434ba1928609bbf4bf0c946656c"}},
    {QStringLiteral("fs/include"), 128401, 1667, {0, QStringLiteral("00000/0000000/000000000.xml"), 716, "26a08a4d06611cca087d5cb6803f61cb36764bcac68900ea0d8ff2a1814b26bd"}, {128400, QStringLiteral("00013/0001379/000137941.xml"), 803, "fc09f5c125926ff98f919a95bbea4b369b050be8b9bd29f25a530d2f88e673ff"}},
    {QStringLiteral("as"), 75478, 741, {0, QStringLiteral("00000/0000000/000000007.xml"), 708, "a632274c83c18a1fc402360fc3759c0fe4063a229b93bdb167f53e3913385ed6"}, {75477, QStringLiteral("00086/0008697/000869705.xml"), 638, "e0d1e3a44fef44574802b373acc45e84e377fa062573feb457ef8435a91c626c"}},
    {QStringLiteral("st"), 2174, 53, {0, QStringLiteral("A___/A.xml"), 2206, "0164bc489e5fd971ac17a2f95d86da275fe48dd660d58084513c1afb39441859"}, {2173, QStringLiteral("RIYI/RIYI.xml"), 1052, "995348ae7a95f8f882aa16cc18647bdff46004d4934b8fe1482d303ec4e9b586"}},
    {QStringLiteral("pict"), 1354, 765, {0, QStringLiteral("a-frame.htm"), 766, "66b770c00aaa70c668fdbb3a6c6a64754b8244107b3b010f1b50ecc6d3df0abe"}, {1353, QStringLiteral("zigzag.jpg"), 76422, "659a3985402e7bcad9659ec0f535e676cdd58329babe50ed4a9997f4b6a30f99"}},
    {QStringLiteral("thumb"), 936, 636, {0, QStringLiteral("a-frame.jpg"), 36104, "1f2b443d99c6fbbc5472c54442fd4b1334e61954ae1466be7718935a8fb9cbc5"}, {935, QStringLiteral("zip.jpg"), 42069, "87ae6406dbd67363bdf52939cd194a4c50ab0437c190ce1e715b7a9e2ec68f44"}},
    {QStringLiteral("sound"), 83252, 3890, {0, QStringLiteral("a_/a_01/a_01_/a_01_00.mp3"), 2160, "1648db5758e1531339f0995b187722ea24d73fc6b3ed02e89ecd22800f30d9c5"}, {83251, QStringLiteral("zu/zucc/zucch/zucchini.mp3"), 2808, "b1ad2d8b5737098fdd2b919f11b7c42c3406fbf3e9526f6ea2383c64562c1792"}},
    {QStringLiteral("study_pages"), 32, 32, {0, QStringLiteral("CD_ComMistakes.pdf"), 2316684, "786bc6593011f7a6fa77c0a4dfd6b436fa056370ca80de7890c78d6e62233553"}, {31, QStringLiteral("CD_WritingEssays.pdf"), 520365, "7ba1afdce160dc34a5549648417d7c19fb3dbfbb7c57dbf733b7f26419f6658a"}},
    {QStringLiteral("exercises"), 564, 135, {0, QStringLiteral("exam/BEC/BEChrd22.htm"), 7713, "3378f79bf8c54fb2ca53a81e6e8ac13ae791dd67e9c94f4917347b73860199d3"}, {563, QStringLiteral("pict/html/vegetables 2_map.htm"), 8581, "b2a433ddbcd1afd71916aa8ed69de43abe8e31bf1758f51fc40e81d7ab994dd1"}},
    {QStringLiteral("help"), 350, 41, {0, QStringLiteral("CALD help centre 170108.zip"), 1243989, "27e3d98e95c08cf2dc8a3e68e8ae3c475d0a34082da9819e1243fd14ad67f7ba"}, {349, QStringLiteral("x.jpg"), 1034, "82c83c5587ed4d6f60d025507eb0db669b27ec9f06c21d43315bd830f28b1597"}},
    {QStringLiteral("extra/wordbuild"), 672, 9, {0, QStringLiteral("WB000001.HTM"), 1063, "4a45a5e3059614dc443dc9afcae0bd1cd7c92d9c2f928e4bec114bf2d743e530"}, {671, QStringLiteral("wordbuilding.css"), 867, "4d5190ec47e39fad2bc10c85cbd4918298513394b82b0cbfa9a6a63b3229ece5"}},
    {QStringLiteral("extra/vending"), 5437, 109, {0, QStringLiteral("V0000001.HTM"), 1289, "c9342c5f8df3ffa5fc13f46f5b782cd9ca8f8d00dd8606746f9e41e2904471b8"}, {5436, QStringLiteral("vforms.css"), 661, "604cdc23816b3c926afba144d49a5da4ddf5e617b88fb01b94f21e8adb921e40"}},
};

QByteArray sha256(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

}

// Tests against the supplied distribution; skipped unless CALD_TEST_CORPUS names it.
class CorpusTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Corpus> m_corpus;

private Q_SLOTS:
    void initTestCase()
    {
        const QString root = qEnvironmentVariable("CALD_TEST_CORPUS");
        if (root.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS to the original CALD3 folder to run full-corpus tests");
        }
        m_corpus = std::make_unique<Corpus>(root);
    }

    void collectionNames()
    {
        QStringList names;
        for (const Expected &e : expected) {
            names.append(e.collection);
        }
        QCOMPARE(Corpus::collectionNames(), names);
    }

    void firstAndLastResources_data()
    {
        QTest::addColumn<int>("index");
        for (int i = 0; i < expected.size(); ++i) {
            QTest::newRow(qPrintable(expected.at(i).collection)) << i;
        }
    }

    void firstAndLastResources()
    {
        QFETCH(int, index);
        const Expected &e = expected.at(index);
        const cald::VirtualFiles &files = m_corpus->collection(e.collection);
        QCOMPARE(files.fileCount(), e.files);
        for (const Resource &resource : {e.first, e.last}) {
            QCOMPARE(files.filePath(resource.row), resource.path);
            QCOMPARE(files.find(resource.path), resource.row);
            const QByteArray content = m_corpus->read(e.collection, resource.path);
            QCOMPARE(content.size(), resource.size);
            QCOMPARE(sha256(content), QByteArray(resource.sha256));
        }
        QCOMPARE(files.pathMap().size(), e.files);
    }

    // Every compressed block of every collection inflates to its catalog length.
    void inflatesEveryBlock()
    {
        cald::BlockCache::setThreadBudget(0);
        qsizetype total = 0;
        qint64 bytes = 0;
        QElapsedTimer timer;
        timer.start();
        for (const Expected &e : expected) {
            const cald::VirtualFiles &files = m_corpus->collection(e.collection);
            const cald::CompressedColumn *column = files.files().compressedColumn(files.contentField());
            QVERIFY2(column, qPrintable(e.collection));
            QCOMPARE(column->blockCount(), e.blocks);
            for (qsizetype i = 0; i < column->blockCount(); ++i) {
                bytes += column->block(i).size();
            }
            total += column->blockCount();
        }
        QCOMPARE(total, 12556);
        qInfo("inflated %lld blocks (%lld bytes) in %lld ms", qlonglong(total), qlonglong(bytes), qlonglong(timer.elapsed()));
        cald::BlockCache::setThreadBudget(4 * 1024 * 1024);
    }

    // The trailing zero is removed, but zeros inside binary payloads stay.
    void binaryPayloadKeepsZeros()
    {
        const QByteArray mp3 = m_corpus->read(QStringLiteral("sound"), QStringLiteral("a_/a_01/a_01_/a_01_00.mp3"));
        QVERIFY(mp3.contains('\0'));
        const QByteArray jpeg = m_corpus->read(QStringLiteral("thumb"), QStringLiteral("zip.jpg"));
        QVERIFY(jpeg.startsWith("\xff\xd8"));
        QVERIFY(jpeg.endsWith("\xff\xd9"));
    }

    void nestedHelpZip()
    {
        const QByteArray gif = m_corpus->zipMember(QStringLiteral("help"), QStringLiteral("CALD help centre 170108.zip"),
                                                   QStringLiteral("wht_prev_g.gif"));
        QCOMPARE(gif.size(), 73);
        QCOMPARE(sha256(gif), QByteArray("87a64cbbcb9ba71d5c15eef642874f1574dc3ef23bd8e70498da9182b290731f"));
    }

    void chromeMember()
    {
        QVERIFY(m_corpus->chromeMember(QStringLiteral("cald3"), QStringLiteral("content/cald3.xul")).contains("findInput"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, m_corpus->chromeMember(QStringLiteral("toolkit"), QStringLiteral("content/x.js")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, m_corpus->chromeMember(QStringLiteral("cald3"), QStringLiteral("content/x.exe")));
    }

    void unsafePathsAreRefused_data()
    {
        QTest::addColumn<QString>("path");
        QTest::newRow("parent") << QStringLiteral("../cald3.exe");
        QTest::newRow("nested parent") << QStringLiteral("00000/../../x");
        QTest::newRow("absolute") << QStringLiteral("/etc/passwd");
        QTest::newRow("dot") << QStringLiteral("./a.xml");
        QTest::newRow("backslash") << QStringLiteral("a\\b.xml");
        QTest::newRow("empty") << QString();
    }

    void unsafePathsAreRefused()
    {
        QFETCH(QString, path);
        QVERIFY_THROWS_EXCEPTION(CorpusError, m_corpus->read(QStringLiteral("fs"), path));
    }

    void unknownCollectionAndResource()
    {
        QVERIFY_THROWS_EXCEPTION(CorpusError, m_corpus->collection(QStringLiteral("nothing")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, m_corpus->read(QStringLiteral("fs"), QStringLiteral("missing.xml")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, m_corpus->collection(QStringLiteral("../chrome")));
    }
};

QTEST_GUILESS_MAIN(CorpusTest)
#include "tst_corpus.moc"
