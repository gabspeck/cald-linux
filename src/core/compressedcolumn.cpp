#include "compressedcolumn.h"

#include <QFile>
#include <QHash>
#include <QtEndian>

#include <atomic>
#include <list>

#include <zlib.h>

#include "corpuserror.h"

namespace cald {

namespace {

std::atomic<quint64> nextColumnId{1};

struct CacheKey {
    quint64 column;
    qsizetype block;
    bool operator==(const CacheKey &) const = default;
};

size_t qHash(const CacheKey &key, size_t seed = 0)
{
    return qHashMulti(seed, key.column, key.block);
}

// LRU of inflated blocks for one thread. Entries of destroyed columns are
// never hit again (ids are not reused) and age out.
class ThreadCache
{
public:
    QByteArray find(const CacheKey &key)
    {
        const auto it = m_index.constFind(key);
        if (it == m_index.cend()) {
            return {};
        }
        m_order.splice(m_order.begin(), m_order, it.value());
        return it.value()->second;
    }

    void insert(const CacheKey &key, const QByteArray &value)
    {
        if (value.size() > m_budget) {
            return;
        }
        trim(m_budget - value.size());
        m_order.emplace_front(key, value);
        m_index.insert(key, m_order.begin());
        m_bytes += value.size();
    }

    void trim(qint64 limit)
    {
        while (!m_order.empty() && m_bytes > limit) {
            m_bytes -= m_order.back().second.size();
            m_index.remove(m_order.back().first);
            m_order.pop_back();
        }
    }

    void clear()
    {
        m_order.clear();
        m_index.clear();
        m_bytes = 0;
    }

    qint64 m_budget = 4 * 1024 * 1024;

private:
    std::list<std::pair<CacheKey, QByteArray>> m_order;
    QHash<CacheKey, std::list<std::pair<CacheKey, QByteArray>>::iterator> m_index;
    qint64 m_bytes = 0;
};

ThreadCache &threadCache()
{
    thread_local ThreadCache cache;
    return cache;
}

}

namespace BlockCache {
void setThreadBudget(qint64 bytes)
{
    threadCache().m_budget = bytes;
    threadCache().trim(bytes);
}
qint64 threadBudget()
{
    return threadCache().m_budget;
}
void clearThread()
{
    threadCache().clear();
}
}

CompressedColumn::CompressedColumn(const QString &path, const QString &catalogPath)
    : m_file(path)
    , m_id(nextColumnId.fetch_add(1))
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
    ThreadCache &cache = threadCache();
    const CacheKey key{m_id, index};
    QByteArray value = cache.find(key);
    if (value.isNull()) {
        value = inflate(index);
        cache.insert(key, value);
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
