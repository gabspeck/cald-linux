#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QXmlStreamReader>

#include <cstdio>
#include <cstring>
#include <map>
#include <numeric>
#include <tuple>
#include <vector>

#include <unistd.h>
#include <zlib.h>

#include "corpus.h"
#include "corpuserror.h"
#include "corpuslocation.h"
#include "normalize.h"
#include "searchindex.h"
#include "table.h"

namespace cald {

using namespace index;

namespace {

class Builder
{
public:
    Builder(const Corpus &corpus, const IndexBuildOptions &options)
        : m_corpus(corpus)
        , m_options(options)
    {
    }

    void build();
    // Writes header, section table and sections; returns false on I/O error.
    bool writeTo(QIODevice &out, const QByteArray &identity, const QByteArray &contentHash) const;
    QJsonObject counts() const
    {
        return m_counts;
    }

private:
    StrRef intern(const QByteArray &utf8);
    StrRef intern(const QString &text)
    {
        return intern(text.toUtf8());
    }
    template<typename T>
    void addArray(quint32 id, const std::vector<T> &values)
    {
        m_sections.emplace_back(id, QByteArray(reinterpret_cast<const char *>(values.data()), qsizetype(values.size() * sizeof(T))));
    }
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
    QByteArrayView view(StrRef ref) const
    {
        return QByteArrayView(m_strings).sliced(ref.offset, ref.length);
    }

    void buildHeadwords();
    void buildEntries();
    void buildSearchCollection(SearchCollection collection);
    void buildPathTables();

    const Corpus &m_corpus;
    const IndexBuildOptions &m_options;
    QByteArray m_strings;
    QHash<QByteArray, StrRef> m_interned;
    std::vector<std::pair<quint32, QByteArray>> m_sections;
    std::vector<AnchorRecord> m_anchors;
    QJsonObject m_counts;
};

StrRef Builder::intern(const QByteArray &utf8)
{
    if (const auto it = m_interned.constFind(utf8); it != m_interned.cend()) {
        return *it;
    }
    const StrRef ref{quint32(m_strings.size()), quint32(utf8.size())};
    m_strings += utf8;
    m_interned.insert(utf8, ref);
    return ref;
}

void Builder::buildHeadwords()
{
    const Table table(m_corpus.root(), m_corpus.root() + QStringLiteral("/cald3.data/headwd.skn"));
    const int label = table.fieldIndex(u"LABEL");
    const int search = table.fieldIndex(u"SRCH");
    const int tooltip = table.fieldIndex(u"TOOLTIP");
    std::vector<HeadwordRecord> headwords;
    headwords.reserve(size_t(table.count()));
    for (qint64 row = 0; row < table.count(); ++row) {
        headwords.push_back({intern(table.textBytes(row, label).toByteArray()), intern(table.textBytes(row, search).toByteArray()),
                             intern(table.textBytes(row, tooltip).toByteArray())});
    }
    // Alphabetical order: search key bytes (code point order), then row.
    std::vector<quint32> order(headwords.size());
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), [&](quint32 a, quint32 b) { return view(headwords[a].search) < view(headwords[b].search); });
    addArray(Headwords, headwords);
    addArray(HeadwordOrder, order);
    m_counts.insert(QStringLiteral("headwords"), qint64(headwords.size()));
    progress(QStringLiteral("headwords"), table.count(), table.count());
}

