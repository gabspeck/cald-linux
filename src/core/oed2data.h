#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <memory>
#include <optional>

#include "mappedfile.h"

namespace cald {

/*
 * The text of the OED2 CD-ROM data file (OED2.DAT): a header page followed by
 * fixed-size blocks, each holding a token lexicon, a canonical Huffman code
 * and a bitstream. Decoded text is the original OED2 SGML. Every word is
 * numbered; word numbers run on across blocks. See docs/oed2-format.md.
 *
 * Opening checks the header page and the first and last block headers only;
 * `cald-tool oed-validate` checks every block. Decoded blocks are kept in the
 * per-thread BlockCache. A Oed2Data may be read from several threads.
 */
class Oed2Data
{
public:
    struct Header {
        qint64 offset = 0;      // of the header page in the data file
        quint32 blockSize = 0;
        quint32 blockCount = 0;
        quint32 totalWords = 0;
        quint32 wordsPerBlock = 0;
        quint32 recordsPerBlock = 0;
    };

    struct BlockInfo {
        qsizetype index = 0;
        qint64 offset = 0; // in the data file
        quint32 firstWord = 0;
        quint32 words = 0;
        quint32 lexiconBytes = 0;
        quint32 tokens = 0;
    };

    // A decoded block: SGML without word markers, and the byte offset in
    // `text` of each word's marker. Bytes before the first marker continue
    // the previous block's last word.
    struct DecodedBlock {
        QByteArray text;
        QList<quint32> wordStarts;
        // The bitstream fills the block, and its final marker is implied.
        bool impliedFinalMarker = false;
    };

    // Throws CorpusError when the data is not OED2 text or its header is
    // inconsistent. A file shorter than the header describes still opens;
    // see truncation().
    explicit Oed2Data(std::shared_ptr<const MappedRegion> data);
    // Locates (disc image, folder or data file) and opens `path`.
    static std::unique_ptr<Oed2Data> open(const QString &path);

    const QString &label() const
    {
        return m_data->label();
    }
    const Header &header() const
    {
        return m_header;
    }
    qsizetype blockCount() const
    {
        return m_header.blockCount;
    }
    quint32 wordCount() const
    {
        return m_header.totalWords;
    }
    // Set when the data file ends before the last block: the expected and
    // actual sizes. Blocks wholly inside the file stay readable.
    std::optional<std::pair<qint64, qint64>> truncation() const
    {
        return m_truncation;
    }
    QString truncationMessage() const;
    // Blocks that lie wholly inside the data file.
    qsizetype readableBlocks() const
    {
        return m_readableBlocks;
    }

    // Header of block `index`; throws CorpusError for a block outside the
    // file or with an impossible header.
    BlockInfo blockInfo(qsizetype index) const;
    // Decodes (or returns the cached decoding of) block `index`. Checks the
    // lexicon, code table, record table, the word count of every record and
    // that every record ends where the next begins.
    DecodedBlock block(qsizetype index) const;
    // The SGML of record `recordIndex` of block `index`, as stored: it begins with
    // the end of the previous record's last word.
    QByteArray record(qsizetype index, qsizetype recordIndex) const;
    // The block holding word `word` (binary search over block headers).
    qsizetype blockOfWord(quint32 word) const;
    // SGML from the start of word `first` to the start of word `end`, or to
    // the end of the text when `end` is wordCount(). Word 0 starts at the
    // beginning of the text. Throws CorpusError for an invalid range.
    QByteArray text(quint32 first, quint32 end) const;

private:
    struct Code; // parsed lexicon and Huffman table of one block
    Code parseBlock(const BlockInfo &info) const;
    DecodedBlock decodeBlock(qsizetype index) const;
    [[noreturn]] void blockError(const BlockInfo &info, const QString &reason) const;

    std::shared_ptr<const MappedRegion> m_data;
    Header m_header;
    std::optional<std::pair<qint64, qint64>> m_truncation;
    qsizetype m_readableBlocks = 0;
    quint64 m_cacheId;
};

}
