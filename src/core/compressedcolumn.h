#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <memory>

#include "mappedfile.h"

namespace cald {

inline constexpr qint64 MaxBlockBytes = 16 * 1024 * 1024;
inline constexpr qint64 MaxResourceBytes = 64 * 1024 * 1024;

/*
 * A `.tda` column compressed as consecutive zlib streams. The `.tdz` catalog
 * is a sequence of little-endian (uint32 uncompressed length, uint32
 * compressed length) pairs; uncompressed lengths define a virtual byte stream
 * that reads address. Inflated blocks are kept in a per-thread LRU cache
 * (BlockCache), so readers on different threads never contend.
 */
class CompressedColumn
{
public:
    CompressedColumn(const QString &path, const QString &catalogPath);
    ~CompressedColumn();

    qint64 size() const
    {
        return m_size;
    }
    qsizetype blockCount() const
    {
        return m_starts.size();
    }
    const QString &path() const
    {
        return m_file.path();
    }

    // Bytes [start, end) of the uncompressed stream.
    QByteArray read(qint64 start, qint64 end) const;
    // One inflated block (cached).
    QByteArray block(qsizetype index) const;

private:
    struct Block {
        qint64 compressedStart;
        quint32 compressedLength;
        quint32 length;
    };
    QByteArray inflate(qsizetype index) const;

    MappedFile m_file;
    QList<qint64> m_starts; // uncompressed start of each block
    QList<Block> m_blocks;
    qint64 m_size = 0;
    quint64 m_id; // cache key; unique per instance, never reused
};

// Byte budget of the calling thread's inflated-block cache (default 4 MiB;
// the lookup thread raises it).
namespace BlockCache {
void setThreadBudget(qint64 bytes);
qint64 threadBudget();
void clearThread();
}

}
