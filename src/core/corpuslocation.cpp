#include "corpuslocation.h"

#include <QCryptographicHash>
#include <QDirIterator>
#include <QFileInfo>

#include <sys/stat.h>

#include "corpuserror.h"
#include "mappedfile.h"

namespace cald {

QString corpusRoot(const QString &path)
{
    const QString root = QFileInfo(path).canonicalFilePath();
    if (root.isEmpty() || !QFileInfo(root).isDir()) {
        throw CorpusError(QStringLiteral("%1 does not exist or is not a folder. Select the CALD3 folder that contains cald3.data and chrome.")
                              .arg(path));
    }
    for (const QString relative : {QStringLiteral("cald3.data/headwd.skn/config.cft"), QStringLiteral("chrome/cald3.jar")}) {
        QString file;
        try {
            file = containedPath(root, root + u'/' + relative);
        } catch (const CorpusError &) {
            file.clear();
        }
        if (file.isEmpty() || !QFileInfo(file).isFile()) {
            throw CorpusError(QStringLiteral("%1 is not a CALD3 folder: %2 is missing. Select the folder that contains cald3.data and chrome.")
                                  .arg(root, relative));
        }
    }
    return root;
}

CorpusDiscovery discoverCorpus(const QString &explicitPath, const QString &savedPath)
{
    CorpusDiscovery result;
    auto attempt = [&](const QString &path, CorpusDiscovery::Source source) {
        result.source = source;
        try {
            result.root = corpusRoot(path);
            result.problem.clear();
            return true;
        } catch (const CorpusError &error) {
            result.root.clear();
            result.problem = error.message();
            return false;
        }
    };
    if (!explicitPath.isEmpty()) {
        attempt(explicitPath, CorpusDiscovery::Source::Explicit);
        return result;
    }
    const QString environment = qEnvironmentVariable("CALD_CORPUS");
    if (!environment.isEmpty()) {
        attempt(environment, CorpusDiscovery::Source::Environment);
        return result;
    }
    if (!savedPath.isEmpty() && attempt(savedPath, CorpusDiscovery::Source::Saved)) {
        return result;
    }
    // Nothing usable: the window asks for a folder. A skipped saved folder
    // keeps its explanation in `problem`.
    result.source = CorpusDiscovery::Source::None;
    result.root.clear();
    return result;
}

QList<OriginalFile> originalFiles(const QString &root)
{
    QList<OriginalFile> files;
    QDirIterator it(root, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    const qsizetype prefix = root.size() + 1;
    while (it.hasNext()) {
        const QString path = it.next();
        struct stat info{};
        if (lstat(QFile::encodeName(path).constData(), &info) != 0) {
            throw CorpusError(QStringLiteral("Cannot inspect %1").arg(path));
        }
        if (S_ISLNK(info.st_mode)) {
            throw CorpusError(QStringLiteral("The CALD3 folder contains a symbolic link, %1; replace it with the original file").arg(path.mid(prefix)));
        }
        if (S_ISREG(info.st_mode)) {
            files.append({path.mid(prefix), qint64(info.st_size), qint64(info.st_mtim.tv_sec) * 1'000'000'000 + info.st_mtim.tv_nsec});
        }
    }
    std::sort(files.begin(), files.end(), [](const OriginalFile &a, const OriginalFile &b) { return a.relativePath < b.relativePath; });
    return files;
}

QByteArray metadataIdentity(const QList<OriginalFile> &files)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const OriginalFile &file : files) {
        hash.addData(file.relativePath.toUtf8());
        hash.addData(QByteArrayView("\0", 1));
        hash.addData(QByteArray(QByteArray::number(file.size) + '\0' + QByteArray::number(file.modifiedNs) + '\n'));
    }
    return hash.result().toHex();
}

QByteArray metadataIdentity(const QString &root)
{
    return metadataIdentity(originalFiles(root));
}

}
