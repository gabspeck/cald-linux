#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "mappedfile.h"
#include "residentmemory.h"

namespace {

// Private resident KiB of the mapping that starts at `data`.
qint64 privateKiBAt(const void *data)
{
    QFile maps(QStringLiteral("/proc/self/smaps"));
    if (!maps.open(QIODevice::ReadOnly)) return -1;
    const quintptr wanted = quintptr(data);
    bool inside = false;
    qint64 total = 0;
    for (QByteArray line = maps.readLine(); !line.isEmpty(); line = maps.readLine()) {
        const qsizetype dash = line.indexOf('-');
        if (dash > 0 && dash < 20 && line.at(0) != ' ') {
            const qsizetype space = line.indexOf(' ');
            const quintptr start = line.left(dash).toULongLong(nullptr, 16);
            const quintptr end = line.mid(dash + 1, space - dash - 1).toULongLong(nullptr, 16);
            inside = wanted >= start && wanted < end;
        } else if (inside && (line.startsWith("Private_Clean:") || line.startsWith("Private_Dirty:"))) {
            total += line.mid(line.indexOf(':') + 1).simplified().split(' ').value(0).toLongLong();
        }
    }
    return total;
}

QByteArray touch(const QByteArrayView data)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(data);
    return hash.result();
}

}

class ResidentMemoryTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void releaseKeepsContents()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("data.bin"));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QByteArray block(1 << 20, '\0');
            for (int i = 0; i < 16; ++i) {
                block.fill(char('a' + i));
                QCOMPARE(file.write(block), block.size());
            }
        }
        cald::MappedFile mapped(path);
        const QByteArray before = touch(mapped.all());
        const qint64 resident = privateKiBAt(mapped.all().data());
        QVERIFY2(resident >= 8 * 1024, qPrintable(QString::number(resident)));

        QVERIFY(cald::releaseIdleMemory());
        const qint64 released = privateKiBAt(mapped.all().data());
        QVERIFY2(released < resident / 4, qPrintable(QStringLiteral("%1 -> %2").arg(resident).arg(released)));
        QCOMPARE(touch(mapped.all()), before);
    }

    void throttles()
    {
        QVERIFY(cald::releaseIdleMemory());
        QVERIFY(!cald::releaseIdleMemory(60'000));
        QVERIFY(cald::releaseIdleMemory(0));
    }

    void destroyedMappingIsForgotten()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("small.bin"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(8192, 'x'));
        file.close();
        { cald::MappedFile mapped(path); touch(mapped.all()); }
        // The destroyed map left the registry, so its old range is not advised.
        QVERIFY(cald::releaseIdleMemory());
    }
};

QTEST_GUILESS_MAIN(ResidentMemoryTest)
#include "tst_residentmemory.moc"
