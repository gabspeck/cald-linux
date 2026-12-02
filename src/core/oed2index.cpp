#include "oed2index.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QTemporaryFile>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <future>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <unistd.h>
#include <zlib.h>

#include "corpuserror.h"
#include "oed2data.h"
#include "oed2entities.h"
#include "oed2sgml.h"
#include "oed2source.h"

namespace cald {

using namespace index;

QString oed2EntryId(quint32 entry)
{
    return u'e' + QString::number(entry);
}

QString oed2SenseId(quint32 entry, quint32 sense)
{
    return sense == 0 ? oed2EntryId(entry) : oed2EntryId(entry) + u'.' + QString::number(sense);
}

QString oed2QuotationId(quint32 entry, quint32 quotation)
{
    return oed2EntryId(entry) + QStringLiteral(".q") + QString::number(quotation);
}

quint32 oed2EntryOfId(QStringView id)
{
    if (id.size() < 2 || id[0] != u'e') {
        return NoEntry;
    }
    const qsizetype dot = id.indexOf(u'.');
    bool ok = false;
    const quint32 entry = id.sliced(1, (dot < 0 ? id.size() : dot) - 1).toUInt(&ok);
    return ok ? entry : NoEntry;
}

QString oed2EntryLabel(const SearchIndex &index, quint32 entry, quint32 sense)
{
    const auto entries = index.oedEntries();
    if (entry >= entries.size()) {
        return {};
    }
    QString label = index.string(entries[entry].label);
    const QString pos = index.string(entries[entry].pos);
    if (!pos.isEmpty()) {
        label += u' ' + pos;
    }
    if (sense > 0 && sense <= entries[entry].senseCount) {
        const QString number = index.string(index.oedSenses()[entries[entry].firstSense + sense - 1].number);
        if (!number.isEmpty()) {
            label += u' ' + number;
        }
    }
    return label;
}

QJsonObject oed2LinkReport(const Oed2Data &data, const SearchIndex &index, const std::function<void(qint64, qint64)> &progress)
{
    static const char *const kinds[] = {"headword", "prec_next", "lemma", "quotation"};
    const auto entries = index.oedEntries();
    const auto links = index.oedLinks();
    const Oed2Entities &entities = Oed2Entities::builtin();
    QJsonArray unresolved;
    QJsonArray ambiguous;
    qint64 resolvedCount = 0;
    qint64 ambiguousCount = 0;
    QHash<QString, std::pair<qint64, qint64>> byKind; // resolved, unresolved
    for (quint32 e = 0; e < entries.size(); ++e) {
        if (progress && (e % 4096 == 0 || e + 1 == entries.size())) {
            progress(e + 1, qint64(entries.size()));
        }
        const OedEntryRecord &entry = entries[e];
        if (entry.linkCount == 0) {
            continue;
        }
        const QByteArray sgml = oed2EntrySgml(data, entry);
        Oed2Scanner scanner(sgml);
        Oed2Token token;
        quint32 k = 0;
        int depth = 0;
        int greek = 0;
        QString text;
        while (scanner.next(token)) {
            if (token.type == Oed2Token::Type::Start) {
                greek += token.name == "gk";
                if (token.name == "xr") {
                    ++depth;
                    text.clear();
                } else if (depth > 0 && token.name == "hm") {
                    text += u'^';
                }
                continue;
            }
            if (token.type == Oed2Token::Type::Text) {
                if (depth > 0) {
                    appendOed2Text(text, token.text, greek > 0, entities);
                }
                continue;
            }
            greek -= token.name == "gk";
            if (token.name != "xr" || depth == 0 || --depth > 0) {
                continue;
            }
            if (k >= entry.linkCount) {
                break;
            }
            const OedLinkRecord &link = links[entry.firstLink + k++];
            const QString kind = QString::fromLatin1(kinds[qMin<int>(link.kind, 3)]);
            const QJsonObject item{{QStringLiteral("entry"), oed2EntryId(e)}, {QStringLiteral("label"), oed2EntryLabel(index, e)},
                                   {QStringLiteral("kind"), kind}, {QStringLiteral("text"), text.simplified().normalized(QString::NormalizationForm_C)}};
            if (link.entry == NoEntry) {
                ++byKind[kind].second;
                unresolved.append(item);
            } else {
                ++resolvedCount;
                ++byKind[kind].first;
                if (link.ambiguous) {
                    ++ambiguousCount;
                    QJsonObject chosen = item;
                    chosen.insert(QStringLiteral("target"), oed2SenseId(link.entry, link.sense));
                    chosen.insert(QStringLiteral("target_label"), oed2EntryLabel(index, link.entry, link.sense));
                    ambiguous.append(chosen);
                }
            }
        }
    }
    QJsonObject kindsReport;
    for (auto it = byKind.cbegin(); it != byKind.cend(); ++it) {
        kindsReport.insert(it.key(), QJsonObject{{QStringLiteral("resolved"), it->first}, {QStringLiteral("unresolved"), it->second}});
    }
    const qint64 total = qint64(links.size());
    return {{QStringLiteral("links"), total},
            {QStringLiteral("resolved"), resolvedCount},
            {QStringLiteral("unresolved"), qint64(unresolved.size())},
            {QStringLiteral("ambiguous"), ambiguousCount},
            {QStringLiteral("resolved_percent"), total ? qRound(resolvedCount * 1000.0 / double(total)) / 10.0 : 100.0},
            {QStringLiteral("by_kind"), kindsReport},
            {QStringLiteral("unresolved_references"), unresolved},
            {QStringLiteral("ambiguous_references"), ambiguous}};
}

QByteArray oed2MetadataIdentity(const Oed2Location &location)
{
    const QFileInfo info(location.path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QFile::encodeName(info.canonicalFilePath()));
    hash.addData(QByteArrayView("\0", 1));
    const QByteArray fields = QByteArray::number(info.size()) + ' ' + QByteArray::number(info.lastModified(QTimeZone::UTC).toMSecsSinceEpoch())
        + ' ' + QByteArray::number(location.offset) + ' ' + QByteArray::number(location.size);
    hash.addData(fields);
    return hash.result().toHex();
}

bool oed2OutputInsideSource(const Oed2Location &location, const QString &output)
{
    const QFileInfo target(output);
    const QString folder = QDir(target.absolutePath()).canonicalPath();
    const QString path = folder.isEmpty() ? target.absoluteFilePath() : folder + u'/' + target.fileName();
    const QString source = QFileInfo(location.path).canonicalFilePath();
    if (path == source) {
        return true;
    }
    if (location.form == Oed2Location::Form::Folder) {
        const QString sourceFolder = QFileInfo(source).absolutePath();
        return path.startsWith(sourceFolder + u'/');
    }
    return false;
}

QByteArray oed2EntrySgml(const Oed2Data &data, const OedEntryRecord &entry)
{
    const QByteArray text = data.text(entry.firstWord, entry.firstWord + entry.wordCount);
    if (quint64(entry.skip) + entry.length > quint64(text.size())) {
        throw CorpusError(QStringLiteral("%1: the search index does not match the disc; rebuild it").arg(data.label()));
    }
    return text.sliced(entry.skip, entry.length);
}

namespace {

void putVarint(QByteArray &out, quint64 value)
{
    while (value >= 0x80) {
        out.append(char((value & 0x7f) | 0x80));
        value >>= 7;
    }
    out.append(char(value));
}

QString superscript(QStringView digits)
{
    static constexpr char16_t table[10] = {u'⁰', u'¹', u'²', u'³', u'⁴', u'⁵', u'⁶', u'⁷', u'⁸', u'⁹'};
    QString out;
    for (QChar c : digits) {
        out += c >= u'0' && c <= u'9' ? QChar(table[c.unicode() - u'0']) : c;
    }
    return out;
}

// The element kinds the index builder distinguishes.
enum class Tag : quint8 {
    Other, E, Ve, Hg, Hw, Ps, Hm, Pr, Ph, Vf, Bl, Il, Sense, Xr, X, Xs, Rx, Xi, Xd, Q, Qd, Qt, Gk, Etym, Et, A, W, Lc, Cf, La, Gr, N, P, L, Qp, Sub
};

Tag tagOf(QByteArrayView name)
{
    static const std::unordered_map<std::string, Tag> tags{
        {"e", Tag::E},       {"ve", Tag::Ve},     {"hg", Tag::Hg},     {"hw", Tag::Hw},     {"ps", Tag::Ps},     {"hm", Tag::Hm},
        {"pr", Tag::Pr},     {"ph", Tag::Ph},     {"vf", Tag::Vf},     {"bl", Tag::Bl},     {"il", Tag::Il},     {"xr", Tag::Xr},
        {"x", Tag::X},       {"xs", Tag::Xs},     {"rx", Tag::Rx},     {"xi", Tag::Xi},     {"xd", Tag::Xd},     {"q", Tag::Q},
        {"qd", Tag::Qd},     {"qt", Tag::Qt},     {"gk", Tag::Gk},     {"etym", Tag::Etym}, {"et", Tag::Et},     {"a", Tag::A},
        {"w", Tag::W},       {"lc", Tag::Lc},     {"cf", Tag::Cf},     {"la", Tag::La},     {"gr", Tag::Gr},     {"n", Tag::N},
        {"p", Tag::P},       {"l", Tag::L},       {"qp", Tag::Qp},     {"sub", Tag::Sub},   {"s0", Tag::Sense},  {"s1", Tag::Sense},
        {"s2", Tag::Sense},  {"s3", Tag::Sense},  {"s4", Tag::Sense},  {"s5", Tag::Sense},  {"s6", Tag::Sense},  {"s7a", Tag::Sense},
        {"s7n", Tag::Sense}, {"sn", Tag::Sense},  {"sgk", Tag::Sense},
    };
    const auto it = tags.find(std::string(name.data(), size_t(name.size())));
    return it == tags.end() ? Tag::Other : it->second;
}

quint8 senseLevel(QByteArrayView name)
{
    if (name == "sn") {
        return 8;
    }
    if (name == "sgk") {
        return 7;
    }
    return quint8(name[1] - '0');
}

quint32 fieldOf(Tag tag)
{
    switch (tag) {
    case Tag::Hw:
        return OedFieldHeadword;
    case Tag::Vf:
        return OedFieldVariant;
    case Tag::Bl:
        return OedFieldLemma;
    case Tag::Il:
        return OedFieldPhrase;
    case Tag::Etym:
    case Tag::Et:
        return OedFieldEtymology;
    case Tag::Qt:
        return OedFieldQuotation;
    case Tag::A:
        return OedFieldAuthor;
    case Tag::W:
        return OedFieldWork;
    case Tag::Qd:
        return OedFieldDate;
    case Tag::Lc:
        return OedFieldLocation;
    case Tag::Cf:
        return OedFieldCited;
    case Tag::La:
    case Tag::Gr:
    case Tag::Ps:
        return OedFieldLabel;
    case Tag::N:
        return OedFieldNote;
    case Tag::Sense:
    case Tag::Sub:
        return OedFieldDefinition;
    default:
        return quint32(-1);
    }
}

// Elements whose start or end separates words for phrase matching.
bool separates(Tag tag)
{
    switch (tag) {
    case Tag::Q:
    case Tag::Qt:
    case Tag::Qp:
    case Tag::Sense:
    case Tag::Etym:
    case Tag::N:
    case Tag::P:
    case Tag::L:
    case Tag::Sub:
    case Tag::Hg:
    case Tag::Vf:
    case Tag::Bl:
    case Tag::Il:
    case Tag::Cf:
    case Tag::A:
    case Tag::W:
    case Tag::Lc:
    case Tag::Qd:
        return true;
    default:
        return false;
    }
}

quint8 statusOf(QByteArrayView attributes)
{
    const QByteArrayView status = oed2Attribute(attributes, "st");
    if (status == "obs") {
        return OedObsolete;
    }
    if (status == "ali") {
        return OedAlien;
    }
    if (status == "err") {
        return OedErroneous;
    }
    if (status == "spu") {
        return OedSpurious;
    }
    return OedCurrent;
}

// The segments of a sense number path or of a reference's sense numbers:
// "(vi)" and "III." are "vi" and "III".
QStringList numberSegments(const QString &text)
{
    QStringList out;
    for (QString part : text.split(u'.', Qt::SkipEmptyParts)) {
        part.remove(u'(').remove(u')');
        part = part.trimmed();
        if (!part.isEmpty()) {
            out.append(part);
        }
    }
    return out;
}

// A headword's key for cross-references: the word-list key, with a leading
// or trailing hyphen kept, so "-logy" and "de-" find the affixes and not
// "logy" and "de".
QString shapeKey(const QString &text)
{
    const QString trimmed = text.simplified();
    QString key = oed2BrowseKey(trimmed);
    if (trimmed.startsWith(u'-')) {
        key.prepend(u'-');
    }
    if (trimmed.endsWith(u'-')) {
        key.append(u'-');
    }
    return key;
}

quint32 dateKey(const QString &text)
{
    const QByteArray folded = foldOed2(QString(text).remove(u' ')).toUtf8();
    return quint32(qHash(folded));
}

// (token, record, structure, position), sorted in this order.
struct Tuple {
    quint32 token;
    quint32 record;
    quint32 structure;
    quint32 position;
    auto operator<=>(const Tuple &) const = default;
};

class RunReader
{
public:
    explicit RunReader(const QString &path)
        : m_file(path)
    {
        if (!m_file.open(QIODevice::ReadOnly)) {
            throw IndexError(QStringLiteral("Cannot read %1: %2").arg(path, m_file.errorString()));
        }
    }
    bool next(Tuple &tuple)
    {
        if (!fill()) {
            return false;
        }
        const quint32 tokenDelta = quint32(varint());
        if (tokenDelta) {
            m_previous.record = 0;
        }
        tuple.token = m_previous.token + tokenDelta;
        tuple.record = m_previous.record + quint32(varint());
        tuple.structure = quint32(varint());
        tuple.position = quint32(varint());
        m_previous = tuple;
        return true;
    }

private:
    bool fill()
    {
        if (m_at + 32 <= m_buffer.size()) {
            return true;
        }
        m_buffer = m_buffer.mid(m_at) + m_file.read(1 << 20);
        m_at = 0;
        return m_at < m_buffer.size();
    }
    quint64 varint()
    {
        quint64 value = 0;
        int shift = 0;
        while (m_at < m_buffer.size()) {
            const uchar byte = uchar(m_buffer[m_at++]);
            value |= quint64(byte & 0x7f) << shift;
            if (!(byte & 0x80)) {
                return value;
            }
            shift += 7;
        }
        throw IndexError(QStringLiteral("A temporary run file of the OED2 index build is damaged"));
    }

