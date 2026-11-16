#include <QTemporaryDir>
#include <QTest>

#include "corpus.h"
#include "corpuserror.h"
#include "fixtures.h"
#include "virtualfiles.h"

using cald::CorpusError;
using cald::VirtualFiles;

// Synthetic virtual file systems: directory resolution, payload separators,
// and refusal of unsafe paths and files outside the corpus.
class VirtualFilesTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    QString writeCollection(const QString &name, const QList<std::pair<QByteArray, int>> &dirs,
                            const QList<std::tuple<QByteArray, int, QByteArray>> &files)
    {
        const QString root = m_dir.filePath(name);
        fixtures::writeCorpusMarkers(root);
        fixtures::writeCollection(root, name, dirs, files);
        return root;
    }

private Q_SLOTS:
    void pathsAndPayloads()
    {
        const QString root = writeCollection(QStringLiteral("good"), {{"", 0}, {"a", 0}, {"b", 1}, {"", 1}},
                                             {{"top.xml", 0, fixtures::raw("<x/>\0")}, {"bin.mp3", 2, fixtures::raw("\x01\0\x02\0")},
                                              {"same.htm", 3, fixtures::raw("in a\0")}});
        cald::Corpus corpus(root);
        const VirtualFiles &files = corpus.collection(QStringLiteral("good"));
        QCOMPARE(files.filePath(0), QStringLiteral("top.xml"));
        QCOMPARE(files.filePath(1), QStringLiteral("a/b/bin.mp3"));
        QCOMPARE(files.filePath(2), QStringLiteral("a/same.htm")); // an empty directory name adds no segment
        QCOMPARE(corpus.read(QStringLiteral("good"), QStringLiteral("top.xml")), QByteArray("<x/>"));
        // Only the final separator is removed; the payload's own zero stays.
        QCOMPARE(corpus.read(QStringLiteral("good"), QStringLiteral("a/b/bin.mp3")), QByteArray("\x01\0\x02", 3));
        QCOMPARE(files.contentRange(1), std::make_pair(qint64(5), qint64(8)));
    }

    void missingSeparator()
    {
        const QString root = writeCollection(QStringLiteral("nosep"), {{"", 0}}, {{"a.xml", 0, "<a/>"}, {"b.xml", 0, fixtures::raw("<b/>\0")}});
        cald::Corpus corpus(root);
        QVERIFY_THROWS_EXCEPTION(CorpusError, corpus.read(QStringLiteral("nosep"), QStringLiteral("a.xml")));
    }

    void directoryCycle()
    {
        const QString root = writeCollection(QStringLiteral("cycle"), {{"", 0}, {"x", 2}, {"y", 1}}, {{"a.xml", 1, fixtures::raw("a\0")}});
        cald::Corpus corpus(root);
        QVERIFY_THROWS_EXCEPTION(CorpusError, corpus.collection(QStringLiteral("cycle")));
    }

    void unsafeDirectoryName()
    {
        const QString root = writeCollection(QStringLiteral("dotdot"), {{"", 0}, {"..", 0}}, {{"a.xml", 1, fixtures::raw("a\0")}});
        cald::Corpus corpus(root);
        QVERIFY_THROWS_EXCEPTION(CorpusError, corpus.collection(QStringLiteral("dotdot")));
    }

    void duplicatePaths()
    {
        const QString root = writeCollection(QStringLiteral("dup"), {{"", 0}}, {{"a.xml", 0, fixtures::raw("a\0")}, {"a.xml", 0, fixtures::raw("b\0")}});
        cald::Corpus corpus(root);
        QVERIFY_THROWS_EXCEPTION(CorpusError, corpus.collection(QStringLiteral("dup")).pathMap());
    }

    void escapeIsRefused()
    {
        // The content archive is a symlink out of the corpus root.
        const QString root = writeCollection(QStringLiteral("escape"), {{"", 0}}, {{"a.xml", 0, fixtures::raw("a\0")}});
        QTemporaryDir outside;
        const QString content = root + QStringLiteral("/cald3.data/escape.skn/files.skn/CONTENT.tda");
        QVERIFY(QFile::rename(content, outside.filePath(QStringLiteral("CONTENT.tda"))));
        QVERIFY(QFile::link(outside.filePath(QStringLiteral("CONTENT.tda")), content));
        cald::Corpus corpus(root);
        QVERIFY_THROWS_EXCEPTION(CorpusError, corpus.read(QStringLiteral("escape"), QStringLiteral("a.xml")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, corpus.read(QStringLiteral("escape"), QStringLiteral("../../escape.skn/a.xml")));
    }

    void notACorpus()
    {
        QVERIFY_THROWS_EXCEPTION(CorpusError, cald::Corpus(m_dir.path()));
    }
};

QTEST_GUILESS_MAIN(VirtualFilesTest)
#include "tst_virtualfiles.moc"
