#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <QElapsedTimer>

#include <fcntl.h>
#include <sys/stat.h>

#include "corpuserror.h"
#include "corpuslocation.h"
#include "fixtures.h"

using cald::CorpusDiscovery;

namespace {

// Bytes this process has passed through read() calls (/proc/self/io rchar).
qint64 bytesRead()
{
    QFile io(QStringLiteral("/proc/self/io"));
    if (!io.open(QIODevice::ReadOnly)) {
        return -1;
    }
    for (const QByteArray &line : io.readAll().split('\n')) {
        if (line.startsWith("rchar:")) {
            return line.mid(6).trimmed().toLongLong();
        }
    }
    return -1;
}

void setModified(const QString &path, qint64 seconds, long nanoseconds)
{
    const timespec times[2] = {{seconds, nanoseconds}, {seconds, nanoseconds}};
    QVERIFY(utimensat(AT_FDCWD, QFile::encodeName(path).constData(), times, 0) == 0);
}

}

class CorpusLocationTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    // A minimal folder that passes the CALD3 checks, with large payloads so
    // any content read would show up in the byte counters.
    QString makeCorpus(const QString &name)
    {
        const QString root = m_dir.filePath(name);
        fixtures::write(root + QStringLiteral("/cald3.data/headwd.skn/config.cft"), "[DAT]\n");
        fixtures::write(root + QStringLiteral("/chrome/cald3.jar"), QByteArray(4 << 20, 'j'));
        fixtures::write(root + QStringLiteral("/cald3.data/fs.skn/CONTENT.tda"), QByteArray(8 << 20, 'c'));
        return root;
    }

private Q_SLOTS:
    void init()
    {
        qunsetenv("CALD_CORPUS");
    }

    void rootValidation()
    {
        const QString root = makeCorpus(QStringLiteral("valid"));
        QCOMPARE(cald::corpusRoot(root + QStringLiteral("/.")), QFileInfo(root).canonicalFilePath());
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::corpusRoot(m_dir.filePath(QStringLiteral("missing"))));
        QFile::remove(makeCorpus(QStringLiteral("nojar")) + QStringLiteral("/chrome/cald3.jar"));
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::corpusRoot(m_dir.filePath(QStringLiteral("nojar"))));
    }

    void discoveryOrder()
    {
        const QString explicitRoot = makeCorpus(QStringLiteral("explicit"));
        const QString environmentRoot = makeCorpus(QStringLiteral("environment"));
        const QString savedRoot = makeCorpus(QStringLiteral("saved"));
        qputenv("CALD_CORPUS", environmentRoot.toUtf8());

        CorpusDiscovery found = cald::discoverCorpus(explicitRoot, savedRoot);
        QCOMPARE(found.source, CorpusDiscovery::Source::Explicit);
        QCOMPARE(found.root, QFileInfo(explicitRoot).canonicalFilePath());

        found = cald::discoverCorpus(QString(), savedRoot);
        QCOMPARE(found.source, CorpusDiscovery::Source::Environment);
        QCOMPARE(found.root, QFileInfo(environmentRoot).canonicalFilePath());

        qunsetenv("CALD_CORPUS");
        found = cald::discoverCorpus(QString(), savedRoot);
        QCOMPARE(found.source, CorpusDiscovery::Source::Saved);
        QCOMPARE(found.root, QFileInfo(savedRoot).canonicalFilePath());

        found = cald::discoverCorpus(QString(), QString());
        QCOMPARE(found.source, CorpusDiscovery::Source::None);
        QVERIFY(found.root.isEmpty());
        QVERIFY(found.problem.isEmpty());
    }

    void unusableFolders()
    {
        const QString missing = m_dir.filePath(QStringLiteral("gone"));
        // An explicit request that cannot be used stops discovery with a reason.
        CorpusDiscovery found = cald::discoverCorpus(missing, makeCorpus(QStringLiteral("fallback")));
        QCOMPARE(found.source, CorpusDiscovery::Source::Explicit);
        QVERIFY(found.root.isEmpty());
        QVERIFY(!found.problem.isEmpty());

        qputenv("CALD_CORPUS", missing.toUtf8());
        found = cald::discoverCorpus(QString(), QString());
        QCOMPARE(found.source, CorpusDiscovery::Source::Environment);
        QVERIFY(found.root.isEmpty());
        qunsetenv("CALD_CORPUS");

        // A saved folder that disappeared sends the user to the chooser.
        found = cald::discoverCorpus(QString(), missing);
        QCOMPARE(found.source, CorpusDiscovery::Source::None);
        QVERIFY(found.root.isEmpty());
        QVERIFY(found.problem.contains(missing));
    }

    void identityTracksMetadata()
    {
        const QString root = makeCorpus(QStringLiteral("identity"));
        const QString content = root + QStringLiteral("/cald3.data/fs.skn/CONTENT.tda");
        setModified(content, 1'700'000'000, 0);
        const QByteArray original = cald::metadataIdentity(root);
        QCOMPARE(original.size(), 64);
        QCOMPARE(cald::metadataIdentity(root), original);

        setModified(content, 1'700'000'000, 1); // one nanosecond later
        const QByteArray touched = cald::metadataIdentity(root);
        QVERIFY(touched != original);
        setModified(content, 1'700'000'000, 0);
        QCOMPARE(cald::metadataIdentity(root), original);

        fixtures::write(root + QStringLiteral("/cald3.data/extra.txt"), "x");
        const QByteArray added = cald::metadataIdentity(root);
        QVERIFY(added != original);
        QFile::remove(root + QStringLiteral("/cald3.data/extra.txt"));
        QCOMPARE(cald::metadataIdentity(root), original);

        QFile file(content);
        QVERIFY(file.resize(file.size() - 1));
        setModified(content, 1'700'000'000, 0);
        QVERIFY(cald::metadataIdentity(root) != original); // same mtime, different size
    }

    void identityReadsNoContents()
    {
        const QString root = makeCorpus(QStringLiteral("noread"));
        const qint64 before = bytesRead();
        QVERIFY(before >= 0);
        const QList<cald::OriginalFile> files = cald::originalFiles(root);
        cald::metadataIdentity(files);
        const qint64 read = bytesRead() - before;
        QCOMPARE(files.size(), 3);
        // The payloads total 12 MiB; listing and stat read none of it.
        QVERIFY2(read < 64 * 1024, qPrintable(QStringLiteral("read %1 bytes").arg(read)));
    }

    void symlinksAreRefused()
    {
        const QString root = makeCorpus(QStringLiteral("symlink"));
        QVERIFY(QFile::link(root + QStringLiteral("/chrome/cald3.jar"), root + QStringLiteral("/chrome/other.jar")));
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::originalFiles(root));
    }

    // With the supplied distribution: the full identity needs only stat.
    void fullCorpus()
    {
        const QString root = qEnvironmentVariable("CALD_TEST_CORPUS");
        if (root.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS to run against the original distribution");
        }
        const qint64 before = bytesRead();
        QElapsedTimer timer;
        timer.start();
        const QList<cald::OriginalFile> files = cald::originalFiles(cald::corpusRoot(root));
        const QByteArray identity = cald::metadataIdentity(files);
        const qint64 elapsed = timer.elapsed();
        QCOMPARE(identity.size(), 64);
        QVERIFY(files.size() >= 1000);
        QVERIFY2(bytesRead() - before < 64 * 1024, "the identity read file contents");
        qInfo("%lld files, identity in %lld ms", qlonglong(files.size()), qlonglong(elapsed));
    }
};

QTEST_GUILESS_MAIN(CorpusLocationTest)
#include "tst_corpuslocation.moc"
