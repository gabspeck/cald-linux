#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QtEndian>

#include <functional>

// Synthetic OED2 disc images and data files for tests. No bytes of the
// proprietary disc are used.
namespace oed2fixtures {

inline QByteArray bothEndian32(quint32 value)
{
    QByteArray bytes;
    for (int i = 0; i < 4; ++i) {
        bytes.append(char((value >> (8 * i)) & 0xff));
    }
    for (int i = 3; i >= 0; --i) {
        bytes.append(char((value >> (8 * i)) & 0xff));
    }
    return bytes;
}

inline QByteArray bothEndian16(quint16 value)
{
    return QByteArray() + char(value & 0xff) + char(value >> 8) + char(value >> 8) + char(value & 0xff);
}

// One ISO 9660 directory record.
inline QByteArray directoryRecord(const QByteArray &identifier, quint32 lba, quint32 size, quint8 flags,
                                  quint8 unitSize = 0, quint8 gap = 0)
{
    QByteArray record;
    record += char(0); // length, set below
    record += char(0); // extended attribute length
    record += bothEndian32(lba);
    record += bothEndian32(size);
    record += QByteArray(7, char(0)); // recording date
    record += char(flags);
    record += char(unitSize);
    record += char(gap);
    record += bothEndian16(1); // volume sequence number
    record += char(identifier.size());
    record += identifier;
    if (record.size() % 2) {
        record += char(0);
    }
    record[0] = char(record.size());
    return record;
}

struct IsoFile {
    QByteArray identifier; // e.g. "OED2.DAT;1"
    QByteArray data;
    quint8 flags = 0;
    // Overrides for malformed images; negative means "use the real value".
    qint64 recordedLba = -1;
    qint64 recordedSize = -1;
    quint8 unitSize = 0;
};

constexpr qint64 Sector = 2048;

/*
 * A minimal single-session ISO 9660 image: sectors 0-15 empty, a primary
 * volume descriptor at 16 (unless `primary` is false, then a supplementary
 * one), a terminator at 17, the root directory at 18 and file data from 19.
 */
inline QByteArray isoImage(const QList<IsoFile> &files, bool primary = true)
{
    constexpr quint32 rootLba = 18;
    QByteArray directory;
    directory += directoryRecord(QByteArray(1, char(0)), rootLba, quint32(Sector), 0x02);
    directory += directoryRecord(QByteArray(1, char(1)), rootLba, quint32(Sector), 0x02);
    quint32 lba = rootLba + 1;
    QList<quint32> starts;
    for (const IsoFile &file : files) {
        starts.append(lba);
        lba += quint32((file.data.size() + Sector - 1) / Sector);
    }
    for (qsizetype i = 0; i < files.size(); ++i) {
        const IsoFile &file = files.at(i);
        const quint32 start = file.recordedLba >= 0 ? quint32(file.recordedLba) : starts.at(i);
        const quint32 size = file.recordedSize >= 0 ? quint32(file.recordedSize) : quint32(file.data.size());
        directory += directoryRecord(file.identifier, start, size, file.flags, file.unitSize);
    }
    directory.resize(Sector, char(0));

    QByteArray pvd(Sector, char(0));
    pvd[0] = char(primary ? 1 : 2);
    pvd.replace(1, 5, "CD001");
    pvd[6] = char(1);
    pvd.replace(128, 4, bothEndian16(quint16(Sector)));
    const QByteArray root = directoryRecord(QByteArray(1, char(0)), rootLba, quint32(Sector), 0x02);
    pvd.replace(156, root.size(), root);

    QByteArray terminator(Sector, char(0));
    terminator[0] = char(255);
    terminator.replace(1, 5, "CD001");
    terminator[6] = char(1);

    QByteArray image(16 * Sector, char(0));
    image += pvd + terminator + directory;
    for (const IsoFile &file : files) {
        QByteArray data = file.data;
        data.resize((data.size() + Sector - 1) / Sector * Sector, char(0));
        image += data;
    }
    return image;
}

inline QByteArray bigEndian32(quint32 value)
{
    QByteArray bytes(4, Qt::Uninitialized);
    qToBigEndian(value, bytes.data());
    return bytes;
}

// Appends bits most significant first.
class BitWriter
{
public:
    void write(quint32 code, int length)
    {
        for (int i = length - 1; i >= 0; --i) {
            if (m_bits % 8 == 0) {
                m_bytes.append(char(0));
            }
            if ((code >> i) & 1) {
                m_bytes[m_bits / 8] = char(quint8(m_bytes[m_bits / 8]) | (0x80 >> (m_bits % 8)));
            }
            ++m_bits;
        }
    }
    quint64 bits() const
    {
        return m_bits;
    }
    const QByteArray &bytes() const
    {
        return m_bytes;
    }

private:
    QByteArray m_bytes;
    quint64 m_bits = 0;
};

/*
 * Synthetic OED2 text. `tokens` is the lexicon shared by every block (token 0
 * is the word marker "\n"); token 0 gets a 1-bit code and the others equal
 * codes of `otherLength` bits (at least enough for them). `symbols` is the
 * whole text as token indices; every 0 starts a word. Blocks hold
 * `wordsPerBlock` words (the last block the rest), and each block's 64
 * records end right after every ceil(words / 64)-th marker, as on the disc;
 * so every block needs more than 63 * ceil(words / 64) words.
 */
struct Text {
    QList<QByteArray> tokens;
    QList<int> symbols;
    quint32 wordsPerBlock = 8;
    int otherLength = 0; // 0: the smallest length that fits
};

struct Layout {
    qint64 headerOffset = 0x8000;
    // Called with (block index, block bytes) before the block is written.
    std::function<void(int, QByteArray &)> editBlock;
    // Called with the header page before it is written.
    std::function<void(QByteArray &)> editHeader;
};

inline int bitsFor(qsizetype count)
{
    int bits = 1;
    while ((qsizetype(1) << bits) < count) {
        ++bits;
    }
    return bits;
}

inline QByteArray encodeBlock(const Text &text, const QList<int> &symbols, quint32 firstWord, quint32 words)
{
    const qsizetype n = text.tokens.size();
    const int other = text.otherLength ? text.otherLength : bitsFor(n - 1) + 1;
    QByteArray lexicon;
    for (const QByteArray &token : text.tokens) {
        QByteArray stored = token;
        stored[stored.size() - 1] = char(quint8(stored.back()) | 0x80);
        lexicon += stored;
    }
    while (lexicon.size() % 4) {
        lexicon += char(0);
    }
    // Canonical codes: "0" for the marker, then 1 followed by other - 1 bits.
    auto codeOf = [&](int symbol) -> std::pair<quint32, int> {
        if (symbol == 0) {
            return {0, 1};
        }
        return {(1u << (other - 1)) + quint32(symbol - 1), other};
    };
    QByteArray table = bigEndian32(quint32(other));
    for (int length = 1; length <= other; ++length) {
        table += bigEndian32(length == 1 ? 1 : (length == other ? quint32(n - 1) : 0));
    }
    table.resize(128, char(0));

    const quint32 perRecord = (words + 63) / 64;
    BitWriter writer;
    writer.write(0, 2); // records start at bit 2 on the disc
    QList<quint32> records;
    records.append(quint32(writer.bits()));
    quint32 markers = 0;
    for (int symbol : symbols) {
        const auto [code, length] = codeOf(symbol);
        writer.write(code, length);
        if (symbol == 0) {
            ++markers;
            if (markers % perRecord == 0 && records.size() < 64) {
                records.append(quint32(writer.bits()));
            }
        }
    }
    if (records.size() < 64) {
        // As on the disc, 63 full records must leave words for the last one.
        qFatal("synthetic OED2 block of %u words cannot have 64 records", words);
    }
    QByteArray recordTable;
    for (quint32 start : records) {
        recordTable += bigEndian32(start);
    }
    QByteArray block = bigEndian32(firstWord) + bigEndian32(words) + bigEndian32(quint32(lexicon.size())) + bigEndian32(quint32(n));
    block += lexicon + table + recordTable + writer.bytes();
    if (block.size() > 32768) {
        qFatal("synthetic OED2 block too large");
    }
    block.resize(32768, char(0));
    return block;
}

// The data file: section directory page, header page, then the blocks.
inline QByteArray dataFile(const Text &text, const Layout &layout = {})
{
    // Split the symbols into blocks after every wordsPerBlock-th marker.
    QList<QList<int>> blocks{{}};
    QList<quint32> firstWords{0};
    QList<quint32> words{0};
    for (int symbol : text.symbols) {
        if (symbol == 0 && words.back() == text.wordsPerBlock) {
            blocks.append(QList<int>());
            firstWords.append(firstWords.back() + words.back());
            words.append(0);
        }
        blocks.back().append(symbol);
        if (symbol == 0) {
            ++words.back();
        }
    }
    // A block ends right after its last marker: move the symbols that follow
    // it (the start of the next word's text) to the next block.
    for (qsizetype i = 0; i + 1 < blocks.size(); ++i) {
        const qsizetype lastMarker = blocks[i].lastIndexOf(0);
        const QList<int> tail = blocks[i].mid(lastMarker + 1);
        blocks[i].resize(lastMarker + 1);
        blocks[i + 1] = tail + blocks[i + 1];
    }
    quint32 total = 0;
    for (quint32 count : words) {
        total += count;
    }
    QByteArray file(layout.headerOffset, char(0));
    file.replace(0, 4, bigEndian32(quint32(layout.headerOffset)));
    QByteArray header;
    for (quint32 value : {0x643287abu, 32768u, quint32(blocks.size()), total, text.wordsPerBlock, 64u, 0x8000u, 0x898u, 0x100u}) {
        header += bigEndian32(value);
    }
    header.resize(32768, char(0));
    if (layout.editHeader) {
        layout.editHeader(header);
    }
    file += header;
    for (qsizetype i = 0; i < blocks.size(); ++i) {
        QByteArray block = encodeBlock(text, blocks[i], firstWords[i], words[i]);
        if (layout.editBlock) {
            layout.editBlock(int(i), block);
        }
        file += block;
    }
    return file;
}

// A text of `count` words "w<i> " over a lexicon of `distinct` word tokens,
// with a "<e>" prefix before the first word. As on the disc, the text ends
// with a word marker, so it holds count + 1 words, the last one empty.
inline Text sampleText(int count, int distinct, quint32 wordsPerBlock)
{
    Text text;
    text.wordsPerBlock = wordsPerBlock;
    text.tokens.append("\n");
    text.tokens.append("<e>");
    for (int i = 0; i < distinct; ++i) {
        text.tokens.append(QByteArray("w") + QByteArray::number(i) + ' ');
    }
    text.symbols.append(1);
    for (int i = 0; i < count; ++i) {
        text.symbols.append(0);
        text.symbols.append(2 + (i * 7) % distinct);
    }
    text.symbols.append(0);
    return text;
}

// The SGML `sampleText` decodes to.
inline QByteArray sampleSgml(int count, int distinct)
{
    QByteArray sgml("<e>");
    for (int i = 0; i < count; ++i) {
        sgml += QByteArray("w") + QByteArray::number((i * 7) % distinct) + ' ';
    }
    return sgml;
}

// Synthetic OED2 text that decodes to `sgml`: one token per distinct byte,
// a word marker before every word that follows a space and before every tag
// or entity that follows text (so a tag right after another, as in
// "</e><e>", starts inside a word), and empty words at the end so every
// block holds `wordsPerBlock` words. Small blocks put elements across block
// boundaries.
inline Text sgmlText(const QByteArray &sgml, quint32 wordsPerBlock = 64)
{
    Text text;
    text.wordsPerBlock = wordsPerBlock;
    text.tokens.append("\n");
    QHash<char, int> tokens;
    auto tokenOf = [&](char c) {
        auto it = tokens.find(c);
        if (it == tokens.end()) {
            it = tokens.insert(c, int(text.tokens.size()));
            text.tokens.append(QByteArray(1, c));
        }
        return *it;
    };
    quint32 words = 0;
    for (qsizetype i = 0; i < sgml.size(); ++i) {
        const bool wordStart = i > 0 && sgml[i - 1] == ' ' && sgml[i] != ' ';
        const bool markupStart = i > 0 && (sgml[i] == '<' || sgml[i] == '&') && sgml[i - 1] != '>';
        if (wordStart || markupStart) {
            text.symbols.append(0);
            ++words;
        }
        text.symbols.append(tokenOf(sgml[i]));
    }
    do {
        text.symbols.append(0);
        ++words;
    } while (words % wordsPerBlock != 0);
    return text;
}

}
