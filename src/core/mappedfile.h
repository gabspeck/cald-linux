#pragma once

#include <QByteArrayView>
#include <QFile>
#include <QString>

#include <memory>

#include "residentmemory.h"

namespace cald {

// Canonical path of `path`, which must exist and resolve (after symlinks)
// inside `root`; throws CorpusError otherwise.
QString containedPath(const QString &root, const QString &path);

// A read-only memory map of a whole file. Empty files map to an empty view.
class MappedFile
{
public:
    explicit MappedFile(const QString &path);
    ~MappedFile();
    MappedFile(const MappedFile &) = delete;
    MappedFile &operator=(const MappedFile &) = delete;

    qint64 size() const
    {
        return m_size;
    }
    const QString &path() const
    {
        return m_path;
    }
    // Throws CorpusError for a range outside the file.
    QByteArrayView bytes(qint64 start, qint64 end) const;
    QByteArrayView all() const
    {
        return {reinterpret_cast<const char *>(m_data), qsizetype(m_size)};
    }

private:
    QString m_path;
    std::unique_ptr<QFile> m_file;
    const uchar *m_data = nullptr;
    qint64 m_size = 0;
    ReleasableMapping m_release; // destroyed before the map
};

/*
 * A byte range of a mapped file, addressed from its own start: a file stored
 * inside another file, such as OED2.DAT inside the disc image. Reads are
 * checked against the range, never only against the containing file.
 */
class MappedRegion
{
public:
    // Throws CorpusError when [offset, offset + size) is outside the file.
    // `label` names the region in error messages.
    MappedRegion(std::shared_ptr<const MappedFile> file, qint64 offset, qint64 size, const QString &label);

    qint64 size() const
    {
        return m_size;
    }
    const QString &label() const
    {
        return m_label;
    }
    // [start, end) relative to the region; throws CorpusError outside it.
    QByteArrayView bytes(qint64 start, qint64 end) const;

private:
    std::shared_ptr<const MappedFile> m_file;
    qint64 m_offset;
    qint64 m_size;
    QString m_label;
};

}
