#include "queryengine.h"

#include <QRegularExpression>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <optional>
#include <string>
#include <unordered_set>

#include "normalize.h"
#include "oed2sgml.h"
#include "searchindex.h"

namespace cald {

using namespace index;

namespace {

// The entry of an OED2 source id "e<entry>[.<sense>|.q<k>]", or NoEntry.
quint32 oedEntryOf(QByteArrayView id)
{
    if (id.size() < 2 || id.front() != 'e') {
        return NoEntry;
    }
    quint64 entry = 0;
    qsizetype i = 1;
    for (; i < id.size() && id[i] >= '0' && id[i] <= '9'; ++i) {
        entry = entry * 10 + quint64(id[i] - '0');
        if (entry >= NoEntry) {
            return NoEntry;
        }
    }
    return i > 1 && (i == id.size() || id[i] == '.') ? quint32(entry) : NoEntry;
}

void poll(const std::function<bool()> &cancelled)
{
    if (cancelled && cancelled()) {
        throw QueryCancelled();
    }
}

// Length of the UTF-8 sequence starting with `lead` (1 for invalid bytes, so
// matching always advances).
int sequenceLength(unsigned char lead)
{
    if (lead < 0xC0) {
        return 1;
    }
    if (lead < 0xE0) {
        return 2;
    }
    if (lead < 0xF0) {
        return 3;
    }
    return 4;
}

// fnmatchcase semantics for `*` and `?` over UTF-8: `?` is one character.
// Iterative with single-star backtracking, linear in practice.
bool globMatch(QByteArrayView pattern, QByteArrayView text)
{
    qsizetype p = 0;
    qsizetype t = 0;
    qsizetype starP = -1;
    qsizetype starT = 0;
    while (t < text.size()) {
        if (p < pattern.size() && pattern[p] == '?') {
            t += sequenceLength(uchar(text[t]));
            ++p;
        } else if (p < pattern.size() && pattern[p] == '*') {
            starP = p++;
            starT = t;
        } else if (p < pattern.size() && pattern[p] == text[t]) {
            ++p;
            ++t;
        } else if (starP >= 0) {
            p = starP + 1;
            starT += sequenceLength(uchar(text[starT]));
            t = starT;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size() && t == text.size();
}

int compareBytes(QByteArrayView a, QByteArrayView b)
{
    const int c = std::memcmp(a.data(), b.data(), size_t(qMin(a.size(), b.size())));
    return c != 0 ? c : (a.size() < b.size() ? -1 : a.size() > b.size() ? 1 : 0);
}

std::vector<quint32> intersect(const std::vector<quint32> &a, const std::vector<quint32> &b)
{
    std::vector<quint32> out;
    std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}

std::vector<quint32> unite(const std::vector<quint32> &a, const std::vector<quint32> &b)
{
    std::vector<quint32> out;
    std::set_union(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}

const QString TooLong = QStringLiteral("The query is too long.");
const QString Malformed = QStringLiteral("Unclosed quotation mark or malformed expression.");
const QString NeedsOperand = QStringLiteral("A search operator needs a word on each side.");
const QString EmptyPhrase = QStringLiteral("A quoted phrase cannot be empty.");

}

QueryEngine::QueryEngine(const SearchIndex &index)
    : m_index(index)
{
}

std::vector<quint32> QueryEngine::matchingTokens(const QString &term, SearchCollection collection, const std::function<bool()> &cancelled) const
{
    // OED2 words are folded further: ligatures written out, stress marks removed.
    const bool oed = collection == OedForms || collection == OedText;
    const QByteArray key = (collection == Smart ? term : oed ? foldOed2(term) : simplify(term)).toUtf8();
    const auto vocabulary = m_index.vocabulary(collection);
    const auto tokenRows = m_index.tokenRows(collection);
    std::vector<quint32> tokens;
    auto take = [&](const VocabularyKey &entry) {
        for (quint32 i = 0; i < entry.tokenCount; ++i) {
            tokens.push_back(tokenRows[entry.firstToken + i]);
        }
    };
    const qsizetype wildcard = std::min(key.indexOf('*') < 0 ? key.size() : key.indexOf('*'), key.indexOf('?') < 0 ? key.size() : key.indexOf('?'));
    // Keys are sorted by bytes: an exact key or a literal prefix is a range.
    const QByteArrayView prefix = QByteArrayView(key).first(wildcard);
    auto first = std::lower_bound(vocabulary.begin(), vocabulary.end(), prefix,
                                  [this](const VocabularyKey &entry, QByteArrayView value) { return compareBytes(m_index.bytes(entry.key), value) < 0; });
    if (wildcard == key.size()) {
        if (first != vocabulary.end() && m_index.bytes(first->key) == QByteArrayView(key)) {
            take(*first);
        }
    } else {
        size_t checked = 0;
        for (auto it = first; it != vocabulary.end(); ++it) {
            const QByteArrayView candidate = m_index.bytes(it->key);
            if (!candidate.startsWith(prefix)) {
                break;
            }
            if (++checked % 8192 == 0) {
                poll(cancelled);
            }
            if (globMatch(key, candidate)) {
                take(*it);
            }
        }
    }
    std::sort(tokens.begin(), tokens.end());
    return tokens;
}

std::vector<quint32> QueryEngine::termRecords(const QString &term, SearchCollection collection, const std::function<bool()> &cancelled) const
{
    std::vector<quint32> records;
    for (quint32 token : matchingTokens(term, collection, cancelled)) {
        m_index.forEachPosting(collection, token, [&](const Posting &posting) { records.push_back(posting.record); });
        if (records.size() > 65536) {
            poll(cancelled);
        }
    }
    std::sort(records.begin(), records.end());
    records.erase(std::unique(records.begin(), records.end()), records.end());
    return records;
}

std::vector<QueryEngine::Occurrence> QueryEngine::termOccurrences(const QString &term, SearchCollection collection,
                                                                 const std::function<bool()> &cancelled) const
{
    std::vector<Occurrence> occurrences;
    for (quint32 token : matchingTokens(term, collection, cancelled)) {
        m_index.forEachPosting(collection, token, [&](const Posting &posting) {
            for (quint32 position : posting.positions) {
                occurrences.push_back({posting.record, posting.structure, position});
            }
        });
        poll(cancelled);
    }
    std::sort(occurrences.begin(), occurrences.end());
    occurrences.erase(std::unique(occurrences.begin(), occurrences.end()), occurrences.end());
    return occurrences;
}

std::vector<quint32> QueryEngine::phraseRecords(const QString &text, SearchCollection collection, const std::function<bool()> &cancelled) const
{
    static const QRegularExpression whitespace(QStringLiteral("\\s+"), QRegularExpression::UseUnicodePropertiesOption);
    const QStringList words = text.split(whitespace, Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        throw QueryError(EmptyPhrase);
    }
    std::vector<std::vector<Occurrence>> postings;
    for (const QString &word : words) {
        postings.push_back(termOccurrences(word, collection, cancelled));
    }
    // A record matches when some position p of the first word in a
    // structure has word k at p + k in the same structure, for every k.
    std::vector<quint32> records;
    for (const Occurrence &start : postings.front()) {
        if (!records.empty() && records.back() == start.record) {
            continue;
        }
        bool all = true;
        for (size_t k = 1; k < postings.size() && all; ++k) {
            const Occurrence wanted{start.record, start.structure, start.position + quint32(k)};
            all = std::binary_search(postings[k].begin(), postings[k].end(), wanted);
        }
        if (all) {
            records.push_back(start.record);
        }
    }
    return records;
}

std::vector<quint32> QueryEngine::evaluate(const QString &rawQuery, SearchCollection collection, const std::function<bool()> &cancelled) const
{
    if (rawQuery.size() > 1000) {
        throw QueryError(TooLong);
    }
    // Keep field-code tokens (|1|), wildcards and quotes; SMART keeps all.
    static const QRegularExpression stripped(QStringLiteral("[.;!()+,\\[:\\]<>^_`\\-{}~]"));
    QString query = collection == Smart ? rawQuery : QString(rawQuery).remove(stripped);
    query = query.trimmed().replace(u'/', u' ');

    static const QRegularExpression lexeme(QStringLiteral("\\s*(\\|\\d+\\||\"[^\"\\n]*\"|[&|]|[^\\s\"&|]+)"),
                                           QRegularExpression::UseUnicodePropertiesOption);
    QStringList lexemes;
    for (qsizetype offset = 0; offset < query.size();) {
        const QRegularExpressionMatch match = lexeme.match(query, offset, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (!match.hasMatch()) {
            throw QueryError(Malformed);
        }
        lexemes.append(match.captured(1));
        offset = match.capturedEnd(0);
    }
    if (lexemes.isEmpty()) {
        return {};
    }
    // Whitespace and & intersect; | closes a group of alternatives.
    std::vector<std::vector<quint32>> groups;
    std::optional<std::vector<quint32>> current;
    bool needOperand = true;
    for (const QString &token : lexemes) {
        if (token == u"&" || token == u"|") {
            if (needOperand) {
                throw QueryError(NeedsOperand);
            }
            if (token == u"|") {
                groups.push_back(std::move(*current));
                current.reset();
            }
            needOperand = true;
            continue;
        }
        poll(cancelled);
        std::vector<quint32> found = token.startsWith(u'"') ? phraseRecords(token.mid(1, token.size() - 2), collection, cancelled)
                                                            : termRecords(token, collection, cancelled);
        current = current ? intersect(*current, found) : std::move(found);
        needOperand = false;
    }
    if (needOperand) {
        throw QueryError(NeedsOperand);
    }
    groups.push_back(std::move(*current));
    std::vector<quint32> result;
    for (const std::vector<quint32> &group : groups) {
        result = unite(result, group);
    }
    return result;
}

std::vector<SearchResult> QueryEngine::search(const QString &query, SearchCollection collection, size_t limit,
                                              const std::function<bool()> &cancelled) const
{
    if (collection == OedForms && limit) {
        // Exact matches come first, so all results are needed before the limit.
        std::vector<SearchResult> all = search(query, collection, 0, cancelled);
        all.resize(std::min(all.size(), limit));
        return all;
    }
    const std::vector<quint32> rows = evaluate(query, collection, cancelled);
    const auto records = m_index.records(collection);
    const auto anchors = m_index.anchors();
    const bool oed = m_index.kind() == IndexKind::Oed2;
    std::vector<SearchResult> results;
    // Same source id and same display after its leading span: listed once.
    std::unordered_set<std::string> seen;
    for (quint32 row : rows) {
        const ArlRecord &record = records[row];
        if (record.anchor == NoEntry) {
            continue;
        }
        const QByteArrayView id = m_index.bytes(record.sourceId);
        const QByteArrayView display = m_index.bytes(record.display).sliced(record.displayBody);
        std::string key;
        key.reserve(size_t(id.size() + display.size() + 1));
        key.append(id.data(), size_t(id.size())).push_back('\0');
        key.append(display.data(), size_t(display.size()));
        if (!seen.insert(std::move(key)).second) {
            continue;
        }
        // An OED2 source id is "e<entry>[.<sense>]": reading the entry from
        // it spares a read of the anchor table per result, which for a
        // common word maps most of that table.
        const quint32 entry = oed ? oedEntryOf(id) : NoEntry;
        results.push_back({row, record.anchor, entry != NoEntry ? entry : anchors[record.anchor].entry});
        if (limit && results.size() >= limit) {
            break;
        }
    }
    if (collection == OedForms) {
        // Forms whose whole text is the query ("set" itself, not "set piece")
        // first, headwords before other forms, each group in the index's
        // folded order.
        static const QRegularExpression operators(QStringLiteral("[\"&|*?]"));
        const QByteArray wanted = oed2BrowseKey(QString(query).remove(operators)).toUtf8();
        const auto exact = std::stable_partition(results.begin(), results.end(), [&](const SearchResult &r) {
            return m_index.bytes(records[r.record].resource) == QByteArrayView(wanted);
        });
        // Among those, entries with that headword before forms inside other entries.
        std::stable_partition(results.begin(), exact, [&](const SearchResult &r) { return records[r.record].recordClass == OedFieldHeadword; });
    }
    return results;
}

}