void Builder::buildEntries()
{
    const VirtualFiles &files = m_corpus.collection(QStringLiteral("fs"));
    const int titleField = files.files().fieldIndex(u"TEXTTITLE");
    std::vector<EntryRecord> entries;
    struct PendingAnchor {
        QByteArray id;
        QByteArray tag;
        quint32 entry;
    };
    struct PendingUrl {
        QByteArray url;
        quint32 entry;
        QByteArray anchor;
    };
    std::vector<PendingAnchor> anchors;
    std::vector<PendingUrl> urls;
    const qint64 count = files.fileCount();
    for (qint64 row = 0; row < count; ++row) {
        if (row % 1024 == 0) {
            checkCancelled();
            progress(QStringLiteral("entries"), row, count);
        }
        const QString path = files.filePath(row);
        const QByteArray xml = files.content(row);
        QXmlStreamReader reader(xml);
        const quint32 entry = quint32(entries.size());
        QByteArray entryId;
        while (!reader.atEnd()) {
            const QXmlStreamReader::TokenType token = reader.readNext();
            if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
                throw CorpusError(QStringLiteral("Entry %1 uses XML document types or entities").arg(path));
            }
            if (token != QXmlStreamReader::StartElement) {
                continue;
            }
            const QXmlStreamAttributes attributes = reader.attributes();
            const QByteArray id = attributes.value(u"id").toUtf8();
            if (entryId.isNull()) {
                if (id.isEmpty()) {
                    throw CorpusError(QStringLiteral("Entry %1 has no id").arg(path));
                }
                entryId = id;
            }
            if (attributes.hasAttribute(u"id")) {
                anchors.push_back({id, reader.name().toUtf8(), entry});
                if (attributes.hasAttribute(u"url")) {
                    urls.push_back({attributes.value(u"url").toUtf8(), entry, id});
                }
            }
        }
        if (reader.hasError()) {
            throw CorpusError(QStringLiteral("Malformed entry XML %1: %2").arg(path, reader.errorString()));
        }
        entries.push_back({intern(entryId), intern(path), intern(files.files().textBytes(row, titleField).toByteArray()), quint32(row), 0});
    }

    std::sort(anchors.begin(), anchors.end(), [](const PendingAnchor &a, const PendingAnchor &b) { return a.id < b.id; });
    for (size_t i = 1; i < anchors.size(); ++i) {
        if (anchors[i].id == anchors[i - 1].id) {
            throw CorpusError(QStringLiteral("Source id %1 occurs more than once in the entries").arg(QString::fromUtf8(anchors[i].id)));
        }
    }
    m_anchors.reserve(anchors.size());
    for (const PendingAnchor &anchor : anchors) {
        m_anchors.push_back({intern(anchor.id), intern(anchor.tag), anchor.entry, 0});
    }
    auto anchorIndex = [&](const QByteArray &id) {
        const auto it = std::lower_bound(anchors.begin(), anchors.end(), id, [](const PendingAnchor &a, const QByteArray &key) { return a.id < key; });
        return quint32(it - anchors.begin());
    };
    std::vector<SourceUrlRecord> sourceUrls;
    std::sort(urls.begin(), urls.end(), [](const PendingUrl &a, const PendingUrl &b) {
        return std::tie(a.url, a.entry, a.anchor) < std::tie(b.url, b.entry, b.anchor);
    });
    urls.erase(std::unique(urls.begin(), urls.end(),
                           [](const PendingUrl &a, const PendingUrl &b) { return a.url == b.url && a.entry == b.entry && a.anchor == b.anchor; }),
               urls.end());
    for (const PendingUrl &url : urls) {
        sourceUrls.push_back({intern(url.url), url.entry, anchorIndex(url.anchor)});
    }
    addArray(Entries, entries);
    addArray(Anchors, m_anchors);
    addArray(SourceUrls, sourceUrls);
    m_counts.insert(QStringLiteral("entries"), qint64(entries.size()));
    m_counts.insert(QStringLiteral("anchors"), qint64(m_anchors.size()));
    m_counts.insert(QStringLiteral("source_urls"), qint64(sourceUrls.size()));
    progress(QStringLiteral("entries"), count, count);
}

void putVarint(QByteArray &out, quint64 value)
{
    while (value >= 0x80) {
        out.append(char((value & 0x7f) | 0x80));
        value >>= 7;
    }
    out.append(char(value));
}