    QFile m_file;
    QByteArray m_buffer;
    qsizetype m_at = 0;
    Tuple m_previous{};
};

// Writes sections one after another, then the header and section table.
class SectionWriter
{
public:
    SectionWriter(QFileDevice &file, int sections)
        : m_file(file)
        , m_offset(qint64(sizeof(Header) + size_t(sections) * sizeof(SectionEntry)))
        , m_count(sections)
    {
        m_ok = m_file.write(QByteArray(m_offset, char(0))) == m_offset;
    }
    void begin(quint32 id)
    {
        static const char zeros[8] = {};
        const qint64 aligned = (m_offset + 7) & ~qint64(7);
        put(zeros, aligned - m_offset);
        m_table.push_back({id, quint32(crc32(0, nullptr, 0)), quint64(m_offset), 0});
    }
    void write(QByteArrayView bytes)
    {
        SectionEntry &entry = m_table.back();
        entry.crc32 = quint32(crc32(entry.crc32, reinterpret_cast<const Bytef *>(bytes.data()), uInt(bytes.size())));
        entry.length += quint64(bytes.size());
        put(bytes.data(), bytes.size());
    }
    template<typename T>
    void array(quint32 id, const std::vector<T> &values)
    {
        begin(id);
        const char *data = reinterpret_cast<const char *>(values.data());
        const qint64 size = qint64(values.size() * sizeof(T));
        for (qint64 done = 0; done < size; done += 1 << 30) {
            write(QByteArrayView(data + done, qMin<qint64>(size - done, 1 << 30)));
        }
    }
    bool finish(const QByteArray &identity, const QByteArray &contentHash)
    {
        if (!m_ok || int(m_table.size()) != m_count) {
            return false;
        }
        Header header{};
        std::memcpy(header.magic, OedMagic, sizeof(OedMagic));
        header.version = OedFormatVersion;
        header.byteOrder = ByteOrderMark;
        header.sectionCount = quint32(m_table.size());
        header.fileSize = quint64(m_offset);
        std::memcpy(header.metadataIdentity, identity.constData(), qMin<size_t>(sizeof(header.metadataIdentity), size_t(identity.size())));
        std::memcpy(header.contentHash, contentHash.constData(), qMin<size_t>(sizeof(header.contentHash), size_t(contentHash.size())));
        if (!m_file.seek(0) || m_file.write(reinterpret_cast<const char *>(&header), sizeof(header)) != qint64(sizeof(header))) {
            return false;
        }
        const qint64 tableBytes = qint64(m_table.size() * sizeof(SectionEntry));
        return m_file.write(reinterpret_cast<const char *>(m_table.data()), tableBytes) == tableBytes;
    }

private:
    void put(const char *data, qint64 size)
    {
        if (size > 0 && m_file.write(data, size) != size) {
            m_ok = false;
        }
        m_offset += size;
    }

