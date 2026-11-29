#include "oed2source.h"

#include <QDir>
#include <QFileInfo>
#include <QtEndian>

#include "corpuserror.h"

namespace cald {

namespace {

const QString DataName = QStringLiteral("OED2.DAT");
constexpr qint64 IsoSector = 2048;
constexpr qint64 FirstDescriptor = 16;

// Some writers add ";1" or a trailing "." to file identifiers.
QString isoBaseName(QByteArrayView identifier)
{
    QString name = QString::fromLatin1(identifier);
    const qsizetype version = name.indexOf(u';');
    if (version >= 0) {
        name.truncate(version);
    }
    if (name.endsWith(u'.')) {
        name.chop(1);
    }
    return name;
}

bool isIsoImage(const MappedFile &file)
{
    const qint64 start = FirstDescriptor * IsoSector;
    if (file.size() < start + IsoSector) {
        return false;
    }
    return file.bytes(start + 1, start + 6) == QByteArrayView("CD001");
}

// Finds OED2.DAT in the root directory of an ISO 9660 image.
Oed2Location locateInImage(const MappedFile &image)
{
    const QString imagePath = image.path();
    auto fail = [&](const QString &reason) {
        return CorpusError(QStringLiteral("%1 is not an OED2 disc image: %2").arg(imagePath, reason));
    };
    // The primary volume descriptor is the first of type 1 in the set, which
    // ends with type 255.
    qint64 pvd = -1;
    for (qint64 sector = FirstDescriptor; (sector + 1) * IsoSector <= image.size(); ++sector) {
        const QByteArrayView descriptor = image.bytes(sector * IsoSector, (sector + 1) * IsoSector);
        if (descriptor.sliced(1, 5) != QByteArrayView("CD001")) {
            break;
        }
        if (quint8(descriptor[0]) == 1) {
            pvd = sector * IsoSector;
            break;
        }
        if (quint8(descriptor[0]) == 255) {
            break;
        }
    }
    if (pvd < 0) {
        throw fail(QStringLiteral("it has no primary volume descriptor"));
    }
    const QByteArrayView descriptor = image.bytes(pvd, pvd + IsoSector);
    const qint64 blockSize = qFromLittleEndian<quint16>(descriptor.data() + 128);
    if (blockSize != 512 && blockSize != 1024 && blockSize != 2048) {
        throw fail(QStringLiteral("unsupported logical block size %1").arg(blockSize));
    }
    const QByteArrayView root = descriptor.sliced(156, 34);
    const qint64 rootStart = qint64(qFromLittleEndian<quint32>(root.data() + 2)) * blockSize;
    const qint64 rootSize = qFromLittleEndian<quint32>(root.data() + 10);
    if (rootStart + rootSize > image.size()) {
        throw fail(QStringLiteral("its root directory lies outside the image"));
    }
    const QByteArrayView directory = image.bytes(rootStart, rootStart + rootSize);
    qint64 at = 0;
    while (at < directory.size()) {
        const qint64 length = quint8(directory[at]);
        if (length == 0) {
            // Records do not cross sector boundaries; the rest of this one is padding.
            at = (at / IsoSector + 1) * IsoSector;
            continue;
        }
        if (length < 34 || at + length > directory.size()) {
            throw fail(QStringLiteral("malformed root directory record at offset %1").arg(rootStart + at));
        }
        const QByteArrayView record = directory.sliced(at, length);
        at += length;
        const quint8 flags = quint8(record[25]);
        const qsizetype nameLength = quint8(record[32]);
        if (33 + nameLength > record.size() || (flags & 0x02)) {
            continue; // directories, including "." and ".."
        }
        if (isoBaseName(record.sliced(33, nameLength)).compare(DataName, Qt::CaseInsensitive) != 0) {
            continue;
        }
        if (flags & 0x80) {
            throw fail(QStringLiteral("OED2.DAT is recorded in several extents, which is not supported"));
        }
        if (record[26] != 0 || record[27] != 0) {
            throw fail(QStringLiteral("OED2.DAT is interleaved, which is not supported"));
        }
        Oed2Location location;
        location.form = Oed2Location::Form::DiscImage;
        location.path = imagePath;
        location.offset = qint64(qFromLittleEndian<quint32>(record.data() + 2)) * blockSize;
        location.size = qFromLittleEndian<quint32>(record.data() + 10);
        if (location.offset > image.size() || location.size > image.size() - location.offset) {
            throw CorpusError(QStringLiteral("OED2.DAT in %1 is truncated: it needs %2 bytes at offset %3, the image has %4. "
                                             "Copy the disc image again.")
                                  .arg(imagePath)
                                  .arg(location.size)
                                  .arg(location.offset)
                                  .arg(image.size()));
        }
        location.label = QStringLiteral("OED2.DAT in %1").arg(imagePath);
        return location;
    }
    throw fail(QStringLiteral("OED2.DAT is missing from its root directory"));
}

Oed2Location locateInFolder(const QString &folder)
{
    const QDir dir(folder);
    for (const QString &entry : dir.entryList(QDir::Files | QDir::Hidden | QDir::System)) {
        if (entry.compare(DataName, Qt::CaseInsensitive) != 0) {
            continue;
        }
        const QString file = containedPath(folder, dir.filePath(entry));
        Oed2Location location;
        location.form = Oed2Location::Form::Folder;
        location.path = file;
        location.size = QFileInfo(file).size();
        location.label = file;
        return location;
    }
    throw CorpusError(
        QStringLiteral("%1 has no OED2.DAT. Select the OED2 disc, its disc image, or the OED2.DAT file.").arg(folder));
}

}

Oed2Location locateOed2(const QString &path)
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (canonical.isEmpty()) {
        throw CorpusError(QStringLiteral("%1 does not exist. Select the OED2 disc, its disc image, or the OED2.DAT file.").arg(path));
    }
    const QFileInfo info(canonical);
    if (info.isDir()) {
        return locateInFolder(canonical);
    }
    if (!info.isFile()) {
        throw CorpusError(QStringLiteral("%1 is not a file or folder.").arg(path));
    }
    const MappedFile file(canonical);
    if (isIsoImage(file)) {
        return locateInImage(file);
    }
    Oed2Location location;
    location.form = Oed2Location::Form::DataFile;
    location.path = canonical;
    location.size = file.size();
    location.label = canonical;
    return location;
}

std::shared_ptr<const MappedRegion> mapOed2(const Oed2Location &location)
{
    auto file = std::make_shared<const MappedFile>(location.path);
    return std::make_shared<const MappedRegion>(std::move(file), location.offset, location.size, location.label);
}

Oed2Discovery discoverOed2(const QString &explicitPath, const QString &savedPath)
{
    Oed2Discovery result;
    auto attempt = [&](const QString &path, Oed2Discovery::Source source) {
        result.source = source;
        try {
            result.location = locateOed2(path);
            result.problem.clear();
            return true;
        } catch (const CorpusError &error) {
            result.location = {};
            result.problem = error.message();
            return false;
        }
    };
    if (!explicitPath.isEmpty()) {
        attempt(explicitPath, Oed2Discovery::Source::Explicit);
        return result;
    }
    const QString environment = qEnvironmentVariable("CALD_OED");
    if (!environment.isEmpty()) {
        attempt(environment, Oed2Discovery::Source::Environment);
        return result;
    }
    if (!savedPath.isEmpty() && attempt(savedPath, Oed2Discovery::Source::Saved)) {
        return result;
    }
    result.source = Oed2Discovery::Source::None;
    result.location = {};
    return result;
}

}
