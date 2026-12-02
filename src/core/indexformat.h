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
// An OED2 index has its own magic and format version, so neither dictionary
// can open the other's index.
inline constexpr char OedMagic[8] = {'O', 'E', 'D', 'I', 'D', 'X', '1', '\0'};
inline constexpr quint32 OedFormatVersion = 1;

enum class IndexKind { Cald3, Oed2 };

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
// and records; section ids encode the collection in the low byte. A CALD3
// index has the first three, an OED2 index OedForms and OedText.
enum SearchCollection : quint32 {
    Dictionary = 0,
    Advanced = 1,
    Smart = 2,
    SearchCollectionCount = 3, // of a CALD3 index
    OedForms = 3, // headwords, variant forms, bold and italic lemmas
    OedText = 4,  // the whole entry text, one record per sense or entry head
};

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
    // OED2 only. Entries also holds one EntryRecord per OED2 entry (id
    // "e<ordinal>", title = label, fileRow = ordinal), and Anchors one per
    // entry and per sense ("e<ordinal>.<sense>"), so QueryEngine and the
    // services read both kinds alike.
    OedEntries = 0x0400,       // OedEntryRecord[count], stream order (same rows as Entries)
    OedSenses = 0x0401,        // OedSenseRecord[count], stream order
    OedHeadwordEntries = 0x0402, // quint32[headword count]: the entry of each headword row
    OedLinks = 0x0403,         // OedLinkRecord[count], one per <xr> in stream order
};

/*
 * OED2 entries are read back from the disc: the entry's SGML is
 * Oed2Data::text(firstWord, firstWord + wordCount) from byte `skip`, for
 * `length` bytes.
 */
struct OedEntryRecord {
    quint32 firstWord;
    quint32 wordCount;
    quint32 skip;
    quint32 length;
    StrRef label;    // headwords joined by ", "
    StrRef pos;      // part of speech with the homograph number as a superscript
    quint32 firstSense; // index into OedSenses
    quint32 senseCount;
    quint32 firstLink;  // index into OedLinks
    quint32 linkCount;
    quint16 homograph;  // 0 when none
    quint8 kind;        // OedEntryKind
    quint8 status;      // OedStatus
    quint32 reserved;
};
static_assert(sizeof(OedEntryRecord) == 56);

enum OedEntryKind : quint8 { OedMain = 0, OedCrossReference = 1 };
enum OedStatus : quint8 { OedCurrent = 0, OedObsolete = 1, OedAlien = 2, OedErroneous = 3, OedSpurious = 4 };

struct OedSenseRecord {
    quint32 entry;
    quint32 offset; // of the sense's start tag in the entry's SGML
    StrRef number;  // path of the open senses' numbers, e.g. "A.II.3.b"; may be empty
    quint8 level;   // 0-7 for s0-s7a/s7n and sgk, 8 for sn
    quint8 status;  // OedStatus
    quint16 reserved;
    quint32 reserved2;
};
static_assert(sizeof(OedSenseRecord) == 24);

// A resolved cross-reference: target entry, and the sense (ordinal in its
// entry, 1-based) and quotation (ordinal in its entry, 1-based) or 0.
struct OedLinkRecord {
    quint32 entry; // NoEntry when unresolved
    quint32 sense;
    quint32 quotation;
    quint8 kind;   // OedLinkKind
    quint8 ambiguous; // several candidates remained; the first was taken
    quint16 reserved;
};
static_assert(sizeof(OedLinkRecord) == 16);

enum OedLinkKind : quint8 { OedLinkHeadword = 0, OedLinkPreviousNext = 1, OedLinkLemma = 2, OedLinkQuotation = 3 };

// The posting `structure` of OED2 tokens: the element kind the word is in.
// Lookup and full-text search ignore it; field searches filter on it.
enum OedField : quint32 {
    OedFieldText = 0,
    OedFieldHeadword = 1,
    OedFieldVariant = 2,
    OedFieldLemma = 3,   // <bl>
    OedFieldPhrase = 4,  // <il>
    OedFieldDefinition = 5,
    OedFieldEtymology = 6,
    OedFieldQuotation = 7, // <qt>
    OedFieldAuthor = 8,
    OedFieldWork = 9,
    OedFieldDate = 10,
    OedFieldLocation = 11,
    OedFieldCited = 12,  // <cf>
    OedFieldLabel = 13,  // <la>, <gr>, <ps>
    OedFieldNote = 14,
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
 *
 * In an OED2 index, occurrences are ordered by record and structure, and
 * recordRow is the difference from the previous occurrence's record (the
 * first is absolute).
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
