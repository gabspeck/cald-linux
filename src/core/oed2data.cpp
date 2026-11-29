#include "oed2data.h"

#include <QtEndian>

#include <array>
#include <cstring>

#include "blockcache.h"
#include "corpuserror.h"
#include "oed2source.h"

namespace cald {

namespace {

constexpr quint32 Signature = 0x643287ab;
constexpr quint32 BlockSize = 32768;
constexpr quint32 RecordsPerBlock = 64;
// Header words 6-8: not interpreted, but fixed on the supplied disc. Checking
// them makes another version of the data fail at open instead of misreading.
constexpr std::array<quint32, 3> FixedHeaderWords{0x8000, 0x898, 0x100};

constexpr qint64 BlockHeaderBytes = 16;
constexpr qint64 CodeTableBytes = 128; // maximum length + up to 31 counts
constexpr qint64 RecordTableBytes = 4 * RecordsPerBlock;
constexpr int MaxCodeLength = 31;
constexpr int FastBits = 10;
constexpr quint32 MaxTokensPerBlock = 65536;

quint32 be32(QByteArrayView bytes, qint64 at)
{
    return qFromBigEndian<quint32>(bytes.data() + at);
}

QString hex(qint64 value)
{
    return QStringLiteral("0x%1").arg(value, 0, 16);
}

}

struct Oed2Data::Code {
    QByteArray tokenBytes;       // all tokens, high bits cleared
    QList<quint32> tokenStarts;  // tokens + 1 offsets into tokenBytes
    int maxLength = 0;
    std::array<quint32, MaxCodeLength + 1> first{};     // first code of each length
    std::array<quint32, MaxCodeLength + 1> count{};     // codes of each length
    std::array<quint32, MaxCodeLength + 1> firstSymbol{};
    // For each FastBits-bit prefix: symbol << 8 | length, or 0 when the code
    // is longer than FastBits.
    std::array<quint32, 1 << FastBits> fast{};
    std::array<quint32, RecordsPerBlock> records{};
    QByteArrayView stream; // bitstream bytes, to the end of the block
};

Oed2Data::Oed2Data(std::shared_ptr<const MappedRegion> data)
    : m_data(std::move(data))
    , m_cacheId(BlockCache::newSourceId())
{
    const QString name = m_data->label();
    auto notOed = [&](const QString &reason) {
        return CorpusError(QStringLiteral("%1 is not OED2 data: %2. Select the OED2 disc, its disc image, or OED2.DAT.").arg(name, reason));
    };
    if (m_data->size() < 4) {
        throw notOed(QStringLiteral("it is too short"));
    }
    // Entry 0 of the section directory is the text header page.
    m_header.offset = be32(m_data->bytes(0, 4), 0);
    if (m_header.offset % 2048 || m_header.offset < 4 || m_header.offset > m_data->size() - BlockSize) {
        throw notOed(QStringLiteral("its section directory does not point to a header page inside the file"));
    }
    const QByteArrayView page = m_data->bytes(m_header.offset, m_header.offset + 36);
    if (be32(page, 0) != Signature) {
        throw notOed(QStringLiteral("unrecognized text header %1 at offset %2").arg(hex(be32(page, 0)), hex(m_header.offset)));
    }
    m_header.blockSize = be32(page, 4);
    m_header.blockCount = be32(page, 8);
    m_header.totalWords = be32(page, 12);
    m_header.wordsPerBlock = be32(page, 16);
    m_header.recordsPerBlock = be32(page, 20);
    if (m_header.blockSize != BlockSize || m_header.recordsPerBlock != RecordsPerBlock) {
        throw notOed(QStringLiteral("unsupported block size %1 or records per block %2").arg(m_header.blockSize).arg(m_header.recordsPerBlock));
    }
    for (int i = 0; i < int(FixedHeaderWords.size()); ++i) {
        if (be32(page, 24 + 4 * i) != FixedHeaderWords[i]) {
            throw notOed(QStringLiteral("unsupported text header word %1 (%2, expected %3); this version of the data is not supported")
                             .arg(6 + i)
                             .arg(hex(be32(page, 24 + 4 * i)), hex(FixedHeaderWords[i])));
        }
    }
    if (m_header.blockCount == 0 || m_header.totalWords == 0 || m_header.wordsPerBlock == 0) {
        throw notOed(QStringLiteral("its text header describes no text"));
    }
    const qint64 firstBlock = m_header.offset + BlockSize;
    const qint64 expected = firstBlock + qint64(BlockSize) * m_header.blockCount;
    if (expected > m_data->size()) {
        m_truncation = std::pair{expected, m_data->size()};
        m_readableBlocks = qsizetype((m_data->size() - firstBlock) / BlockSize);
    } else {
        m_readableBlocks = m_header.blockCount;
    }
    if (m_readableBlocks > 0 && blockInfo(0).firstWord != 0) {
        throw CorpusError(QStringLiteral("%1: block 0 starts at word %2, not 0; the text header is inconsistent").arg(name).arg(blockInfo(0).firstWord));
    }
    if (!m_truncation) {
        const BlockInfo last = blockInfo(blockCount() - 1);
        if (quint64(last.firstWord) + last.words != m_header.totalWords) {
            throw CorpusError(QStringLiteral("%1: the last block ends at word %2, but the text header describes %3 words")
                                  .arg(name)
                                  .arg(quint64(last.firstWord) + last.words)
                                  .arg(m_header.totalWords));
        }
    }
}

std::unique_ptr<Oed2Data> Oed2Data::open(const QString &path)
{
    return std::make_unique<Oed2Data>(mapOed2(locateOed2(path)));
}

QString Oed2Data::truncationMessage() const
{
    if (!m_truncation) {
        return {};
    }
    return QStringLiteral("%1 is truncated: its text needs %2 bytes, the file has %3. Blocks %4 to %5 cannot be read; copy the disc again.")
        .arg(label())
        .arg(m_truncation->first)
        .arg(m_truncation->second)
        .arg(m_readableBlocks)
        .arg(blockCount() - 1);
}

void Oed2Data::blockError(const BlockInfo &info, const QString &reason) const
{
    throw CorpusError(QStringLiteral("%1, block %2 at offset %3: %4").arg(label()).arg(info.index).arg(hex(info.offset), reason));
}

Oed2Data::BlockInfo Oed2Data::blockInfo(qsizetype index) const
{
    if (index < 0 || index >= blockCount()) {
        throw CorpusError(QStringLiteral("%1: no block %2; blocks are 0 to %3").arg(label()).arg(index).arg(blockCount() - 1));
    }
    BlockInfo info;
    info.index = index;
    info.offset = m_header.offset + BlockSize * (qint64(index) + 1);
    if (index >= m_readableBlocks) {
        blockError(info, QStringLiteral("past the end of the file, which is truncated"));
    }
    const QByteArrayView head = m_data->bytes(info.offset, info.offset + BlockHeaderBytes);
    info.firstWord = be32(head, 0);
    info.words = be32(head, 4);
    info.lexiconBytes = be32(head, 8);
    info.tokens = be32(head, 12);
    if (info.words == 0 || info.tokens == 0 || info.tokens > MaxTokensPerBlock
        || BlockHeaderBytes + qint64(info.lexiconBytes) + CodeTableBytes + RecordTableBytes >= BlockSize) {
        blockError(info, QStringLiteral("impossible block header (%1 words, %2 tokens, %3 lexicon bytes)").arg(info.words).arg(info.tokens).arg(info.lexiconBytes));
    }
    return info;
}

Oed2Data::Code Oed2Data::parseBlock(const BlockInfo &info) const
{
    const QByteArrayView bytes = m_data->bytes(info.offset, info.offset + BlockSize);
    Code code;

    // Lexicon: 7-bit bytes; the last byte of each token has bit 7 set.
    const QByteArrayView lexicon = bytes.sliced(BlockHeaderBytes, info.lexiconBytes);
    code.tokenBytes.reserve(lexicon.size());
    code.tokenStarts.reserve(info.tokens + 1);
    code.tokenStarts.append(0);
    qsizetype at = 0;
    while (quint32(code.tokenStarts.size()) <= info.tokens) {
        if (at >= lexicon.size()) {
            blockError(info, QStringLiteral("the lexicon holds fewer than %1 tokens").arg(info.tokens));
        }
        const quint8 byte = quint8(lexicon[at++]);
        code.tokenBytes.append(char(byte & 0x7f));
        if (byte & 0x80) {
            code.tokenStarts.append(quint32(code.tokenBytes.size()));
        }
    }
    // The lexicon is padded to a multiple of four bytes.
    if (lexicon.size() - at > 3) {
        blockError(info, QStringLiteral("%1 unused lexicon bytes").arg(lexicon.size() - at));
    }
    if (code.tokenStarts[1] != 1 || code.tokenBytes[0] != '\n') {
        blockError(info, QStringLiteral("token 0 is not the word marker"));
    }

    // Canonical Huffman code: codes are assigned by increasing length, and in
    // lexicon order within a length.
    const qint64 table = BlockHeaderBytes + info.lexiconBytes;
    code.maxLength = int(be32(bytes, table));
    if (code.maxLength < 1 || code.maxLength > MaxCodeLength) {
        blockError(info, QStringLiteral("invalid maximum code length %1").arg(code.maxLength));
    }
    quint64 next = 0;
    quint64 symbols = 0;
    for (int length = 1; length <= code.maxLength; ++length) {
        const quint32 n = be32(bytes, table + 4 * length);
        next <<= 1;
        if (next + n > (quint64(1) << length)) {
            blockError(info, QStringLiteral("too many codes of length %1").arg(length));
        }
        code.first[length] = quint32(next);
        code.count[length] = n;
        code.firstSymbol[length] = quint32(symbols);
        next += n;
        symbols += n;
    }
    for (qint64 word = table + 4 * (code.maxLength + 1); word < table + CodeTableBytes; word += 4) {
        if (be32(bytes, word) != 0) {
            blockError(info, QStringLiteral("unexpected data after the code lengths"));
        }
    }
    if (symbols != info.tokens) {
        blockError(info, QStringLiteral("the code table describes %1 codes for %2 tokens").arg(symbols).arg(info.tokens));
    }
    for (int length = 1; length <= qMin(code.maxLength, FastBits); ++length) {
        for (quint32 i = 0; i < code.count[length]; ++i) {
            const quint32 prefix = (code.first[length] + i) << (FastBits - length);
            const quint32 entry = ((code.firstSymbol[length] + i) << 8) | quint32(length);
            for (quint32 fill = 0; fill < (1u << (FastBits - length)); ++fill) {
                code.fast[prefix + fill] = entry;
            }
        }
    }

    const qint64 recordTable = table + CodeTableBytes;
    code.stream = bytes.sliced(recordTable + RecordTableBytes);
    const quint64 streamBits = quint64(code.stream.size()) * 8;
    for (quint32 r = 0; r < RecordsPerBlock; ++r) {
        code.records[r] = be32(bytes, recordTable + 4 * r);
        if ((r > 0 && code.records[r] <= code.records[r - 1]) || code.records[r] >= streamBits) {
            blockError(info, QStringLiteral("record %1 starts at an invalid bit offset %2").arg(r).arg(code.records[r]));
        }
    }
    return code;
}

namespace {

// Big-endian bit reader over one block's bitstream; reads past the end yield
// zero bits, and the caller checks the position against the stream length.
class BitReader
{
public:
    BitReader(QByteArrayView bytes, quint64 position)
        : m_bytes(bytes)
        , m_position(position)
    {
    }

