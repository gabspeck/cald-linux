#pragma once

#include <QtGlobal>

#include <cstddef>

/*
 * The search index file (.cidx): one read-only file per corpus, memory-mapped
 * and read in place. All integers are little-endian; sections start at
 * 8-byte boundaries. Text is UTF-8 in the string pool, referenced by StrRef.
 *
 *   Header
 *   SectionEntry[sectionCount]
 *   sections...
 *
 * Every array below is a plain array of fixed-size elements, so readers index
 * them directly without parsing.
 */
namespace cald::index {

inline constexpr char Magic[8] = {'C', 'A', 'L', 'D', 'I', 'D', 'X', '1'};
inline constexpr quint32 FormatVersion = 1;
inline constexpr quint32 ByteOrderMark = 0x01020304;

struct Header {
    char magic[8];
    quint32 version;
    quint32 byteOrder;
    quint32 sectionCount;
    quint32 reserved;
    quint64 fileSize;
    char metadataIdentity[64]; // hex SHA-256 of original-file path, size, mtime
    char contentHash[64];      // hex SHA-256 of original-file contents
};
static_assert(sizeof(Header) == 160);

struct SectionEntry {
    quint32 id;
    quint32 crc32;
    quint64 offset;
    quint64 length;
};
static_assert(sizeof(SectionEntry) == 24);

struct StrRef {
    quint32 offset;
    quint32 length;
};
static_assert(sizeof(StrRef) == 8);

// Search collections ("fs", "as", "st") have their own vocabulary, postings
// and records; section ids encode the collection in the low byte.
enum SearchCollection : quint32 { Dictionary = 0, Advanced = 1, Smart = 2, SearchCollectionCount = 3 };

enum SectionId : quint32 {
    Strings = 0x0100,     // UTF-8 bytes
    Counts = 0x0101,      // UTF-8 JSON object of build counts
    Headwords = 0x0200,   // HeadwordRecord[count], source row order
    HeadwordOrder = 0x0201, // quint32[count]: rows sorted by search key bytes
    Entries = 0x0300,     // EntryRecord[count], fs file order
    Anchors = 0x0301,     // AnchorRecord[count], sorted by id bytes
    SourceUrls = 0x0302,  // SourceUrlRecord[count], sorted by url bytes then entry, anchor
    Records = 0x1000,     // + collection: ArlRecord[count], source row order
    Vocabulary = 0x1100,  // + collection: VocabularyKey[count], sorted by key bytes
    TokenRows = 0x1200,   // + collection: quint32[], token rows grouped by key
    PostingOffsets = 0x1300, // + collection: quint64[tokenCount + 1] into PostingData
    PostingData = 0x1400, // + collection: varint postings per token (see below)
    PathTable = 0x2000,   // + resource collection index: PathTableHeader, quint32 slots[capacity]
    PathStrings = 0x2100, // + resource collection index: StrRef[fileCount], file row order
};

struct HeadwordRecord {
    StrRef label;
    StrRef search; // the source's normalized key (SRCH)
    StrRef tooltip;
};

struct EntryRecord {
    StrRef id;    // entry source id
    StrRef path;  // fs virtual path
    StrRef title; // TEXTTITLE
    quint32 fileRow;
    quint32 reserved;
};

struct AnchorRecord {
    StrRef id;
    StrRef tag;
    quint32 entry; // index into Entries
    quint32 reserved;
};

struct SourceUrlRecord {
    StrRef url;
    quint32 entry;
    quint32 anchor; // index into Anchors
};

inline constexpr quint32 NoEntry = 0xffffffff;

struct ArlRecord {
    StrRef sourceId;  // focus (fs) or guid (as, st)
    StrRef display;
    StrRef context;
    StrRef highlight;
    StrRef resource;  // the record's id field
    quint32 anchor;   // index into Anchors for sourceId, or NoEntry
    quint16 displayBody; // bytes of a leading <span ...> in display, skipped for deduplication
    quint8 recordClass;
    quint8 reserved;
};

struct VocabularyKey {
    StrRef key;        // normalized token
    quint32 firstToken; // index into TokenRows
    quint32 tokenCount;
};

/*
 * PostingData for one token, in source OCC order:
 *   varint occurrenceCount
 *   per occurrence: varint recordRow, varint structure, varint positionCount,
 *                   positions as varints (first value, then differences of
 *                   the ascending sorted positions)
 */

struct PathTableHeader {
    quint32 capacity; // power of two, at least twice the file count
    quint32 fileCount;
};

// FNV-1a over UTF-8 bytes; the path tables' hash.
inline quint64 pathHash(const char *data, std::size_t size)
{
    quint64 hash = 0xcbf29ce484222325ULL;
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= static_cast<unsigned char>(data[i]);
        hash *= 0x100000001b3ULL;
    }
    return hash;
}

}
