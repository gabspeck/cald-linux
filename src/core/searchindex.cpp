#include "searchindex.h"

#include <QJsonDocument>

#include <cstring>
#include <vector>

#include <zlib.h>

namespace cald {

using namespace index;

namespace {

// LEB128; `at` advances. Throws on data that runs past `end`.
quint64 readVarint(const uchar *&at, const uchar *end)
{
    quint64 value = 0;
    int shift = 0;
    while (at < end && shift < 64) {
        const uchar byte = *at++;
        value |= quint64(byte & 0x7f) << shift;
        if (!(byte & 0x80)) {
            return value;
        }
        shift += 7;
    }
    throw IndexError(QStringLiteral("Damaged posting data in the search index; rebuild it"));
}

int compareBytes(QByteArrayView a, QByteArrayView b)
{
    const int c = std::memcmp(a.data(), b.data(), size_t(qMin(a.size(), b.size())));
    return c != 0 ? c : (a.size() < b.size() ? -1 : a.size() > b.size() ? 1 : 0);
}

}

QString searchCollectionName(SearchCollection collection)
{
    switch (collection) {
    case Dictionary:
        return QStringLiteral("fs");
    case Advanced:
        return QStringLiteral("as");
    case Smart:
        return QStringLiteral("st");
    case OedForms:
        return QStringLiteral("oed_forms");
    case OedText:
        return QStringLiteral("oed_text");
    default:
        return {};
    }
}

std::unique_ptr<SearchIndex> SearchIndex::open(const QString &path, const QByteArray &expectedIdentity, bool verifyChecksums, IndexKind kind)
{
    std::unique_ptr<SearchIndex> index(new SearchIndex);
    index->m_path = path;
    index->m_file = std::make_unique<QFile>(path);
    if (!index->m_file->open(QIODevice::ReadOnly)) {
        throw IndexError(QStringLiteral("Cannot open search index %1: %2").arg(path, index->m_file->errorString()));
    }
    index->m_size = index->m_file->size();
    if (index->m_size < qint64(sizeof(Header))) {
        throw IndexError(QStringLiteral("Search index %1 is truncated").arg(path));
    }
    index->m_data = index->m_file->map(0, index->m_size);
    if (!index->m_data) {
        throw IndexError(QStringLiteral("Cannot map search index %1: %2").arg(path, index->m_file->errorString()));
    }
    const auto *header = reinterpret_cast<const Header *>(index->m_data);
    const bool cald = std::memcmp(header->magic, Magic, sizeof(Magic)) == 0;
    const bool oed = std::memcmp(header->magic, OedMagic, sizeof(OedMagic)) == 0;
    if (!cald && !oed) {
        throw IndexError(QStringLiteral("%1 is not a search index").arg(path));
    }
    if (oed != (kind == IndexKind::Oed2)) {
        throw IndexError(oed ? QStringLiteral("%1 is an OED2 search index, not a CALD3 one").arg(path)
                             : QStringLiteral("%1 is a CALD3 search index, not an OED2 one").arg(path));
    }
    index->m_kind = kind;
    const quint32 expectedVersion = oed ? OedFormatVersion : FormatVersion;
    if (header->version != expectedVersion || header->byteOrder != ByteOrderMark) {
        throw IndexError(QStringLiteral("Search index %1 has format %2; this version needs %3").arg(path).arg(header->version).arg(expectedVersion));
    }
    if (header->fileSize != quint64(index->m_size)) {
        throw IndexError(QStringLiteral("Search index %1 is truncated or overlong").arg(path));
    }
    const quint64 tableEnd = sizeof(Header) + quint64(header->sectionCount) * sizeof(SectionEntry);
    if (tableEnd > quint64(index->m_size)) {
        throw IndexError(QStringLiteral("Search index %1 has a damaged section table").arg(path));
    }
    index->m_header = header;
    index->m_release.reset(index->m_data, std::size_t(index->m_size));
    index->m_sections = {reinterpret_cast<const SectionEntry *>(index->m_data + sizeof(Header)), header->sectionCount};
    for (const SectionEntry &entry : index->m_sections) {
        if (entry.offset < tableEnd || entry.offset % 8 || entry.offset > quint64(index->m_size) || entry.length > quint64(index->m_size) - entry.offset) {
            throw IndexError(QStringLiteral("Search index %1 has a section outside the file").arg(path));
        }
        if (verifyChecksums) {
            uLong crc = crc32(0, nullptr, 0);
            for (quint64 done = 0; done < entry.length;) {
                const uInt chunk = uInt(qMin<quint64>(entry.length - done, 1u << 30));
                crc = crc32(crc, index->m_data + entry.offset + done, chunk);
                done += chunk;
            }
            if (quint32(crc) != entry.crc32) {
                throw IndexError(QStringLiteral("Search index %1 is damaged (section %2 checksum)").arg(path).arg(entry.id, 0, 16));
            }
        }
    }
    if (!expectedIdentity.isEmpty() && index->metadataIdentity() != expectedIdentity) {
        throw IndexError(QStringLiteral("Search index %1 was built for a different corpus").arg(path));
    }
    return index;
}

SearchIndex::~SearchIndex() = default;

QByteArray SearchIndex::metadataIdentity() const
{
    return QByteArray(m_header->metadataIdentity, sizeof(m_header->metadataIdentity));
}

QByteArray SearchIndex::contentHash() const
{
    return QByteArray(m_header->contentHash, sizeof(m_header->contentHash));
}

QJsonObject SearchIndex::counts() const
{
    return QJsonDocument::fromJson(section(Counts).toByteArray()).object();
}

QByteArrayView SearchIndex::section(quint32 id) const
{
    for (const SectionEntry &entry : m_sections) {
        if (entry.id == id) {
            return {reinterpret_cast<const char *>(m_data + entry.offset), qsizetype(entry.length)};
        }
    }
    throw IndexError(QStringLiteral("Search index %1 lacks section %2; rebuild it").arg(m_path).arg(id, 0, 16));
}

template<typename T>
std::span<const T> SearchIndex::array(quint32 id) const
{
    const QByteArrayView bytes = section(id);
    if (bytes.size() % sizeof(T)) {
        throw IndexError(QStringLiteral("Search index %1 has a damaged section %2").arg(m_path).arg(id, 0, 16));
    }
    return {reinterpret_cast<const T *>(bytes.data()), size_t(bytes.size()) / sizeof(T)};
}

QByteArrayView SearchIndex::bytes(StrRef ref) const
{
    const QByteArrayView pool = section(Strings);
    if (quint64(ref.offset) + ref.length > quint64(pool.size())) {
        throw IndexError(QStringLiteral("Search index %1 has a string outside its pool").arg(m_path));
    }
    return pool.sliced(ref.offset, ref.length);
}

QString SearchIndex::string(StrRef ref) const
{
    return QString::fromUtf8(bytes(ref));
}

std::span<const HeadwordRecord> SearchIndex::headwords() const
{
    return array<HeadwordRecord>(Headwords);
}

std::span<const quint32> SearchIndex::headwordOrder() const
{
    return array<quint32>(HeadwordOrder);
}

std::span<const EntryRecord> SearchIndex::entries() const
{
    return array<EntryRecord>(Entries);
}

std::span<const AnchorRecord> SearchIndex::anchors() const
{
    return array<AnchorRecord>(Anchors);
}

std::span<const SourceUrlRecord> SearchIndex::sourceUrls() const
{
    return array<SourceUrlRecord>(SourceUrls);
}

quint32 SearchIndex::findAnchor(QByteArrayView id) const
{
    const auto all = anchors();
    const auto it = std::lower_bound(all.begin(), all.end(), id, [this](const AnchorRecord &a, QByteArrayView key) {
        return compareBytes(bytes(a.id), key) < 0;
    });
    if (it != all.end() && compareBytes(bytes(it->id), id) == 0) {
        return quint32(it - all.begin());
    }
    return NoEntry;
}

std::span<const ArlRecord> SearchIndex::records(SearchCollection collection) const
{
    return array<ArlRecord>(Records + collection);
}

std::span<const VocabularyKey> SearchIndex::vocabulary(SearchCollection collection) const
{
    return array<VocabularyKey>(Vocabulary + collection);
}

std::span<const quint32> SearchIndex::tokenRows(SearchCollection collection) const
{
    return array<quint32>(TokenRows + collection);
}

quint32 SearchIndex::tokenCount(SearchCollection collection) const
{
    return quint32(array<quint64>(PostingOffsets + collection).size() - 1);
}

void SearchIndex::forEachPosting(SearchCollection collection, quint32 token, const std::function<void(const Posting &)> &visit) const
{
    const auto offsets = array<quint64>(PostingOffsets + collection);
    const QByteArrayView data = section(PostingData + collection);
    if (token + 1 >= offsets.size() || offsets[token] > offsets[token + 1] || offsets[token + 1] > quint64(data.size())) {
        throw IndexError(QStringLiteral("Damaged posting offsets in the search index; rebuild it"));
    }
    const auto *at = reinterpret_cast<const uchar *>(data.data()) + offsets[token];
    const auto *end = reinterpret_cast<const uchar *>(data.data()) + offsets[token + 1];
    thread_local std::vector<quint32> positions;
    const quint64 occurrences = readVarint(at, end);
    // OED2 postings store each record as the difference from the previous one.
    const bool delta = m_kind == IndexKind::Oed2;
    quint32 record = 0;
    for (quint64 i = 0; i < occurrences; ++i) {
        record = delta ? record + quint32(readVarint(at, end)) : quint32(readVarint(at, end));
        const quint32 structure = quint32(readVarint(at, end));
        const quint64 count = readVarint(at, end);
        positions.resize(size_t(count));
        quint32 position = 0;
        for (quint64 p = 0; p < count; ++p) {
            position += quint32(readVarint(at, end));
            positions[size_t(p)] = position;
        }
        visit({record, structure, std::span<const quint32>(positions.data(), positions.size())});
    }
}

std::span<const OedEntryRecord> SearchIndex::oedEntries() const
{
    return array<OedEntryRecord>(OedEntries);
}

std::span<const OedSenseRecord> SearchIndex::oedSenses() const
{
    return array<OedSenseRecord>(OedSenses);
}

std::span<const quint32> SearchIndex::oedHeadwordEntries() const
{
    return array<quint32>(OedHeadwordEntries);
}

std::span<const OedLinkRecord> SearchIndex::oedLinks() const
{
    return array<OedLinkRecord>(OedLinks);
}

qint64 SearchIndex::fileCount(int resourceCollection) const
{
    return qint64(array<StrRef>(PathStrings + quint32(resourceCollection)).size());
}

QString SearchIndex::filePath(int resourceCollection, qint64 row) const
{
    const auto paths = array<StrRef>(PathStrings + quint32(resourceCollection));
    return row >= 0 && row < qint64(paths.size()) ? string(paths[size_t(row)]) : QString();
}

qint64 SearchIndex::findPath(int resourceCollection, QStringView path) const
{
    const QByteArrayView table = section(PathTable + quint32(resourceCollection));
    const auto paths = array<StrRef>(PathStrings + quint32(resourceCollection));
    if (table.size() < qsizetype(sizeof(PathTableHeader))) {
        throw IndexError(QStringLiteral("Damaged path table in the search index; rebuild it"));
    }
    const auto *header = reinterpret_cast<const PathTableHeader *>(table.data());
    const auto *slots = reinterpret_cast<const quint32 *>(table.data() + sizeof(PathTableHeader));
    if (header->capacity == 0 || (header->capacity & (header->capacity - 1))
        || qsizetype(sizeof(PathTableHeader) + header->capacity * sizeof(quint32)) > table.size()) {
        throw IndexError(QStringLiteral("Damaged path table in the search index; rebuild it"));
    }
    const QByteArray key = path.toUtf8();
    const quint32 mask = header->capacity - 1;
    for (quint64 slot = pathHash(key.constData(), size_t(key.size())) & mask;; slot = (slot + 1) & mask) {
        const quint32 value = slots[slot];
        if (value == 0) {
            return -1;
        }
        const quint32 row = value - 1;
        if (row < paths.size() && bytes(paths[row]) == QByteArrayView(key)) {
            return row;
        }
    }
}

}