    QFileDevice &m_file;
    qint64 m_offset;
    int m_count;
    bool m_ok = true;
    std::vector<SectionEntry> m_table;
};

// Bytes kept until the build ends, in chunks that never move.
class Arena
{
public:
    std::string_view add(QByteArrayView bytes)
    {
        const qsizetype size = bytes.size();
        if (m_chunks.empty() || m_used + size > m_capacity) {
            m_capacity = std::max<qsizetype>(1 << 20, size);
            m_chunks.push_back(std::make_unique<char[]>(size_t(m_capacity)));
            m_used = 0;
        }
        char *at = m_chunks.back().get() + m_used;
        if (size) {
            std::memcpy(at, bytes.data(), size_t(size));
        }
        m_used += size;
        return {at, size_t(size)};
    }

private:
    std::vector<std::unique_ptr<char[]>> m_chunks;
    qsizetype m_used = 0;
    qsizetype m_capacity = 0;
};

std::string_view view(const QByteArray &bytes)
{
    return {bytes.constData(), size_t(bytes.size())};
}

quint64 keyHash(const QString &key)
{
    const QByteArray utf8 = key.toUtf8();
    // 0 means "none" in the pending links.
    return std::max<quint64>(1, std::hash<std::string_view>{}(view(utf8)));
}

// The index's string pool, in chunks so it never doubles in memory while it
// grows; a string never spans two chunks.
class Pool
{
public:
    StrRef add(QByteArrayView utf8)
    {
        constexpr qsizetype Chunk = 16 << 20;
        if (m_chunks.empty() || m_chunks.back().size() + utf8.size() > m_chunks.back().capacity()) {
            m_starts.push_back(m_total);
            m_chunks.emplace_back();
            m_chunks.back().reserve(std::max(Chunk, utf8.size()));
        }
        const StrRef ref{quint32(m_total), quint32(utf8.size())};
        m_chunks.back().append(utf8);
        m_total += utf8.size();
        if (m_total > std::numeric_limits<quint32>::max()) {
            throw IndexError(QStringLiteral("The OED2 search index string pool is too large"));
        }
        return ref;
    }
    QByteArrayView bytes(StrRef ref) const
    {
        const auto it = std::upper_bound(m_starts.cbegin(), m_starts.cend(), qint64(ref.offset));
        const size_t chunk = size_t(it - m_starts.cbegin()) - 1;
        return QByteArrayView(m_chunks[chunk]).sliced(qint64(ref.offset) - m_starts[chunk], ref.length);
    }
    const std::vector<QByteArray> &chunks() const
    {
        return m_chunks;
    }

private:
    std::vector<QByteArray> m_chunks;
    std::vector<qint64> m_starts;
    qint64 m_total = 0;
};

class Builder
{
public:
    Builder(const Oed2Data &data, const QString &runFolder, const QString &runPrefix, const IndexBuildOptions &options)
        : m_data(data)
        , m_entities(Oed2Entities::builtin())
        , m_runFolder(runFolder)
        , m_runPrefix(runPrefix)
        , m_options(options)
    {
    }
    ~Builder()
    {
        for (const QString &run : m_runs) {
            QFile::remove(run);
        }
    }

    void scan();
    void resolveLinks();
    bool write(QFileDevice &file, const QByteArray &identity, const QByteArray &contentHash);
    QJsonObject counts() const
    {
        return m_counts;
    }

private:
    struct BlockText {
        qint64 globalStart;
        qsizetype index;
        quint32 firstWord;
        QList<quint32> wordStarts;
        qsizetype size;
    };
    struct Open {
        Tag tag;
        quint32 field;
    };
    struct Capture {
        Tag tag;
        int depth; // stack size when it opened
        QString text;
    };
    struct TextRecord {
        quint32 entry;
        quint32 sense; // 0 for the entry head
    };
    struct FormRecord {
        quint32 entry;
        quint32 sense;
        quint32 field;
        std::string_view form; // UTF-8, in m_scratch
        std::string_view key;
    };
    // A cross-reference as its keys: hashes of folded text (0: absent).
    struct PendingLink {
        quint32 entry = 0;
        quint32 date = 0; // of <xd>
        quint16 homograph = 0;
        quint8 rx = 0;    // 0 none, 1 prec., 2 next, 3 other
        bool hasDate = false;
        bool hasTarget = false; // an <x>, <rx>, <xi> or <xd>
        // "quot." alone: the next quotation, when it is in this sense.
        bool nextQuotation = false;
        quint32 sense = 0;      // the sense the reference is in
        quint32 quotations = 0; // quotations of the entry before it
        quint64 x = 0;
        quint64 xShape = 0;
        quint64 xiLemma = 0;
        quint64 xiHeadword = 0;
        std::string_view ps; // folded part of speech, in m_scratch
        std::string_view xs; // sense numbers joined by '.'
    };
    struct Lemma {
        quint32 entry;
        quint32 sense;
        quint64 key;
    };
    struct Quotation {
        quint32 sense;
        quint32 date;
    };
    struct EntryState {
        quint32 ordinal = 0;
        qint64 start = 0;
        quint8 kind = OedMain;
        quint8 status = OedCurrent;
        QStringList headwords;
        QString pos;
        QString posKey;
        int homograph = 0;
        bool seenPs = false;
        bool inHg = false;
        quint32 senses = 0;
        quint32 quotations = 0;
        quint32 textRecord = 0;
        quint32 position = 0;
        std::vector<QString> senseNumbers; // of the open senses, outermost first
        std::vector<int> senseDepths;      // stack size at each open sense
    };

    void checkCancelled() const
    {
        if (m_options.cancel && m_options.cancel->load(std::memory_order_relaxed)) {
            throw IndexCancelled();
        }
    }
    void progress(const QString &stage, qint64 done, qint64 total) const
    {
        if (m_options.progress) {
            m_options.progress(stage, done, total);
        }
    }
    StrRef add(const QString &text)
    {
        return m_pool.add(text.toUtf8());
    }
    StrRef addShared(const QString &text)
    {
        if (const auto it = m_shared.find(text); it != m_shared.end()) {
            return it->second;
        }
        const StrRef ref = add(text);
        m_shared.emplace(text, ref);
        return ref;
    }
    QString string(StrRef ref) const
    {
        return QString::fromUtf8(m_pool.bytes(ref));
    }
    std::pair<quint32, qint64> wordAt(qint64 global) const;
    void process(const Oed2Token &token, qint64 global);
    void startTag(Tag tag, QByteArrayView name, QByteArrayView attributes, qint64 global);
    void endTag(Tag tag, qint64 global);
    void text(QByteArrayView raw);
    void startEntry(Tag tag, QByteArrayView attributes, qint64 global);
    void endEntry(qint64 global);
    void newTextRecord(quint32 sense);
    void flushRun();
    quint32 textToken(const QString &key);
    void addForm(Tag tag, const QString &text);
    bool writeTextPostings(SectionWriter &writer, std::vector<quint64> &offsets);

    const Oed2Data &m_data;
    const Oed2Entities &m_entities;
    QString m_runFolder;
    QString m_runPrefix;
    const IndexBuildOptions &m_options;

    Pool m_pool;
    Arena m_scratch; // build-only text: form keys, folded labels
    std::unordered_map<QString, StrRef> m_shared;
    std::deque<BlockText> m_blocks;

    std::vector<Open> m_stack;
    std::vector<Capture> m_captures;
    int m_greek = 0;
    int m_unindexed = 0; // open <pr>/<ph>: pronunciations are not words
    bool m_inEntry = false;
    EntryState m_entry;

    std::vector<OedEntryRecord> m_entries;
    std::vector<std::string_view> m_posKeys;
    std::vector<OedSenseRecord> m_senses;
    std::vector<std::pair<quint32, std::string_view>> m_headwordRows; // entry, word-list key
    std::vector<std::pair<quint32, quint64>> m_headwordShapes;        // entry, hash of shapeKey()
    std::vector<quint64> m_firstShape; // per entry: hash of its first headword's shapeKey()
    QString m_linkSenses; // <xs> text of the open <xr>
    qint64 m_hwElements = 0;
    std::vector<TextRecord> m_textRecords;
    std::vector<FormRecord> m_forms;
    std::vector<PendingLink> m_pendingLinks;
    std::vector<OedLinkRecord> m_links;
    std::vector<Lemma> m_lemmas;
    std::vector<quint32> m_firstLemma;
    std::vector<Quotation> m_quotations;
    std::vector<quint32> m_firstQuotation;