    quint32 peek(int bits) const
    {
        quint64 value = 0;
        const qsizetype byte = qsizetype(m_position >> 3);
        for (int i = 0; i < 8; ++i) {
            value = (value << 8) | (byte + i < m_bytes.size() ? quint8(m_bytes[byte + i]) : 0);
        }
        return quint32((value << (m_position & 7)) >> (64 - bits));
    }

    void skip(int bits)
    {
        m_position += quint64(bits);
    }

    quint64 position() const
    {
        return m_position;
    }

private:
    QByteArrayView m_bytes;
    quint64 m_position;
};

}

namespace {

// Decodes bits [from, to) of `code` into `text`, recording marker positions
// in `starts`; `to` == 0 means "until `markers` markers" (the last record).
// A block whose bitstream fills it to the last bit leaves out its final
// marker; `implied` is set when that happened. Returns the number of markers
// seen, or -1 (with `failure` set) on an invalid code or overrun.
template<typename Code>
qint64 decodeRange(const Code &code, quint64 from, quint64 to, quint32 markers, QByteArray &text, QList<quint32> *starts, QString &failure,
                   bool *implied = nullptr)
{
    BitReader reader(code.stream, from);
    const quint64 limit = quint64(code.stream.size()) * 8;
    quint32 seen = 0;
    while (to ? reader.position() < to : seen < markers) {
        if (reader.position() >= limit) {
            if (!to && reader.position() == limit && seen + 1 == markers) {
                ++seen;
                if (starts) {
                    starts->append(quint32(text.size()));
                }
                if (implied) {
                    *implied = true;
                }
                break;
            }
            failure = QStringLiteral("the bitstream ends inside record data at bit %1").arg(reader.position());
            return -1;
        }
        quint32 symbol = 0;
        const quint32 entry = code.fast[reader.peek(FastBits)];
        if (entry) {
            symbol = entry >> 8;
            reader.skip(int(entry & 0xff));
        } else {
            const quint32 bits = reader.peek(code.maxLength);
            int length = FastBits + 1;
            for (; length <= code.maxLength; ++length) {
                const quint32 value = bits >> (code.maxLength - length);
                if (value - code.first[length] < code.count[length]) {
                    symbol = code.firstSymbol[length] + (value - code.first[length]);
                    break;
                }
            }
            if (length > code.maxLength) {
                failure = QStringLiteral("invalid code at bit %1").arg(reader.position());
                return -1;
            }
            reader.skip(length);
        }
        if (symbol == 0) {
            ++seen;
            if (starts) {
                starts->append(quint32(text.size()));
            }
        } else {
            const quint32 begin = code.tokenStarts[symbol];
            text.append(code.tokenBytes.constData() + begin, qsizetype(code.tokenStarts[symbol + 1] - begin));
        }
    }
    if (to && reader.position() != to) {
        failure = QStringLiteral("a code crosses the record boundary at bit %1").arg(to);
        return -1;
    }
    return seen;
}

}

Oed2Data::DecodedBlock Oed2Data::decodeBlock(qsizetype index) const
{
    const BlockInfo info = blockInfo(index);
    const Code code = parseBlock(info);
    DecodedBlock decoded;
    decoded.text.reserve(qsizetype(info.words) * 20);
    decoded.wordStarts.reserve(info.words);
    // Every record holds the same number of words except possibly the last,
    // and each one ends right after its last word marker.
    const quint32 perRecord = (info.words + RecordsPerBlock - 1) / RecordsPerBlock;
    for (quint32 r = 0; r < RecordsPerBlock; ++r) {
        const quint32 done = qMin(info.words, r * perRecord);
        const quint32 expected = qMin(perRecord, info.words - done);
        const bool last = r + 1 == RecordsPerBlock;
        QString failure;
        const qint64 seen = decodeRange(code, code.records[r], last ? 0 : code.records[r + 1], expected, decoded.text, &decoded.wordStarts, failure,
                                        &decoded.impliedFinalMarker);
        if (seen < 0) {
            blockError(info, QStringLiteral("record %1: %2").arg(r).arg(failure));
        }
        if (quint64(seen) != expected) {
            blockError(info, QStringLiteral("record %1 holds %2 words, expected %3").arg(r).arg(seen).arg(expected));
        }
    }
    return decoded;
}

Oed2Data::DecodedBlock Oed2Data::block(qsizetype index) const
{
    // Cached as one buffer: text size, word count, implied-marker flag, text,
    // word starts.
    constexpr qsizetype Head = 12;
    QByteArray packed = BlockCache::find(m_cacheId, index);
    if (packed.isNull()) {
        const DecodedBlock decoded = decodeBlock(index);
        const std::array<quint32, 3> head{quint32(decoded.text.size()), quint32(decoded.wordStarts.size()), decoded.impliedFinalMarker ? 1u : 0u};
        packed.reserve(Head + decoded.text.size() + 4 * decoded.wordStarts.size());
        packed.append(reinterpret_cast<const char *>(head.data()), Head);
        packed.append(decoded.text);
        packed.append(reinterpret_cast<const char *>(decoded.wordStarts.constData()), 4 * decoded.wordStarts.size());
        BlockCache::insert(m_cacheId, index, packed);
        return decoded;
    }
    std::array<quint32, 3> head;
    memcpy(head.data(), packed.constData(), Head);
    DecodedBlock decoded;
    decoded.text = packed.sliced(Head, head[0]);
    decoded.wordStarts.resize(head[1]);
    memcpy(decoded.wordStarts.data(), packed.constData() + Head + head[0], 4 * qsizetype(head[1]));
    decoded.impliedFinalMarker = head[2] != 0;
    return decoded;
}

QByteArray Oed2Data::record(qsizetype index, qsizetype recordIndex) const
{
    const BlockInfo info = blockInfo(index);
    if (recordIndex < 0 || recordIndex >= RecordsPerBlock) {
        throw CorpusError(QStringLiteral("%1: no record %2; records are 0 to %3").arg(label()).arg(recordIndex).arg(RecordsPerBlock - 1));
    }
    const Code code = parseBlock(info);
    const quint32 perRecord = (info.words + RecordsPerBlock - 1) / RecordsPerBlock;
    const quint32 done = qMin(info.words, quint32(recordIndex) * perRecord);
    const bool last = recordIndex + 1 == RecordsPerBlock;
    QByteArray text;
    QString failure;
    if (decodeRange(code, code.records[recordIndex], last ? 0 : code.records[recordIndex + 1], qMin(perRecord, info.words - done), text, nullptr, failure) < 0) {
        blockError(info, QStringLiteral("record %1: %2").arg(recordIndex).arg(failure));
    }
    return text;
}

qsizetype Oed2Data::blockOfWord(quint32 word) const
{
    if (word >= wordCount()) {
        throw CorpusError(QStringLiteral("%1: no word %2; words are 0 to %3").arg(label()).arg(word).arg(wordCount() - 1));
    }
    qsizetype low = 0;
    qsizetype high = m_readableBlocks - 1;
    if (high < 0 || blockInfo(high).firstWord + quint64(blockInfo(high).words) <= word) {
        throw CorpusError(QStringLiteral("%1: word %2 lies in a block past the end of the file").arg(label()).arg(word));
    }
    while (low < high) {
        const qsizetype middle = (low + high + 1) / 2;
        if (blockInfo(middle).firstWord <= word) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    return low;
}

QByteArray Oed2Data::text(quint32 first, quint32 end) const
{
    if (first > end || end > wordCount()) {
        throw CorpusError(QStringLiteral("%1: invalid word range %2:%3; words are 0 to %4").arg(label()).arg(first).arg(end).arg(wordCount() - 1));
    }
    if (first == end) {
        return QByteArray("");
    }
    QByteArray result;
    qsizetype index = blockOfWord(first);
    bool started = false;
    while (index < blockCount()) {
        const BlockInfo info = blockInfo(index);
        const DecodedBlock decoded = block(index);
        // The text before the first marker (the opening tags of the first
        // entry) belongs to word 0.
        const qsizetype from = started || first == 0 ? 0 : decoded.wordStarts.at(first - info.firstWord);
        started = true;
        if (end < quint64(info.firstWord) + info.words) {
            result.append(decoded.text.constData() + from, decoded.wordStarts.at(end - info.firstWord) - from);
            break;
        }
        result.append(decoded.text.constData() + from, decoded.text.size() - from);
        ++index;
    }
    return result;
}

}