void Builder::buildSearchCollection(SearchCollection collection)
{
    const QString name = searchCollectionName(collection);
    const QString folder = m_corpus.root() + QStringLiteral("/cald3.data/") + name + QStringLiteral(".skn/arl.skn");
    const Table arl(m_corpus.root(), folder);
    const int sourceField = arl.hasField(u"focus") ? arl.fieldIndex(u"focus") : arl.fieldIndex(u"guid");
    const int displayField = arl.fieldIndex(u"display");
    const int contextField = arl.hasField(u"context") ? arl.fieldIndex(u"context") : -1;
    const int highlightField = arl.hasField(u"highlight") ? arl.fieldIndex(u"highlight") : -1;
    const int resourceField = arl.fieldIndex(u"id");
    const int classField = arl.fieldIndex(u"class");
    static const QRegularExpression leadingSpan(QStringLiteral("^<span[^>]+>"));

    // Anchor lookup by id bytes over the sorted anchors.
    auto anchorFor = [&](const QByteArray &id) {
        const auto it = std::lower_bound(m_anchors.begin(), m_anchors.end(), id,
                                         [&](const AnchorRecord &a, const QByteArray &key) { return view(a.id) < QByteArrayView(key); });
        return it != m_anchors.end() && view(it->id) == QByteArrayView(id) ? quint32(it - m_anchors.begin()) : NoEntry;
    };

    std::vector<ArlRecord> records;
    records.reserve(size_t(arl.count()));
    for (qint64 row = 0; row < arl.count(); ++row) {
        if (row % 4096 == 0) {
            checkCancelled();
            progress(name + QStringLiteral(" records"), row, arl.count());
        }
        const QByteArray sourceId = arl.textBytes(row, sourceField).toByteArray();
        const QByteArray display = arl.textBytes(row, displayField).toByteArray();
        const QString displayText = QString::fromUtf8(display);
        const QRegularExpressionMatch span = leadingSpan.match(displayText);
        const quint16 body = span.hasMatch() ? quint16(span.captured().toUtf8().size()) : 0;
        records.push_back({intern(sourceId), intern(display),
                           contextField >= 0 ? intern(arl.textBytes(row, contextField).toByteArray()) : StrRef{0, 0},
                           highlightField >= 0 ? intern(arl.textBytes(row, highlightField).toByteArray()) : StrRef{0, 0},
                           intern(arl.textBytes(row, resourceField).toByteArray()), anchorFor(sourceId), body,
                           quint8(arl.integer(row, classField)), 0});
    }

    const Table tokens(m_corpus.root(), folder + QStringLiteral("/idx_index.skn/wordlist/tok.skn"));
    const int tokenField = tokens.fieldIndex(u"TOKEN");
    const int occField = tokens.fieldIndex(u"OCC");
    const Table &occurrences = tokens.linked(occField);
    const int recordField = occurrences.fieldIndex(u"a_id");
    const int structureField = occurrences.fieldIndex(u"STRUCT");
    const int positionField = occurrences.fieldIndex(u"POSITION");
    const Table &positionTable = occurrences.linked(positionField);
    const int posField = positionTable.fieldIndex(u"POS");

    // Normalized key → token rows (ascending). SMART codes stay case sensitive.
    std::map<QByteArray, std::vector<quint32>> keys;
    QByteArray postings;
    std::vector<quint64> offsets;
    offsets.reserve(size_t(tokens.count()) + 1);
    std::vector<quint32> positions;
    for (qint64 token = 0; token < tokens.count(); ++token) {
        if (token % 2048 == 0) {
            checkCancelled();
            progress(name + QStringLiteral(" tokens"), token, tokens.count());
        }
        const QString text = tokens.text(token, tokenField);
        keys[(collection == Smart ? text : simplify(text)).toUtf8()].push_back(quint32(token));
        offsets.push_back(quint64(postings.size()));
        const auto [first, end] = tokens.linkRange(token, occField);
        putVarint(postings, quint64(end - first));
        for (qint64 occ = first; occ < end; ++occ) {
            const quint32 record = occurrences.integer(occ, recordField);
            if (record >= records.size()) {
                throw CorpusError(QStringLiteral("Occurrence %1 of %2 points past the records").arg(occ).arg(name));
            }
            putVarint(postings, record);
            putVarint(postings, occurrences.integer(occ, structureField));
            const auto [p0, p1] = occurrences.linkRange(occ, positionField);
            positions.clear();
            for (qint64 p = p0; p < p1; ++p) {
                positions.push_back(positionTable.integer(p, posField));
            }
            std::sort(positions.begin(), positions.end());
            positions.erase(std::unique(positions.begin(), positions.end()), positions.end());
            putVarint(postings, positions.size());
            quint32 previous = 0;
            for (quint32 position : positions) {
                putVarint(postings, position - previous);
                previous = position;
            }
        }
    }
    offsets.push_back(quint64(postings.size()));

    std::vector<VocabularyKey> vocabulary;
    std::vector<quint32> tokenRows;
    vocabulary.reserve(keys.size());
    for (const auto &[key, rows] : keys) { // std::map orders by key bytes
        vocabulary.push_back({intern(key), quint32(tokenRows.size()), quint32(rows.size())});
        tokenRows.insert(tokenRows.end(), rows.begin(), rows.end());
    }
    addArray(Records + collection, records);
    addArray(Vocabulary + collection, vocabulary);
    addArray(TokenRows + collection, tokenRows);
    addArray(PostingOffsets + collection, offsets);
    m_sections.emplace_back(PostingData + collection, postings);
    m_counts.insert(name + QStringLiteral("_records"), qint64(records.size()));
    m_counts.insert(name + QStringLiteral("_tokens"), tokens.count());
    m_counts.insert(name + QStringLiteral("_postings"), occurrences.count());
    progress(name + QStringLiteral(" tokens"), tokens.count(), tokens.count());
}

