#include "mappedfile.h"

#include <QDir>
#include <QFileInfo>

#include "corpuserror.h"

namespace cald {

QString containedPath(const QString &root, const QString &path)
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (canonical.isEmpty()) {
        throw CorpusError(QStringLiteral("Missing corpus file %1; restore it from the original distribution").arg(path));
    }
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    if (canonicalRoot.isEmpty() || (canonical != canonicalRoot && !canonical.startsWith(canonicalRoot + u'/'))) {
        throw CorpusError(QStringLiteral("Resource escapes corpus: %1").arg(path));
    }
    return canonical;
}

MappedFile::MappedFile(const QString &path)
    : m_path(path)
    , m_file(std::make_unique<QFile>(path))
{
    if (!m_file->open(QIODevice::ReadOnly)) {
        throw CorpusError(QStringLiteral("Cannot read %1: %2").arg(path, m_file->errorString()));
    }
    m_size = m_file->size();
    if (m_size > 0) {
        m_data = m_file->map(0, m_size);
        if (!m_data) {
            throw CorpusError(QStringLiteral("Cannot map %1: %2").arg(path, m_file->errorString()));
        }
        m_release.reset(m_data, std::size_t(m_size));
    }
}

MappedFile::~MappedFile() = default;

QByteArrayView MappedFile::bytes(qint64 start, qint64 end) const
{
    if (start < 0 || start > end || end > m_size) {
        throw CorpusError(QStringLiteral("Out-of-bounds read in %1: %2:%3").arg(m_path).arg(start).arg(end));
    }
    return {reinterpret_cast<const char *>(m_data + start), qsizetype(end - start)};
}

MappedRegion::MappedRegion(std::shared_ptr<const MappedFile> file, qint64 offset, qint64 size, const QString &label)
    : m_file(std::move(file))
    , m_offset(offset)
    , m_size(size)
    , m_label(label)
{
    if (offset < 0 || size < 0 || offset > m_file->size() || size > m_file->size() - offset) {
        throw CorpusError(QStringLiteral("%1 lies outside %2: %3 bytes at offset %4, file has %5 bytes")
                              .arg(label, m_file->path())
                              .arg(size)
                              .arg(offset)
                              .arg(m_file->size()));
    }
}

QByteArrayView MappedRegion::bytes(qint64 start, qint64 end) const
{
    if (start < 0 || start > end || end > m_size) {
        throw CorpusError(QStringLiteral("Out-of-bounds read in %1: %2:%3").arg(m_label).arg(start).arg(end));
    }
    return m_file->bytes(m_offset + start, m_offset + end);
}

}
