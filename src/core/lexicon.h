#pragma once

#include <QString>
#include <QStringList>

#include <array>
#include <mutex>
#include <string>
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
     */
    std::vector<SearchResult> headwordResults(const QString &label) const;

    // Up to `limit` headword labels closest to `query` by edit distance
    // (adjacent transpositions count as one edit), nearest first.
    QStringList suggestions(const QString &query, int limit = 8) const;

private:
    // Code points counted in 32 buckets (code point mod 32, saturating), a
    // cheap lower bound on edit distance used to skip most keys.
    using CharacterCounts = std::array<quint8, 32>;
    static CharacterCounts countCharacters(const std::u32string &text);

    struct Key {
        std::u32string text;
        quint32 firstRow; // lowest row with this key
        CharacterCounts counts;
    };
    const std::vector<Key> &keys() const;

    const SearchIndex &m_index;
    mutable std::once_flag m_keysBuilt;
    mutable std::vector<Key> m_keys;
    mutable std::once_flag m_orderBuilt;
    mutable std::vector<quint32> m_orderOfRow;
};

}