void Builder::buildPathTables()
{
    const QStringList &names = Corpus::collectionNames();
    for (qsizetype c = 0; c < names.size(); ++c) {
        checkCancelled();
        const VirtualFiles &files = m_corpus.collection(names.at(c));
        const qint64 count = files.fileCount();
        quint32 capacity = 16;
        while (capacity < count * 2) {
            capacity *= 2;
        }
        std::vector<StrRef> paths;
        paths.reserve(size_t(count));
        std::vector<quint32> slots(capacity, 0);
        for (qint64 row = 0; row < count; ++row) {
            const QByteArray path = cleanPath(files.filePath(row)).toUtf8();
            paths.push_back(intern(path));
            for (quint64 slot = pathHash(path.constData(), size_t(path.size())) & (capacity - 1);; slot = (slot + 1) & (capacity - 1)) {
                if (slots[slot] == 0) {
                    slots[slot] = quint32(row + 1);
                    break;
                }
                if (view(paths[slots[slot] - 1]) == QByteArrayView(path)) {
                    throw CorpusError(QStringLiteral("Duplicate virtual file %1 in %2").arg(QString::fromUtf8(path), names.at(c)));
                }
            }
        }
        QByteArray table;
        const PathTableHeader header{capacity, quint32(count)};
        table.append(reinterpret_cast<const char *>(&header), sizeof(header));
        table.append(reinterpret_cast<const char *>(slots.data()), qsizetype(slots.size() * sizeof(quint32)));
        m_sections.emplace_back(PathTable + quint32(c), table);
        addArray(PathStrings + quint32(c), paths);
        progress(QStringLiteral("paths"), c + 1, names.size());
    }
}

void Builder::build()
{
    m_strings.reserve(96 * 1024 * 1024);
    buildHeadwords();
    buildEntries();
    for (SearchCollection collection : {Dictionary, Advanced, Smart}) {
        buildSearchCollection(collection);
    }
    buildPathTables();
    checkCancelled();
    m_interned.clear(); // the pool is complete; free the lookup table before writing
    m_sections.emplace_back(Counts, QJsonDocument(m_counts).toJson(QJsonDocument::Compact));
    m_sections.emplace(m_sections.begin(), Strings, std::move(m_strings));
}

