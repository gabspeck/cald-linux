#include "compressedcolumn.h"

#include <QFile>
#include <QtEndian>

#include <algorithm>

#include <zlib.h>

#include "blockcache.h"
#include "corpuserror.h"

namespace cald {

CompressedColumn::CompressedColumn(const QString &path, const QString &catalogPath)
    : m_file(path)
    , m_id(BlockCache::newSourceId())
{
    QFile catalog(catalogPath);
    if (!catalog.open(QIODevice::ReadOnly)) {
        throw CorpusError(QStringLiteral("Cannot read compressed catalog %1: %2").arg(catalogPath, catalog.errorString()));
    }
    const QByteArray raw = catalog.readAll();
    if (raw.size() % 8) {
        throw CorpusError(QStringLiteral("Invalid compressed catalog %1: size is not a multiple of 8").arg(catalogPath));
    }
    const qsizetype count = raw.size() / 8;
    m_starts.reserve(count);
    m_blocks.reserve(count);
    qint64 compressed = 0;
    for (qsizetype i = 0; i < count; ++i) {
        const quint32 length = qFromLittleEndian<quint32>(raw.constData() + i * 8);
        const quint32 compressedLength = qFromLittleEndian<quint32>(raw.constData() + i * 8 + 4);
        if (length == 0 || length > MaxBlockBytes || compressedLength == 0) {
            throw CorpusError(QStringLiteral("Invalid compressed block lengths in %1, block %2").arg(catalogPath).arg(i));
        }
        m_starts.append(m_size);
        m_blocks.append({compressed, compressedLength, length});
        compressed += compressedLength;
        m_size += length;
    }
    if (compressed != m_file.size()) {
        throw CorpusError(QStringLiteral("Truncated or overlong content archive %1: catalog describes %2 bytes, file has %3")
                              .arg(path)
                              .arg(compressed)
                              .arg(m_file.size()));
    }
}

CompressedColumn::~CompressedColumn() = default;

QByteArray CompressedColumn::inflate(qsizetype index) const
{
    const Block &block = m_blocks.at(index);
    const QByteArrayView input = m_file.bytes(block.compressedStart, block.compressedStart + block.compressedLength);
    QByteArray output(qsizetype(block.length), Qt::Uninitialized);
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK) {
        throw CorpusError(QStringLiteral("Cannot initialize zlib for %1").arg(path()));
    }
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.data()));
    stream.avail_in = uInt(input.size());
    stream.next_out = reinterpret_cast<Bytef *>(output.data());
    stream.avail_out = uInt(output.size());
    const int status = ::inflate(&stream, Z_FINISH);
    // The stream must end exactly at the block's compressed and uncompressed
    // lengths: no missing output, no extra input.
    const bool exact = status == Z_STREAM_END && stream.avail_out == 0 && stream.avail_in == 0;
    const QString message = stream.msg ? QString::fromLatin1(stream.msg) : QString();
    inflateEnd(&stream);
    if (!exact) {
        if (status == Z_STREAM_END || status == Z_BUF_ERROR || status == Z_OK) {
            throw CorpusError(QStringLiteral("Decompressed length mismatch in %1, block %2").arg(path()).arg(index));
        }
        throw CorpusError(QStringLiteral("Invalid zlib block %1 in %2: %3").arg(index).arg(path(), message));
    }
    return output;
}

QByteArray CompressedColumn::block(qsizetype index) const
{
    if (index < 0 || index >= m_blocks.size()) {
        throw CorpusError(QStringLiteral("Invalid block %1 in %2").arg(index).arg(path()));
    }
    QByteArray value = BlockCache::find(m_id, index);
    if (value.isNull()) {
        value = inflate(index);
        BlockCache::insert(m_id, index, value);
    }
    return value;
}

QByteArray CompressedColumn::read(qint64 start, qint64 end) const
{
    if (start < 0 || start > end || end > m_size || end - start > MaxResourceBytes) {
        throw CorpusError(QStringLiteral("Invalid content range in %1: %2:%3").arg(path()).arg(start).arg(end));
    }
    if (start == end) {
        return QByteArray("");
    }
    qsizetype first = std::upper_bound(m_starts.cbegin(), m_starts.cend(), start) - m_starts.cbegin() - 1;
    // A range inside one block is a slice of the cached block, no copy of the rest.
    if (end <= m_starts.at(first) + m_blocks.at(first).length) {
        const qint64 offset = m_starts.at(first);
        return block(first).mid(qsizetype(start - offset), qsizetype(end - start));
    }
    QByteArray result;
    result.reserve(qsizetype(end - start));
    for (qsizetype i = first; i < m_blocks.size() && m_starts.at(i) < end; ++i) {
        const QByteArray data = block(i);
        const qint64 offset = m_starts.at(i);
        const qint64 from = qMax<qint64>(0, start - offset);
        const qint64 to = qMin<qint64>(data.size(), end - offset);
        result.append(data.constData() + from, qsizetype(to - from));
    }
    return result;
}

}