    Arena m_tokenArena;
    std::unordered_map<std::string_view, quint32> m_textTokens;
    std::vector<std::string_view> m_textKeys;
    std::vector<Tuple> m_textTuples;
    QStringList m_runs;
    qint64 m_textPositions = 0;

    QJsonObject m_counts;
};

std::pair<quint32, qint64> Builder::wordAt(qint64 global) const
{
    for (size_t b = m_blocks.size(); b-- > 0;) {
        const BlockText &block = m_blocks[b];
        if (global < block.globalStart) {
            continue;
        }
        const qint64 local = global - block.globalStart;
        const auto it = std::upper_bound(block.wordStarts.cbegin(), block.wordStarts.cend(), quint32(local));
        const qsizetype index = it - block.wordStarts.cbegin() - 1;
        if (index >= 0) {
            return {block.firstWord + quint32(index), block.globalStart + block.wordStarts.at(index)};
        }
        if (block.index == 0) {
            return {0, 0};
        }
        if (b == 0 || m_blocks[b - 1].wordStarts.isEmpty()) {
            break;
        }
        const BlockText &previous = m_blocks[b - 1];
        return {block.firstWord - 1, previous.globalStart + previous.wordStarts.back()};
    }
    throw IndexError(QStringLiteral("OED2 index build: text offset %1 is outside the decoded blocks").arg(global));
}

quint32 Builder::textToken(const QString &key)
{
    const QByteArray utf8 = key.toUtf8();
    if (const auto it = m_textTokens.find(view(utf8)); it != m_textTokens.end()) {
        return it->second;
    }
    const std::string_view stored = m_tokenArena.add(utf8);
    const quint32 token = quint32(m_textKeys.size());
    m_textTokens.emplace(stored, token);
    m_textKeys.push_back(stored);
    return token;
}

void Builder::newTextRecord(quint32 sense)
{
    m_entry.textRecord = quint32(m_textRecords.size());
    m_entry.position = 0;
    m_textRecords.push_back({m_entry.ordinal, sense});
}

void Builder::startEntry(Tag tag, QByteArrayView attributes, qint64 global)
{
    m_inEntry = true;
    m_entry = EntryState();
    m_entry.ordinal = quint32(m_entries.size());
    m_entry.start = global;
    m_entry.kind = tag == Tag::Ve ? OedCrossReference : OedMain;
    m_entry.status = statusOf(attributes);
    m_firstLemma.push_back(quint32(m_lemmas.size()));
    m_firstQuotation.push_back(quint32(m_quotations.size()));
    OedEntryRecord record{};
    // Long entries span many blocks: place the start while its block is decoded.
    const auto [firstWord, markerStart] = wordAt(global);
    record.firstWord = firstWord;
    record.skip = quint32(global - markerStart);
    record.firstSense = quint32(m_senses.size());
    record.firstLink = quint32(m_links.size());
    record.kind = m_entry.kind;
    record.status = m_entry.status;
    m_entries.push_back(record);
    m_posKeys.emplace_back();
    m_firstShape.push_back(0);
    newTextRecord(0);
}

void Builder::endEntry(qint64 global)
{
    OedEntryRecord &record = m_entries.back();
    const quint32 lastWord = wordAt(global - 1).first;
    record.wordCount = lastWord - record.firstWord + 1;
    record.length = quint32(global - m_entry.start);
    record.senseCount = m_entry.senses;
    record.linkCount = quint32(m_links.size()) - record.firstLink;
    record.homograph = quint16(m_entry.homograph);
    if (!m_entry.headwords.isEmpty()) {
        record.label = add(m_entry.headwords.join(QStringLiteral(", ")).normalized(QString::NormalizationForm_C));
    }
    record.pos = addShared(m_entry.pos.simplified().normalized(QString::NormalizationForm_C));
    m_posKeys.back() = m_scratch.add(m_entry.posKey.toUtf8());
    m_inEntry = false;
}

void Builder::addForm(Tag tag, const QString &raw)
{
    const QString text = raw.simplified().normalized(QString::NormalizationForm_C);
    if (text.isEmpty()) {
        return;
    }
    const quint32 field = fieldOf(tag);
    // Quotations and lemmas after a sense's end tag still belong to it.
    const quint32 sense = m_entry.senses;
    m_forms.push_back({m_entry.ordinal, tag == Tag::Hw ? 0 : sense, field, m_scratch.add(text.toUtf8()), m_scratch.add(oed2BrowseKey(text).toUtf8())});
    if (tag == Tag::Bl || tag == Tag::Il) {
        m_lemmas.push_back({m_entry.ordinal, sense, keyHash(foldOed2(QString(text).remove(u' ')))});
    }
}

void Builder::text(QByteArrayView raw)
{
    if (!m_inEntry) {
        return;
    }
    thread_local QString mapped;
    mapped.clear();
    appendOed2Text(mapped, raw, m_greek > 0, m_entities);
    // Captured element text; a homograph number goes to its <hm>, to an
    // enclosing <ps> as a superscript, and not to the headword it follows.
    const bool inHm = !m_stack.empty() && m_stack.back().tag == Tag::Hm;
    for (Capture &capture : m_captures) {
        if (inHm && capture.tag == Tag::Ps) {
            capture.text += superscript(mapped);
        } else if (inHm && capture.tag != Tag::Hm) {
            continue;
        } else {
            capture.text += mapped;
        }
    }
    if (m_unindexed > 0) {
        return;
    }
    quint32 field = OedFieldText;
    for (auto it = m_stack.rbegin(); it != m_stack.rend(); ++it) {
        if (it->field != quint32(-1)) {
            field = it->field;
            break;
        }
    }
    const quint32 record = m_entry.textRecord;
    forEachOed2Word(mapped, [&](QStringView word) {
        const QString joined = foldOed2(word);
        if (joined.isEmpty()) {
            return;
        }
        const quint32 position = m_entry.position++;
        const quint32 token = textToken(joined);
        m_textTuples.push_back({token, record, field, position});
        if (word.contains(u'-')) {
            for (QStringView part : word.split(u'-', Qt::SkipEmptyParts)) {
                const QString folded = foldOed2(part);
                if (!folded.isEmpty() && folded != joined) {
                    m_textTuples.push_back({textToken(folded), record, field, position});
                }
            }
        }
    });
}

void Builder::startTag(Tag tag, QByteArrayView name, QByteArrayView attributes, qint64 global)
{
    if (tag == Tag::E || tag == Tag::Ve) {
        startEntry(tag, attributes, global);
    }
    if (!m_inEntry) {
        return;
    }
    if (separates(tag)) {
        ++m_entry.position;
    }
    switch (tag) {
    case Tag::Gk:
        ++m_greek;
        break;
    case Tag::Pr:
    case Tag::Ph:
        ++m_unindexed;
        break;
    case Tag::Hg:
        m_entry.inHg = true;
        break;
    case Tag::Sense: {
        QString number = QString::fromLatin1(oed2Attribute(attributes, "num"));
        QStringList path;
        for (const QString &open : m_entry.senseNumbers) {
            if (!open.isEmpty()) {
                path.append(open);
            }
        }
        if (!number.isEmpty()) {
            path.append(number);
        }
        ++m_entry.senses;
        m_senses.push_back({m_entry.ordinal, quint32(global - m_entry.start), addShared(path.join(u'.')), senseLevel(name), statusOf(attributes), 0, 0});
        m_entry.senseNumbers.push_back(number);
        m_entry.senseDepths.push_back(int(m_stack.size()));
        newTextRecord(m_entry.senses);
        break;
    }
    case Tag::Q:
        ++m_entry.quotations;
        m_quotations.push_back({m_entry.senses, 0});
        break;
    case Tag::Xr:
        m_pendingLinks.emplace_back();
        m_pendingLinks.back().entry = m_entry.ordinal;
        m_pendingLinks.back().sense = m_entry.senses;
        m_pendingLinks.back().quotations = m_entry.quotations;
        m_linkSenses.clear();
        m_links.push_back({NoEntry, 0, 0, OedLinkHeadword, 0, 0});
        break;
    default:
        break;
    }
    switch (tag) {
    case Tag::Hw:
    case Tag::Ps:
    case Tag::Hm:
    case Tag::Vf:
    case Tag::Bl:
    case Tag::Il:
    case Tag::X:
    case Tag::Xs:
    case Tag::Rx:
    case Tag::Xi:
    case Tag::Xd:
    case Tag::Qd:
    case Tag::Xr:
        m_captures.push_back({tag, int(m_stack.size()), {}});
        break;
    default:
        break;
    }
    m_stack.push_back({tag, fieldOf(tag)});
}

void Builder::endTag(Tag tag, qint64 global)
{
    if (!m_inEntry) {
        return;
    }
    // Close back to the matching element (the disc closes every element).
    while (!m_stack.empty()) {
        const Open open = m_stack.back();
        m_stack.pop_back();
        if (!m_captures.empty() && m_captures.back().depth == int(m_stack.size())) {
            Capture capture = std::move(m_captures.back());
            m_captures.pop_back();
            const bool inXr = std::any_of(m_stack.cbegin(), m_stack.cend(), [](const Open &o) { return o.tag == Tag::Xr; });
            switch (capture.tag) {
            case Tag::Hw: {
                // A later headword written with a leading hyphen ("avocet,
                // -set") abbreviates a spelling of the first: a variant form,
                // not a word-list row of its own.
                const QString headword = capture.text.simplified();
                const bool abbreviated = !m_entry.headwords.isEmpty() && headword.startsWith(u'-');
                if (m_entry.inHg) {
                    ++m_hwElements;
                    if (m_entry.headwords.isEmpty()) {
                        m_firstShape.back() = keyHash(shapeKey(headword));
                    }
                    m_entry.headwords.append(headword);
                    if (!abbreviated) {
                        m_headwordRows.emplace_back(m_entry.ordinal, m_scratch.add(oed2BrowseKey(headword.normalized(QString::NormalizationForm_C)).toUtf8()));
                        m_headwordShapes.emplace_back(m_entry.ordinal, keyHash(shapeKey(headword)));
                    }
                }
                addForm(abbreviated ? Tag::Vf : Tag::Hw, capture.text);
                break;
            }
            case Tag::Vf:
            case Tag::Bl:
            case Tag::Il:
                addForm(capture.tag, capture.text);
                break;
            case Tag::Ps:
                if (inXr) {
                    const QString key = foldOed2(QString(capture.text).remove(QRegularExpression(QStringLiteral("[⁰¹²³⁴⁵⁶⁷⁸⁹,]"))).simplified());
                    m_pendingLinks.back().ps = m_scratch.add(key.toUtf8());
                } else if (m_entry.inHg && !m_entry.seenPs) {
                    m_entry.seenPs = true;
                    m_entry.pos = capture.text;
                }
                break;
            case Tag::Hm:
                if (inXr) {
                    if (m_pendingLinks.back().homograph == 0) {
                        m_pendingLinks.back().homograph = quint16(capture.text.trimmed().toUInt());
                    }
                } else if (m_entry.inHg && m_entry.homograph == 0) {
                    m_entry.homograph = capture.text.trimmed().toInt();
                }
                break;
            case Tag::X:
                if (inXr && m_pendingLinks.back().x == 0 && !oed2BrowseKey(capture.text).isEmpty()) {
                    m_pendingLinks.back().x = keyHash(oed2BrowseKey(capture.text));
                    m_pendingLinks.back().xShape = keyHash(shapeKey(capture.text));
                }
                break;
            case Tag::Xs:
                if (inXr) {
                    m_linkSenses += u'.' + capture.text;
                }
                break;
            case Tag::Rx:
                if (inXr) {
                    const QString rx = capture.text.simplified();
                    m_pendingLinks.back().rx = rx.startsWith(u"prec") ? 1 : rx.startsWith(u"next") ? 2 : 3;
                }
                break;
            case Tag::Xi:
                if (inXr && !capture.text.simplified().isEmpty()) {
                    m_pendingLinks.back().xiLemma = keyHash(foldOed2(QString(capture.text).remove(u' ')));
                    m_pendingLinks.back().xiHeadword = keyHash(oed2BrowseKey(capture.text));
                }
                break;
            case Tag::Xd:
                if (inXr) {
                    m_pendingLinks.back().date = dateKey(capture.text);
                    m_pendingLinks.back().hasDate = true;
                }
                break;
            case Tag::Xr:
                if (!m_pendingLinks.empty()) {
                    m_pendingLinks.back().nextQuotation = capture.text.simplified() == u"quot.";
                }
                break;
            case Tag::Qd:
                if (!m_quotations.empty() && m_entry.quotations > 0) {
                    m_quotations.back().date = dateKey(capture.text);
                }
                break;
            default:
                break;
            }
        }
        switch (open.tag) {
        case Tag::Gk:
            --m_greek;
            break;
        case Tag::Pr:
        case Tag::Ph:
            --m_unindexed;
            break;
        case Tag::Hg:
            m_entry.inHg = false;
            m_entry.posKey = foldOed2(QString(m_entry.pos).remove(QRegularExpression(QStringLiteral("[⁰¹²³⁴⁵⁶⁷⁸⁹]"))));
            break;
        case Tag::Xr:
            if (!m_linkSenses.isEmpty()) {
                m_pendingLinks.back().xs = m_scratch.add(m_linkSenses.toUtf8());
            }
            break;
        case Tag::Sense:
            if (!m_entry.senseDepths.empty() && m_entry.senseDepths.back() == int(m_stack.size())) {
                m_entry.senseDepths.pop_back();
                m_entry.senseNumbers.pop_back();
            }
            break;
        default:
            break;
        }
        if (separates(open.tag)) {
            ++m_entry.position;
        }
        if (open.tag == tag) {
            break;
        }
    }
    if (tag == Tag::E || tag == Tag::Ve) {
        m_stack.clear();
        m_captures.clear();
        m_greek = 0;
        m_unindexed = 0;
        endEntry(global);
    }
}

void Builder::process(const Oed2Token &token, qint64 global)
{
    switch (token.type) {
    case Oed2Token::Type::Text:
        text(token.text);
        break;
    case Oed2Token::Type::Start:
        startTag(tagOf(token.name), token.name, token.attributes, global);
        break;
    case Oed2Token::Type::End:
        endTag(tagOf(token.name), global + (token.end - token.offset));
        break;
    }
}

void Builder::flushRun()
{
    if (m_textTuples.empty()) {
        return;
    }
    std::sort(m_textTuples.begin(), m_textTuples.end());
    QByteArray bytes;
    bytes.reserve(qsizetype(m_textTuples.size() * 6));
    Tuple previous{};
    for (const Tuple &tuple : m_textTuples) {
        const quint32 tokenDelta = tuple.token - previous.token;
        if (tokenDelta) {
            previous.record = 0;
        }
        putVarint(bytes, tokenDelta);
        putVarint(bytes, tuple.record - previous.record);
        putVarint(bytes, tuple.structure);
        putVarint(bytes, tuple.position);
        previous = tuple;
    }
    const QString path = QStringLiteral("%1/%2.run%3").arg(m_runFolder, m_runPrefix).arg(m_runs.size());
    m_runs.append(path);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(bytes) != bytes.size() || !file.flush()) {
        throw IndexError(QStringLiteral("Cannot write %1: %2").arg(path, file.errorString()));
    }
    m_textPositions += qint64(m_textTuples.size());
    m_textTuples.clear();
    m_textTuples.shrink_to_fit();
}

void Builder::scan()
{
    const qsizetype blocks = m_data.readableBlocks();
    if (m_data.truncation()) {
        throw IndexError(m_data.truncationMessage());
    }
    // Blocks are decoded ahead on up to four threads; the SGML is read in
    // order on this one, since elements continue across blocks.
    constexpr qsizetype Ahead = 4;
    std::deque<std::future<Oed2Data::DecodedBlock>> decoding;
    qsizetype requested = 0;
    auto request = [&] {
        while (requested < blocks && qsizetype(decoding.size()) < Ahead) {
            decoding.push_back(std::async(std::launch::async, [this, index = requested] { return m_data.block(index); }));
            ++requested;
        }
    };
    QByteArray pending;
    qint64 pendingGlobal = 0;
    qint64 global = 0;
    constexpr int RunBlocks = 256;
    try {
        for (qsizetype index = 0; index < blocks; ++index) {
            checkCancelled();
            request();
            Oed2Data::DecodedBlock decoded = decoding.front().get();
            decoding.pop_front();
            request();
            const Oed2Data::BlockInfo info = m_data.blockInfo(index);
            m_blocks.push_back({global, index, info.firstWord, decoded.wordStarts, decoded.text.size()});
            while (m_blocks.size() > 4) {
                m_blocks.pop_front();
            }
            global += decoded.text.size();
            pending += decoded.text;
            const bool last = index + 1 == blocks;
            Oed2Scanner scanner(pending);
            Oed2Token token;
            qsizetype done = 0;
            while (scanner.next(token)) {
                // A text run reaching the end may continue in the next block.
                if (!last && token.type == Oed2Token::Type::Text && token.end == pending.size()) {
                    break;
                }
                process(token, pendingGlobal + token.offset);
                done = token.end;
            }
            pending.remove(0, done);
            pendingGlobal += done;
            if ((index + 1) % RunBlocks == 0) {
                flushRun();
            }
            progress(QStringLiteral("text"), index + 1, blocks);
        }
    } catch (...) {
        // Let the decoders finish before the data they read goes away.
        for (auto &future : decoding) {
            if (future.valid()) {
                future.wait();
            }
        }
        throw;
    }
    flushRun();
    m_counts.insert(QStringLiteral("entries"), qint64(m_entries.size()));
    m_counts.insert(QStringLiteral("main_entries"),
                    qint64(std::count_if(m_entries.cbegin(), m_entries.cend(), [](const OedEntryRecord &e) { return e.kind == OedMain; })));
    m_counts.insert(QStringLiteral("cross_reference_entries"),
                    qint64(std::count_if(m_entries.cbegin(), m_entries.cend(), [](const OedEntryRecord &e) { return e.kind == OedCrossReference; })));
    m_counts.insert(QStringLiteral("senses"), qint64(m_senses.size()));
    m_counts.insert(QStringLiteral("headwords"), qint64(m_headwordRows.size()));
    m_counts.insert(QStringLiteral("hw_elements"), m_hwElements);
    m_counts.insert(QStringLiteral("quotations"), qint64(m_quotations.size()));
}

void Builder::resolveLinks()
{
    std::unordered_map<quint64, std::vector<quint32>> byHeadword;
    for (const auto &[entry, key] : m_headwordRows) {
        auto &list = byHeadword[std::max<quint64>(1, std::hash<std::string_view>{}(key))];
        if (list.empty() || list.back() != entry) {
            list.push_back(entry);
        }
    }
    std::unordered_map<quint64, std::vector<quint32>> byShape;
    for (const auto &[entry, key] : m_headwordShapes) {
        auto &list = byShape[key];
        if (list.empty() || list.back() != entry) {
            list.push_back(entry);
        }
    }
    m_headwordShapes = {};
    const std::vector<quint64> firstShapes = std::move(m_firstShape);
    m_firstShape = firstShapes; // read by headwordCandidates; freed at the end
    const quint32 entryCount = quint32(m_entries.size());
    auto senseByNumbers = [&](quint32 entry, const QStringList &wanted) -> quint32 {
        if (wanted.isEmpty()) {
            return 0;
        }
        const OedEntryRecord &record = m_entries[entry];
        for (quint32 s = 0; s < record.senseCount; ++s) {
            const QStringList path = numberSegments(string(m_senses[record.firstSense + s].number));
            if (path.size() >= wanted.size() && std::equal(wanted.cbegin(), wanted.cend(), path.cend() - wanted.size())) {
                return s + 1;
            }
        }
        return 0;
    };
    auto lemmaIn = [&](quint32 entry, quint64 key) -> std::optional<quint32> {
        const quint32 end = entry + 1 < entryCount ? m_firstLemma[entry + 1] : quint32(m_lemmas.size());
        for (quint32 i = m_firstLemma[entry]; i < end; ++i) {
            if (m_lemmas[i].key == key) {
                return m_lemmas[i].sense;
            }
        }
        return std::nullopt;
    };
    // Lemmas of every entry, for a lemma reference its own entry lacks.
    std::unordered_map<quint64, std::pair<quint32, quint32>> anyLemma;
    for (const Lemma &lemma : m_lemmas) {
        anyLemma.try_emplace(lemma.key, lemma.entry, lemma.sense);
    }
    auto quotationIn = [&](quint32 entry, quint32 date) -> std::optional<std::pair<quint32, quint32>> {
        const quint32 end = entry + 1 < entryCount ? m_firstQuotation[entry + 1] : quint32(m_quotations.size());
        for (quint32 i = m_firstQuotation[entry]; i < end; ++i) {
            if (m_quotations[i].date == date) {
                return std::pair{i - m_firstQuotation[entry] + 1, m_quotations[i].sense};
            }
        }
        return std::nullopt;
    };
    // Entries with the headword, narrowed by homograph number, then by part
    // of speech; with several left, the first in the dictionary's order.
    auto headwordCandidates = [&](quint64 key, int homograph, std::string_view ps, bool &ambiguous, quint64 shape = 0) {
        std::vector<quint32> candidates;
        if (const auto it = byShape.find(shape); shape != 0 && it != byShape.end()) {
            candidates = it->second;
        } else if (const auto it = byHeadword.find(key); it != byHeadword.end()) {
            candidates = it->second;
        }
        if (homograph > 0) {
            std::vector<quint32> kept;
            std::copy_if(candidates.begin(), candidates.end(), std::back_inserter(kept),
                         [&](quint32 e) { return m_entries[e].homograph == homograph; });
            if (!kept.empty()) {
                candidates = std::move(kept);
            }
        }
        if (!ps.empty() && candidates.size() > 1) {
            std::vector<quint32> kept;
            std::copy_if(candidates.begin(), candidates.end(), std::back_inserter(kept),
                         [&](quint32 e) { return !m_posKeys[e].empty() && m_posKeys[e].starts_with(ps); });
            if (!kept.empty()) {
                candidates = std::move(kept);
            }
        }
        // Entries the word heads before those that list it among later headwords.
        if (shape != 0 && candidates.size() > 1) {
            std::stable_partition(candidates.begin(), candidates.end(), [&](quint32 e) { return m_firstShape[e] == shape; });
        }
        ambiguous = candidates.size() > 1;
        return candidates;
    };

    qint64 resolved = 0;
    qint64 unresolved = 0;
    qint64 ambiguousCount = 0;
    qint64 senseMissing = 0;
    for (size_t i = 0; i < m_pendingLinks.size(); ++i) {
        if (i % 65536 == 0) {
            checkCancelled();
            progress(QStringLiteral("links"), qint64(i), qint64(m_pendingLinks.size()));
        }
        const PendingLink &pending = m_pendingLinks[i];
        OedLinkRecord &link = m_links[i];
        bool ambiguous = false;
        quint32 target = NoEntry;
        if (pending.rx != 0) {
            link.kind = OedLinkPreviousNext;
            if (pending.rx == 1 && pending.entry > 0) {
                target = pending.entry - 1;
            } else if (pending.rx == 2 && pending.entry + 1 < entryCount) {
                target = pending.entry + 1;
            }
        } else if (pending.x != 0) {
            link.kind = OedLinkHeadword;
            auto candidates = headwordCandidates(pending.x, pending.homograph, pending.ps, ambiguous, pending.xShape);
            // With sense numbers, an entry that has that sense.
            if (candidates.size() > 1 && !pending.xs.empty()) {
                const QStringList wanted = numberSegments(QString::fromUtf8(pending.xs.data(), qsizetype(pending.xs.size())));
                const auto with = std::find_if(candidates.begin(), candidates.end(), [&](quint32 e) { return senseByNumbers(e, wanted) != 0; });
                if (with != candidates.end()) {
                    std::rotate(candidates.begin(), with, with + 1);
                }
            }
            if (!candidates.empty()) {
                target = candidates.front();
            }
        } else if (pending.xiLemma != 0 || pending.hasDate || !pending.xs.empty()) {
            // A lemma, quotation or sense of this entry.
            target = pending.entry;
        } else if (pending.nextQuotation) {
            link.kind = OedLinkQuotation;
            const quint32 next = m_firstQuotation[pending.entry] + pending.quotations;
            const quint32 end = pending.entry + 1 < entryCount ? m_firstQuotation[pending.entry + 1] : quint32(m_quotations.size());
            if (next < end && m_quotations[next].sense == pending.sense) {
                target = pending.entry;
                link.quotation = pending.quotations + 1;
                link.sense = pending.sense;
            }
        }
        if (target != NoEntry && pending.xiLemma != 0) {
            link.kind = OedLinkLemma;
            if (const auto sense = lemmaIn(target, pending.xiLemma)) {
                link.sense = *sense;
            } else if (pending.x == 0) {
                // Not a lemma of this entry: a lemma or a headword of another.
                if (const auto it = anyLemma.find(pending.xiLemma); it != anyLemma.end()) {
                    target = it->second.first;
                    link.sense = it->second.second;
                } else {
                    const auto candidates = headwordCandidates(pending.xiHeadword, 0, {}, ambiguous);
                    target = candidates.empty() ? NoEntry : candidates.front();
                }
            }
        }
        if (target != NoEntry && pending.hasDate) {
            link.kind = OedLinkQuotation;
            if (const auto quotation = quotationIn(target, pending.date)) {
                link.quotation = quotation->first;
                link.sense = quotation->second;
            } else if (pending.x == 0) {
                target = NoEntry;
            }
        }
        if (target != NoEntry && !pending.xs.empty()) {
            const quint32 sense = senseByNumbers(target, numberSegments(QString::fromUtf8(pending.xs.data(), qsizetype(pending.xs.size()))));
            if (sense) {
                link.sense = sense;
            } else {
                ++senseMissing;
            }
        }
        link.entry = target;
        link.ambiguous = ambiguous && target != NoEntry;
        if (target == NoEntry) {
            ++unresolved;
        } else {
            ++resolved;
            ambiguousCount += link.ambiguous;
        }
    }
    m_pendingLinks = {};
    m_firstShape = {};
    m_lemmas = {};
    m_firstLemma = {};
    m_quotations = {};
    m_firstQuotation = {};
    m_posKeys = {};
    m_counts.insert(QStringLiteral("links"), qint64(m_links.size()));
    m_counts.insert(QStringLiteral("links_resolved"), resolved);
    m_counts.insert(QStringLiteral("links_unresolved"), unresolved);
    m_counts.insert(QStringLiteral("links_ambiguous"), ambiguousCount);
    m_counts.insert(QStringLiteral("links_sense_not_found"), senseMissing);
}

bool Builder::writeTextPostings(SectionWriter &writer, std::vector<quint64> &offsets)
{
    // K-way merge of the sorted runs into the posting section, one token at a time.
    std::vector<std::unique_ptr<RunReader>> readers;
    for (const QString &run : m_runs) {
        readers.push_back(std::make_unique<RunReader>(run));
    }
    using Item = std::pair<Tuple, size_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
    for (size_t r = 0; r < readers.size(); ++r) {
        Tuple tuple;
        if (readers[r]->next(tuple)) {
            heap.push({tuple, r});
        }
    }
    writer.begin(PostingData + OedText);
    offsets.assign(m_textKeys.size() + 1, 0);
    quint64 written = 0;
    quint32 nextToken = 0;
    QByteArray body;
    QByteArray chunk;
    qint64 merged = 0;
    while (!heap.empty()) {
        const quint32 token = heap.top().first.token;
        // Tokens are numbered in order of first use, so each has postings.
        while (nextToken < token) {
            offsets[nextToken++] = written;
        }
        offsets[nextToken++] = written;
        body.clear();
        quint64 occurrences = 0;
        quint32 previousRecord = 0;
        bool open = false;
        quint32 record = 0;
        quint32 structure = 0;
        std::vector<quint32> positions;
        auto close = [&] {
            if (!open) {
                return;
            }
            putVarint(body, record - previousRecord);
            putVarint(body, structure);
            putVarint(body, positions.size());
            quint32 previous = 0;
            for (quint32 position : positions) {
                putVarint(body, position - previous);
                previous = position;
            }
            previousRecord = record;
            ++occurrences;
            positions.clear();
        };
        while (!heap.empty() && heap.top().first.token == token) {
            const auto [tuple, reader] = heap.top();
            heap.pop();
            if (!open || tuple.record != record || tuple.structure != structure) {
                close();
                open = true;
                record = tuple.record;
                structure = tuple.structure;
            }
            if (positions.empty() || positions.back() != tuple.position) {
                positions.push_back(tuple.position);
            }
            Tuple next;
            if (readers[reader]->next(next)) {
                heap.push({next, reader});
            }
            if (++merged % (1 << 22) == 0) {
                checkCancelled();
                progress(QStringLiteral("merge"), merged, m_textPositions);
            }
        }
        close();
        chunk.clear();
        putVarint(chunk, occurrences);
        chunk += body;
        writer.write(chunk);
        written += quint64(chunk.size());
    }
    while (nextToken < m_textKeys.size()) {
        offsets[nextToken++] = written;
    }
    offsets.back() = written;
    progress(QStringLiteral("merge"), m_textPositions, m_textPositions);
    m_counts.insert(QStringLiteral("text_positions"), m_textPositions);
    m_counts.insert(QStringLiteral("text_posting_bytes"), qint64(written));
    for (const QString &run : m_runs) {
        QFile::remove(run);
    }
    m_runs.clear();
    return true;
}

bool Builder::write(QFileDevice &file, const QByteArray &identity, const QByteArray &contentHash)
{
    constexpr int SectionCount = 20;
    SectionWriter writer(file, SectionCount);

    // Full text: postings first. The token map is no longer needed; the keys stay.
    m_textTokens = {};
    std::vector<quint64> textOffsets;
    writeTextPostings(writer, textOffsets);
    writer.array(PostingOffsets + OedText, textOffsets);
    textOffsets = {};
    checkCancelled();

    // Anchors: entries and senses, sorted by id bytes.
    struct AnchorKey {
        std::string id;
        quint32 entry;
        quint32 sense;
    };
    std::vector<AnchorKey> anchorKeys;
    anchorKeys.reserve(m_entries.size() + m_senses.size());
    for (quint32 e = 0; e < m_entries.size(); ++e) {
        anchorKeys.push_back({oed2EntryId(e).toStdString(), e, 0});
        for (quint32 s = 1; s <= m_entries[e].senseCount; ++s) {
            anchorKeys.push_back({oed2SenseId(e, s).toStdString(), e, s});
        }
    }
    std::sort(anchorKeys.begin(), anchorKeys.end(), [](const AnchorKey &a, const AnchorKey &b) { return a.id < b.id; });
    std::vector<quint32> entryAnchor(m_entries.size());
    std::vector<quint32> senseAnchor(m_senses.size());
    std::vector<AnchorRecord> anchors;
    anchors.reserve(anchorKeys.size());
    const StrRef entryTag = addShared(QStringLiteral("e"));
    const StrRef senseTag = addShared(QStringLiteral("sense"));
    for (quint32 i = 0; i < anchorKeys.size(); ++i) {
        const AnchorKey &key = anchorKeys[i];
        if (key.sense == 0) {
            entryAnchor[key.entry] = i;
        } else {
            senseAnchor[m_entries[key.entry].firstSense + key.sense - 1] = i;
        }
        anchors.push_back({add(QString::fromStdString(key.id)), key.sense == 0 ? entryTag : senseTag, key.entry, 0});
    }
    anchorKeys = {};
    writer.array(Anchors, anchors);
    anchors = {};
    auto anchorOf = [&](quint32 entry, quint32 sense) {
        return sense == 0 ? entryAnchor[entry] : senseAnchor[m_entries[entry].firstSense + sense - 1];
    };
    auto labelOf = [&](quint32 entry, quint32 sense) {
        QString label = string(m_entries[entry].label);
        const QString pos = string(m_entries[entry].pos);
        if (!pos.isEmpty()) {
            label += u' ' + pos;
        }
        if (sense > 0) {
            const QString number = string(m_senses[m_entries[entry].firstSense + sense - 1].number);
            if (!number.isEmpty()) {
                label += u' ' + number;
            }
        }
        return label;
    };

    // Full-text records and vocabulary.
    {
        std::vector<ArlRecord> records;
        records.reserve(m_textRecords.size());
        for (const TextRecord &record : m_textRecords) {
            records.push_back({add(oed2SenseId(record.entry, record.sense)), add(labelOf(record.entry, record.sense)), {}, {}, {},
                               anchorOf(record.entry, record.sense), 0, 0, 0});
        }
        m_counts.insert(QStringLiteral("text_records"), qint64(records.size()));
        writer.array(Records + OedText, records);
        m_textRecords = {};
        std::vector<quint32> order(m_textKeys.size());
        std::iota(order.begin(), order.end(), 0u);
        std::sort(order.begin(), order.end(), [&](quint32 a, quint32 b) { return m_textKeys[a] < m_textKeys[b]; });
        std::vector<VocabularyKey> vocabulary;
        vocabulary.reserve(order.size());
        for (quint32 i = 0; i < order.size(); ++i) {
            const std::string_view key = m_textKeys[order[i]];
            vocabulary.push_back({m_pool.add(QByteArrayView(key.data(), qsizetype(key.size()))), i, 1});
        }
        m_counts.insert(QStringLiteral("text_tokens"), qint64(order.size()));
        m_textKeys = {};
        m_tokenArena = Arena();
        writer.array(Vocabulary + OedText, vocabulary);
        writer.array(TokenRows + OedText, order);
    }
    checkCancelled();

    // Forms: records in folded order, ties in stream order.
    {
        std::vector<quint32> order(m_forms.size());
        std::iota(order.begin(), order.end(), 0u);
        std::stable_sort(order.begin(), order.end(), [&](quint32 a, quint32 b) { return m_forms[a].key < m_forms[b].key; });
        std::vector<ArlRecord> records;
        records.reserve(order.size());
        std::unordered_map<std::string, quint32> tokens;
        std::vector<std::string> keys;
        std::vector<Tuple> tuples;
        for (quint32 row = 0; row < order.size(); ++row) {
            const FormRecord &form = m_forms[order[row]];
            QString display = labelOf(form.entry, form.sense);
            const QString text = QString::fromUtf8(form.form.data(), qsizetype(form.form.size()));
            if (form.field != OedFieldHeadword) {
                display += QStringLiteral(" — ") + text;
            }
            // resource: the form's word-list key, so lookup lists exact matches first.
            records.push_back({add(oed2SenseId(form.entry, form.sense)), add(display), {}, {},
                               m_pool.add(QByteArrayView(form.key.data(), qsizetype(form.key.size()))), anchorOf(form.entry, form.sense), 0,
                               quint8(form.field), 0});
            quint32 position = 0;
            forEachOed2Word(text, [&](QStringView word) {
                const QByteArray folded = foldOed2(word).toUtf8();
                if (folded.isEmpty()) {
                    return;
                }
                auto [it, inserted] = tokens.try_emplace(std::string(folded.constData(), size_t(folded.size())), quint32(keys.size()));
                if (inserted) {
                    keys.push_back(it->first);
                }
                tuples.push_back({it->second, row, form.field, position++});
            });
        }
        m_counts.insert(QStringLiteral("form_records"), qint64(records.size()));
        m_forms = {};
        writer.array(Records + OedForms, records);
        records = {};
        std::sort(tuples.begin(), tuples.end());
        QByteArray postings;
        std::vector<quint64> offsets(keys.size() + 1, 0);
        size_t t = 0;
        for (quint32 token = 0; token < keys.size(); ++token) {
            offsets[token] = quint64(postings.size());
            QByteArray body;
            quint64 occurrences = 0;
            quint32 previousRecord = 0;
            while (t < tuples.size() && tuples[t].token == token) {
                const quint32 record = tuples[t].record;
                const quint32 structure = tuples[t].structure;
                std::vector<quint32> positions;
                while (t < tuples.size() && tuples[t].token == token && tuples[t].record == record && tuples[t].structure == structure) {
                    if (positions.empty() || positions.back() != tuples[t].position) {
                        positions.push_back(tuples[t].position);
                    }
                    ++t;
                }
                putVarint(body, record - previousRecord);
                putVarint(body, structure);
                putVarint(body, positions.size());
                quint32 previous = 0;
                for (quint32 position : positions) {
                    putVarint(body, position - previous);
                    previous = position;
                }
                previousRecord = record;
                ++occurrences;
            }
            putVarint(postings, occurrences);
            postings += body;
        }
        offsets.back() = quint64(postings.size());
        writer.begin(PostingData + OedForms);
        writer.write(postings);
        writer.array(PostingOffsets + OedForms, offsets);
        std::vector<quint32> tokenOrder(keys.size());
        std::iota(tokenOrder.begin(), tokenOrder.end(), 0u);
        std::sort(tokenOrder.begin(), tokenOrder.end(), [&](quint32 a, quint32 b) { return keys[a] < keys[b]; });
        std::vector<VocabularyKey> vocabulary;
        for (quint32 i = 0; i < tokenOrder.size(); ++i) {
            const std::string &key = keys[tokenOrder[i]];
            vocabulary.push_back({m_pool.add(QByteArrayView(key.data(), qsizetype(key.size()))), i, 1});
        }
        m_counts.insert(QStringLiteral("form_tokens"), qint64(keys.size()));
        writer.array(Vocabulary + OedForms, vocabulary);
        writer.array(TokenRows + OedForms, tokenOrder);
    }
    checkCancelled();

    // Headword rows, alphabetical order and their entries.
    {
        std::vector<HeadwordRecord> headwords;
        std::vector<quint32> rowEntries;
        std::vector<std::string_view> keys;
        headwords.reserve(m_headwordRows.size());
        std::vector<StrRef> entryLabels(m_entries.size(), StrRef{0, 0});
        std::vector<bool> labelled(m_entries.size(), false);
        for (const auto &[entry, key] : m_headwordRows) {
            if (!labelled[entry]) {
                entryLabels[entry] = add(labelOf(entry, 0));
                labelled[entry] = true;
            }
            headwords.push_back({entryLabels[entry], m_pool.add(QByteArrayView(key.data(), qsizetype(key.size()))), {}});
            rowEntries.push_back(entry);
            keys.push_back(key);
        }
        std::vector<quint32> order(headwords.size());
        std::iota(order.begin(), order.end(), 0u);
        std::stable_sort(order.begin(), order.end(), [&](quint32 a, quint32 b) { return keys[a] < keys[b]; });
        writer.array(Headwords, headwords);
        writer.array(HeadwordOrder, order);
        writer.array(OedHeadwordEntries, rowEntries);
        m_headwordRows = {};
    }

    // Entries (EntryRecord and OedEntryRecord rows), senses and links.
    {
        std::vector<EntryRecord> entries;
        entries.reserve(m_entries.size());
        const StrRef none{0, 0};
        for (quint32 e = 0; e < m_entries.size(); ++e) {
            entries.push_back({add(oed2EntryId(e)), none, m_entries[e].label, e, 0});
        }
        writer.array(Entries, entries);
    }
    writer.array(OedEntries, m_entries);
    writer.array(OedSenses, m_senses);
    writer.array(OedLinks, m_links);

    m_counts.insert(QStringLiteral("format"), QStringLiteral("oed2"));
    writer.begin(Counts);
    writer.write(QJsonDocument(m_counts).toJson(QJsonDocument::Compact));
    writer.begin(Strings);
    for (const QByteArray &chunk : m_pool.chunks()) {
        writer.write(chunk);
    }
    return writer.finish(identity, contentHash);
}

QByteArray hashData(const MappedRegion &region, const IndexBuildOptions &options)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    constexpr qint64 Chunk = 8 << 20;
    for (qint64 at = 0; at < region.size(); at += Chunk) {
        if (options.cancel && options.cancel->load(std::memory_order_relaxed)) {
            throw IndexCancelled();
        }
        hash.addData(region.bytes(at, qMin(region.size(), at + Chunk)));
    }
    return hash.result().toHex();
}

}