bool Builder::writeTo(QIODevice &out, const QByteArray &identity, const QByteArray &contentHash) const
{
    Header header{};
    std::memcpy(header.magic, Magic, sizeof(Magic));
    header.version = FormatVersion;
    header.byteOrder = ByteOrderMark;
    header.sectionCount = quint32(m_sections.size());
    std::memcpy(header.metadataIdentity, identity.constData(), qMin<size_t>(sizeof(header.metadataIdentity), size_t(identity.size())));
    std::memcpy(header.contentHash, contentHash.constData(), qMin<size_t>(sizeof(header.contentHash), size_t(contentHash.size())));
    std::vector<SectionEntry> table;
    quint64 offset = sizeof(Header) + m_sections.size() * sizeof(SectionEntry);
    for (const auto &[id, data] : m_sections) {
        offset = (offset + 7) & ~quint64(7);
        const quint32 crc = quint32(crc32(crc32(0, nullptr, 0), reinterpret_cast<const Bytef *>(data.constData()), uInt(data.size())));
        table.push_back({id, crc, offset, quint64(data.size())});
        offset += quint64(data.size());
    }
    header.fileSize = offset;
    qint64 written = 0;
    auto put = [&](const char *data, qint64 size) {
        if (out.write(data, size) != size) {
            return false;
        }
        written += size;
        return true;
    };
    if (!put(reinterpret_cast<const char *>(&header), sizeof(header))
        || !put(reinterpret_cast<const char *>(table.data()), qint64(table.size() * sizeof(SectionEntry)))) {
        return false;
    }
    static const char zeros[8] = {};
    for (size_t i = 0; i < m_sections.size(); ++i) {
        if (!put(zeros, qint64(table[i].offset) - written) || !put(m_sections[i].second.constData(), m_sections[i].second.size())) {
            return false;
        }
    }
    return true;
}

QByteArray hashContents(const QString &root, const QList<OriginalFile> &files, const IndexBuildOptions &options)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 done = 0;
    for (const OriginalFile &original : files) {
        QFile file(root + u'/' + original.relativePath);
        if (!file.open(QIODevice::ReadOnly)) {
            throw CorpusError(QStringLiteral("Cannot read %1: %2").arg(file.fileName(), file.errorString()));
        }
        hash.addData(original.relativePath.toUtf8());
        hash.addData(QByteArrayView("\0", 1));
        QByteArray chunk;
        while (!(chunk = file.read(4 << 20)).isEmpty()) {
            if (options.cancel && options.cancel->load(std::memory_order_relaxed)) {
                throw IndexCancelled();
            }
            hash.addData(chunk);
        }
        if (options.progress) {
            options.progress(QStringLiteral("checksums"), ++done, files.size());
        }
    }
    return hash.result().toHex();
}

}

QJsonObject buildIndex(const QString &corpusRoot, const QString &output, const IndexBuildOptions &options)
{
    const Corpus corpus(corpusRoot);
    const QString target = QFileInfo(output).absoluteFilePath();
    const QString folder = QFileInfo(target).absolutePath();
    if (QDir(folder).canonicalPath().startsWith(corpus.root() + u'/') || QDir(folder).canonicalPath() == corpus.root()) {
        throw IndexError(QStringLiteral("The search index must be outside the CALD3 folder"));
    }
    if (!QDir().mkpath(folder)) {
        throw IndexError(QStringLiteral("Cannot create %1").arg(folder));
    }
    QLockFile lock(target + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) {
        throw IndexBusy(QStringLiteral("Another CALD3 process is building this search index; try again when it finishes"));
    }

    const QList<OriginalFile> files = originalFiles(corpus.root());
    const QByteArray identity = metadataIdentity(files);
    const QByteArray contentHash = hashContents(corpus.root(), files, options);
    Builder builder(corpus, options);
    builder.build();

    QTemporaryFile temporary(target + QStringLiteral(".XXXXXX.building"));
    if (!temporary.open() || !builder.writeTo(temporary, identity, contentHash) || !temporary.flush() || ::fsync(temporary.handle()) != 0) {
        throw IndexError(QStringLiteral("Cannot write the search index beside %1: %2").arg(target, temporary.errorString()));
    }
    temporary.close();
    // Check what reached the disk before it replaces the previous index.
    SearchIndex::open(temporary.fileName(), identity, true);
    if (options.cancel && options.cancel->load()) {
        throw IndexCancelled();
    }
    // An index is a cache any user process may rebuild; it holds no personal data.
    temporary.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    if (std::rename(QFile::encodeName(temporary.fileName()).constData(), QFile::encodeName(target).constData()) != 0) {
        throw IndexError(QStringLiteral("Cannot replace %1").arg(target));
    }
    temporary.setAutoRemove(false);
    return builder.counts();
}

}
