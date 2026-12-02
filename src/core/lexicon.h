#pragma once

#include <QString>
#include <QStringList>

#include <array>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "queryengine.h"

namespace cald {

class SearchIndex;

/*
 * The complete headword list: alphabetical positioning while typing, opening
 * a chosen headword, and spelling suggestions.
 */
class Lexicon
{
public:
    explicit Lexicon(const SearchIndex &index);

    qint64 count() const;
    QString label(qint64 row) const;

    // Row of the headword the word list shows for typed text: the first in
    // alphabetical order whose search key is not before browseKey(text), or
    // the last headword.
    qint64 position(const QString &typed) const;
    // Position in alphabetical order (0 = first) of a headword row, and back.
    qint64 orderOf(qint64 row) const;
    qint64 rowAt(qint64 order) const;

    /*
     * Entries whose headword is `label`, for headwords a typed query cannot
     * reach (the query rule removes '-', '?', ':' and others: "aide-mémoire",
     * "2:1"). Matches dictionary records whose <hw> text equals the label,
     * ignoring surrounding space and commas between digits ("$64,000" is
     * listed as "$64000"), in source order and deduplicated like search.
     * For OED2: every entry with a headword of this word-list key, in the
     * dictionary's order, as results without a record (record NoEntry).
     */
    std::vector<SearchResult> headwordResults(const QString &label) const;

    // Up to `limit` headword labels closest to `query` by edit distance
    // (adjacent transpositions count as one edit), nearest first.
    QStringList suggestions(const QString &query, int limit = 8) const;

    // The word-list key of typed text: browseKey() for CALD3, oed2BrowseKey()
    // for OED2 (ligatures, stress marks and accents folded).
    QString key(const QString &typed) const;
    // OED2: the entry a headword row belongs to (index::NoEntry for CALD3).
    quint32 entryOf(qint64 row) const;

private:
    // Code points counted in 32 buckets (code point mod 32, saturating), a
    // cheap lower bound on edit distance used to skip most keys.
    using CharacterCounts = std::array<quint8, 32>;
    static CharacterCounts countCharacters(std::u32string_view text);

    // The distinct word-list keys for suggestions, built on first use. Their
    // code points share one buffer: OED2 has some 300,000 keys, and a string
    // and counts per key took three times the memory.
    struct Key {
        quint32 offset; // into m_keyText
        quint32 length;
        quint32 firstRow; // lowest row with this key
    };
    const std::vector<Key> &keys() const;
    std::u32string_view keyText(const Key &key) const
    {
        return std::u32string_view(m_keyText).substr(key.offset, key.length);
    }

    const SearchIndex &m_index;
    mutable std::once_flag m_keysBuilt;
    mutable std::vector<Key> m_keys;
    mutable std::u32string m_keyText;
    mutable std::once_flag m_orderBuilt;
    mutable std::vector<quint32> m_orderOfRow;
};

}
