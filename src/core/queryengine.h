#pragma once

#include <QString>

#include <functional>
#include <stdexcept>
#include <vector>

#include "indexformat.h"

namespace cald {

class SearchIndex;

// A query the user can correct; the message is shown as is.
class QueryError : public std::runtime_error
{
public:
    explicit QueryError(const QString &message)
        : std::runtime_error(message.toStdString())
        , m_message(message)
    {
    }
    QString message() const
    {
        return m_message;
    }

private:
    QString m_message;
};

// A superseded query; never shown to the user.
class QueryCancelled : public std::runtime_error
{
public:
    QueryCancelled()
        : std::runtime_error("query cancelled")
    {
    }
};

struct SearchResult {
    quint32 record; // ARL row in the collection
    quint32 anchor; // the record's source id in Anchors
    quint32 entry;  // index into Entries
};

/*
 * The source search (search.js, common_search.js) over a SearchIndex.
 *
 * Outside SMART, `.;!()+,[:]<>^_`-{}~` are removed and terms are case and
 * accent folded; SMART codes are matched as typed. `/` separates words.
 * Whitespace and `&` intersect, `|` separates alternatives, "quoted words"
 * must occupy adjacent positions of one structure of a record, `*` matches
 * any run of characters and `?` one character. `|10|`-style advanced filter
 * codes are single terms. Results are records in source order that belong to
 * an entry, with records of the same source id and display (ignoring its
 * leading span) listed once.
 *
 * In an OED2 index (collections OedForms and OedText) terms are folded with
 * foldOed2(), and records whose source id and display are equal are listed
 * once as well.
 *
 * `cancelled`, when set, is polled during evaluation; returning true throws
 * QueryCancelled.
 */
class QueryEngine
{
public:
    explicit QueryEngine(const SearchIndex &index);

    std::vector<SearchResult> search(const QString &query, index::SearchCollection collection, size_t limit = 0,
                                     const std::function<bool()> &cancelled = {}) const;
    // Matching record rows, ascending, before entry filtering and deduplication.
    std::vector<quint32> evaluate(const QString &query, index::SearchCollection collection, const std::function<bool()> &cancelled = {}) const;

private:
    struct Occurrence {
        quint32 record;
        quint32 structure;
        quint32 position;
        auto operator<=>(const Occurrence &) const = default;
    };
    std::vector<quint32> matchingTokens(const QString &term, index::SearchCollection collection, const std::function<bool()> &cancelled) const;
    std::vector<quint32> termRecords(const QString &term, index::SearchCollection collection, const std::function<bool()> &cancelled) const;
    std::vector<Occurrence> termOccurrences(const QString &term, index::SearchCollection collection, const std::function<bool()> &cancelled) const;
    std::vector<quint32> phraseRecords(const QString &text, index::SearchCollection collection, const std::function<bool()> &cancelled) const;

    const SearchIndex &m_index;
};

}
