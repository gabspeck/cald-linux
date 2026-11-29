#include <QTemporaryDir>
#include <QTest>

#include "corpuserror.h"
#include "fixtures.h"
#include "mappedfile.h"

using cald::CorpusError;
using cald::MappedFile;
using cald::MappedRegion;

class MappedFileTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    std::shared_ptr<const MappedFile> sample()
    {
        const QString path = m_dir.filePath(QStringLiteral("sample.bin"));
        fixtures::write(path, QByteArray("0123456789abcdef"));
        return std::make_shared<const MappedFile>(path);
    }

private Q_SLOTS:
    void regionReadsRelativeToItsStart()
    {
        const MappedRegion region(sample(), 4, 8, QStringLiteral("inner"));
        QCOMPARE(region.size(), 8);
        QCOMPARE(region.bytes(0, 8).toByteArray(), QByteArray("456789ab"));
        QCOMPARE(region.bytes(2, 3).toByteArray(), QByteArray("6"));
        QCOMPARE(region.bytes(8, 8).size(), 0);
    }

    void readsOutsideTheRegionThrowEvenInsideTheFile()
    {
        const MappedRegion region(sample(), 4, 8, QStringLiteral("inner"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, region.bytes(7, 9));
        QVERIFY_THROWS_EXCEPTION(CorpusError, region.bytes(-1, 2));
        QVERIFY_THROWS_EXCEPTION(CorpusError, region.bytes(3, 2));
        try {
            region.bytes(0, 9);
            QFAIL("read past the region");
        } catch (const CorpusError &error) {
            QVERIFY(error.message().contains(u"inner"));
        }
    }

    void regionOutsideTheFileIsRefused()
    {
        const auto file = sample();
        QVERIFY_THROWS_EXCEPTION(CorpusError, MappedRegion(file, 10, 7, QStringLiteral("tail")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, MappedRegion(file, 17, 0, QStringLiteral("past")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, MappedRegion(file, -1, 2, QStringLiteral("negative")));
        const MappedRegion whole(file, 0, 16, QStringLiteral("whole"));
        QCOMPARE(whole.bytes(15, 16).toByteArray(), QByteArray("f"));
    }
};

QTEST_GUILESS_MAIN(MappedFileTest)
#include "tst_mappedfile.moc"