QJsonObject buildOed2Index(const QString &source, const QString &output, const IndexBuildOptions &options)
{
    QElapsedTimer timer;
    timer.start();
    const Oed2Location location = locateOed2(source);
    const QString target = QFileInfo(output).absoluteFilePath();
    const QString folder = QFileInfo(target).absolutePath();
    if (!QDir().mkpath(folder)) {
        throw IndexError(QStringLiteral("Cannot create %1").arg(folder));
    }
    if (oed2OutputInsideSource(location, target)) {
        throw IndexError(QStringLiteral("The search index must be outside the OED2 source"));
    }
    QLockFile lock(target + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) {
        throw IndexBusy(QStringLiteral("Another CALD3 process is building this search index; try again when it finishes"));
    }
    const std::shared_ptr<const MappedRegion> region = mapOed2(location);
    const Oed2Data data(region);
    const QByteArray identity = oed2MetadataIdentity(location);
    // The content hash is computed beside the text scan.
    std::future<QByteArray> contentHash = std::async(std::launch::async, [&] { return hashData(*region, options); });

    QTemporaryFile temporary(target + QStringLiteral(".XXXXXX.building"));
    QJsonObject counts;
    try {
        if (!temporary.open()) {
            throw IndexError(QStringLiteral("Cannot write the search index beside %1: %2").arg(target, temporary.errorString()));
        }
        Builder builder(data, folder, QFileInfo(temporary.fileName()).fileName(), options);
        builder.scan();
        builder.resolveLinks();
        const QByteArray hash = contentHash.get();
        if (!builder.write(temporary, identity, hash) || !temporary.flush() || ::fsync(temporary.handle()) != 0) {
            throw IndexError(QStringLiteral("Cannot write the search index beside %1: %2").arg(target, temporary.errorString()));
        }
        counts = builder.counts();
    } catch (...) {
        if (contentHash.valid()) {
            contentHash.wait();
        }
        throw;
    }
    temporary.close();
    // Check what reached the disk before it replaces the previous index.
    SearchIndex::open(temporary.fileName(), identity, true, IndexKind::Oed2);
    if (options.cancel && options.cancel->load()) {
        throw IndexCancelled();
    }
    temporary.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    if (std::rename(QFile::encodeName(temporary.fileName()).constData(), QFile::encodeName(target).constData()) != 0) {
        throw IndexError(QStringLiteral("Cannot replace %1").arg(target));
    }
    temporary.setAutoRemove(false);
    counts.insert(QStringLiteral("build_ms"), timer.elapsed());
    return counts;
}

}
