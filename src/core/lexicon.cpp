#include "lexicon.h"

#include <QRegularExpression>

#include <algorithm>
#include <cstring>
#include <unordered_set>

#include "normalize.h"
#include "oed2sgml.h"
#include "searchindex.h"

namespace cald {

using namespace index;

namespace {

QByteArray oed2EntryIdBytes(quint32 entry)
{
    return 'e' + QByteArray::number(entry);
}

int compareBytes(QByteArrayView a, QByteArrayView b)
{
    const int c = std::memcmp(a.data(), b.data(), size_t(qMin(a.size(), b.size())));
    return c != 0 ? c : (a.size() < b.size() ? -1 : a.size() > b.size() ? 1 : 0);
}

// Optimal string alignment distance, or bound + 1 once it must exceed bound.
struct DistanceRows {
    std::vector<int> previous2;
    std::vector<int> previous;
    std::vector<int> current;
};

int boundedDistance(std::u32string_view a, std::u32string_view b, int bound, DistanceRows &rows)
{
    const int n = int(a.size());
    const int m = int(b.size());
    if (std::abs(n - m) > bound) {
        return bound + 1;
    }
    auto &[previous2, previous, current] = rows;
    previous2.assign(size_t(m) + 1, bound + 1);
    previous.assign(size_t(m) + 1, bound + 1);
    current.assign(size_t(m) + 1, bound + 1);
    for (int j = 0; j <= std::min(m, bound); ++j) {
        previous[size_t(j)] = j;
    }
    for (int i = 1; i <= n; ++i) {
        current[0] = std::min(i, bound + 1);
        int best = current[0];
        // A path with at most `bound` edits cannot leave this diagonal band.
        const int first = std::max(1, i - bound);
        const int last = std::min(m, i + bound);
        if (first > 1) {
            current[size_t(first - 1)] = bound + 1;
        }
        if (last < m) {
            current[size_t(last + 1)] = bound + 1;
        }
        for (int j = first; j <= last; ++j) {
            const int cost = a[size_t(i - 1)] == b[size_t(j - 1)] ? 0 : 1;
            int value = std::min({previous[size_t(j)] + 1, current[size_t(j - 1)] + 1, previous[size_t(j - 1)] + cost});
            if (i > 1 && j > 1 && a[size_t(i - 1)] == b[size_t(j - 2)] && a[size_t(i - 2)] == b[size_t(j - 1)]) {
                value = std::min(value, previous2[size_t(j - 2)] + 1);
            }
            current[size_t(j)] = value;
            best = std::min(best, value);
        }
        if (best > bound) {
            return bound + 1;
        }
        std::swap(previous2, previous);
        std::swap(previous, current);
    }
    return previous[size_t(m)];
}

// Headword text compared with a word-list label.
QString sameHeadword(const QString &text)
{
    static const QRegularExpression digitComma(QStringLiteral("(?<=\\d),(?=\\d)"));
    return QString(text.trimmed()).remove(digitComma);
}

// SQLite LIKE '%needle%': ASCII letters case-insensitive, others exact.
bool likeContains(QByteArrayView haystack, QByteArrayView needle)
{
    if (needle.isEmpty()) {
        return true;
    }
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
    for (qsizetype i = 0; i + needle.size() <= haystack.size(); ++i) {
        qsizetype k = 0;
        while (k < needle.size() && lower(haystack[i + k]) == lower(needle[k])) {
            ++k;
        }
        if (k == needle.size()) {
            return true;
        }
    }
    return false;
}

}

Lexicon::Lexicon(const SearchIndex &index)
    : m_index(index)
{
}

qint64 Lexicon::count() const
{
    return qint64(m_index.headwords().size());
}

QString Lexicon::label(qint64 row) const
{
    const QString label = m_index.string(m_index.headwords()[size_t(row)].label);
    // OED2 labels are plain text; CALD3 labels are display markup.
    return m_index.kind() == IndexKind::Oed2 ? label : plainText(label);
}

QString Lexicon::key(const QString &typed) const
{
    return m_index.kind() == IndexKind::Oed2 ? oed2BrowseKey(typed) : browseKey(typed);
}

quint32 Lexicon::entryOf(qint64 row) const
{
    if (m_index.kind() != IndexKind::Oed2 || row < 0) {
        return NoEntry;
    }
    const auto entries = m_index.oedHeadwordEntries();
    return row < qint64(entries.size()) ? entries[size_t(row)] : NoEntry;
}

qint64 Lexicon::position(const QString &typed) const
{
    const auto headwords = m_index.headwords();
    const auto order = m_index.headwordOrder();
    if (order.empty()) {
        return -1;
    }
    const QByteArray key = this->key(typed).toUtf8();
    const auto it = std::lower_bound(order.begin(), order.end(), QByteArrayView(key), [&](quint32 row, QByteArrayView value) {
        return compareBytes(m_index.bytes(headwords[row].search), value) < 0;
    });
    return it == order.end() ? qint64(order.back()) : qint64(*it);
}

qint64 Lexicon::orderOf(qint64 row) const
{
    std::call_once(m_orderBuilt, [this] {
        const auto order = m_index.headwordOrder();
        m_orderOfRow.resize(order.size());
        for (size_t i = 0; i < order.size(); ++i) {
            m_orderOfRow[order[i]] = quint32(i);
        }
    });
    return row >= 0 && row < qint64(m_orderOfRow.size()) ? m_orderOfRow[size_t(row)] : -1;
}

qint64 Lexicon::rowAt(qint64 order) const
{
    const auto rows = m_index.headwordOrder();
    return order >= 0 && order < qint64(rows.size()) ? rows[size_t(order)] : -1;
}

std::vector<SearchResult> Lexicon::headwordResults(const QString &label) const
{
    if (m_index.kind() == IndexKind::Oed2) {
        // The entries of the headword rows with exactly this word-list key.
        const QByteArray wanted = key(label).toUtf8();
        const auto headwords = m_index.headwords();
        const auto order = m_index.headwordOrder();
        const auto entries = m_index.oedEntries();
        std::vector<SearchResult> results;
        auto it = std::lower_bound(order.begin(), order.end(), QByteArrayView(wanted), [&](quint32 row, QByteArrayView value) {
            return compareBytes(m_index.bytes(headwords[row].search), value) < 0;
        });
        std::unordered_set<quint32> seen;
        for (; it != order.end() && m_index.bytes(headwords[*it].search) == QByteArrayView(wanted); ++it) {
            const quint32 entry = m_index.oedHeadwordEntries()[*it];
            if (entry < entries.size() && seen.insert(entry).second) {
                results.push_back({NoEntry, m_index.findAnchor(oed2EntryIdBytes(entry)), entry});
            }
        }
        std::sort(results.begin(), results.end(), [](const SearchResult &a, const SearchResult &b) { return a.entry < b.entry; });
        return results;
    }
    static const QRegularExpression letters(QStringLiteral("[^\\W\\d]+"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression wordCharacters(QStringLiteral("\\w+"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression headword(QStringLiteral("<hw>(.*?)</hw>"));
    QStringList words;
    for (const QRegularExpression *pattern : {&letters, &wordCharacters}) {
        for (auto it = pattern->globalMatch(label); it.hasNext();) {
            words.append(it.next().captured());
        }
        if (!words.isEmpty()) {
            break;
        }
    }
    if (words.isEmpty()) {
        return {};
    }
    const QString longest = *std::max_element(words.cbegin(), words.cend(), [](const QString &a, const QString &b) { return a.size() < b.size(); });
    const QByteArray needle = longest.toUtf8();
    const QString wanted = sameHeadword(label);
    const auto records = m_index.records(Dictionary);
    const auto anchors = m_index.anchors();
    std::vector<SearchResult> results;
    std::unordered_set<std::string> seen;
    for (quint32 row = 0; row < records.size(); ++row) {
        const ArlRecord &record = records[row];
        const QByteArrayView display = m_index.bytes(record.display);
        if (record.anchor == NoEntry || !likeContains(display, needle)) {
            continue;
        }
        const QRegularExpressionMatch match = headword.match(QString::fromUtf8(display));
        if (!match.hasMatch() || sameHeadword(plainText(match.captured(1))) != wanted) {
            continue;
        }
        const QByteArrayView id = m_index.bytes(record.sourceId);
        const QByteArrayView body = display.sliced(record.displayBody);
        std::string key(id.data(), size_t(id.size()));
        key.push_back('\0');
        key.append(body.data(), size_t(body.size()));
        if (seen.insert(std::move(key)).second) {
            results.push_back({row, record.anchor, anchors[record.anchor].entry});
        }
    }
    return results;
}

const std::vector<Lexicon::Key> &Lexicon::keys() const
{
    std::call_once(m_keysBuilt, [this] {
        const auto headwords = m_index.headwords();
        const auto order = m_index.headwordOrder();
        QByteArrayView previous;
        for (quint32 row : order) {
            const QByteArrayView key = m_index.bytes(headwords[row].search);
            if (!m_keys.empty() && key == previous) {
                m_keys.back().firstRow = std::min(m_keys.back().firstRow, row);
                continue;
            }
            const QList<uint> ucs4 = QString::fromUtf8(key).toUcs4();
            m_keys.push_back({quint32(m_keyText.size()), quint32(ucs4.size()), row});
            m_keyText.append(ucs4.cbegin(), ucs4.cend());
            previous = key;
        }
        m_keys.shrink_to_fit();
        m_keyText.shrink_to_fit();
    });
    return m_keys;
}

Lexicon::CharacterCounts Lexicon::countCharacters(std::u32string_view text)
{
    CharacterCounts counts{};
    for (const char32_t c : text) {
        quint8 &count = counts[size_t(c % 32)];
        if (count < 255) {
            ++count;
        }
    }
    return counts;
}

QStringList Lexicon::suggestions(const QString &query, int limit) const
{
    const QList<uint> ucs4 = key(query).toUcs4();
    const std::u32string typed(ucs4.cbegin(), ucs4.cend());
    if (typed.empty() || limit <= 0) {
        return {};
    }
    const int bound = typed.size() <= 4 ? 1 : typed.size() <= 8 ? 2 : 3;
    const CharacterCounts typedCounts = countCharacters(typed);
    struct Candidate {
        int distance;
        int lengthDifference;
        size_t key;
    };
    std::vector<Candidate> candidates;
    DistanceRows rows;
    const std::vector<Key> &all = keys();
    for (size_t i = 0; i < all.size(); ++i) {
        const std::u32string_view text = keyText(all[i]);
        if (std::abs(int(text.size()) - int(typed.size())) > bound) {
            continue;
        }
        const CharacterCounts counts = countCharacters(text);
        // One edit changes the bucket counts by at most 2 in total (a
        // substitution moves one count; a transposition none), so keys whose
        // counts differ by more than 2 * bound cannot be within the bound.
        int countDifference = 0;
        for (size_t b = 0; b < typedCounts.size(); ++b) {
            countDifference += std::abs(int(counts[b]) - int(typedCounts[b]));
        }
        if (countDifference > 2 * bound) {
            continue;
        }
        const int distance = boundedDistance(text, typed, bound, rows);
        if (distance <= bound && distance > 0) {
            candidates.push_back({distance, std::abs(int(text.size()) - int(typed.size())), i});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        return std::tie(a.distance, a.lengthDifference, a.key) < std::tie(b.distance, b.lengthDifference, b.key);
    });
    QStringList labels;
    for (const Candidate &candidate : candidates) {
        if (labels.size() >= limit) {
            break;
        }
        labels.append(label(all[candidate.key].firstRow));
    }
    return labels;
}

}
