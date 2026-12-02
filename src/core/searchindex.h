#pragma once

#include <QByteArrayView>
#include <QFile>
#include <QJsonObject>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>

#include "indexformat.h"
#include "residentmemory.h"

namespace cald {

class IndexError : public std::runtime_error
{
public:
    explicit IndexError(const QString &message)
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

class IndexCancelled : public IndexError
{
public:
    IndexCancelled()
        : IndexError(QStringLiteral("Index build cancelled"))
    {
    }
};

class IndexBusy : public IndexError
{
public:
    using IndexError::IndexError;
};

// One decoded posting: a record and the token's positions in one structure.
struct Posting {
    quint32 record;
    quint32 structure;
    std::span<const quint32> positions;
};

/*
 * A memory-mapped search index (see indexformat.h). Opening checks the magic,
 * version, byte order, size and section table, and optionally the corpus
 * identity; section checksums are checked only on request, so opening costs
 * a few system calls. All accessors are read-only and thread-safe.
 */
class SearchIndex
{
public:
    // Throws IndexError when the file is missing, from another format version,
    // damaged, an index of another dictionary kind, or (when
    // `expectedIdentity` is set) built for another corpus.
    static std::unique_ptr<SearchIndex> open(const QString &path, const QByteArray &expectedIdentity = {}, bool verifyChecksums = false,
                                             index::IndexKind kind = index::IndexKind::Cald3);
    ~SearchIndex();

    index::IndexKind kind() const
    {
        return m_kind;
    }

    QByteArray metadataIdentity() const;
    QByteArray contentHash() const;
    QJsonObject counts() const;
    const QString &path() const
    {
        return m_path;
    }

    QByteArrayView bytes(index::StrRef ref) const;
    QString string(index::StrRef ref) const;

    std::span<const index::HeadwordRecord> headwords() const;
    std::span<const quint32> headwordOrder() const;
    std::span<const index::EntryRecord> entries() const;
    std::span<const index::AnchorRecord> anchors() const;
    std::span<const index::SourceUrlRecord> sourceUrls() const;
    // Index of the anchor with this id, or index::NoEntry.
    quint32 findAnchor(QByteArrayView id) const;

    std::span<const index::ArlRecord> records(index::SearchCollection collection) const;
    std::span<const index::VocabularyKey> vocabulary(index::SearchCollection collection) const;
    std::span<const quint32> tokenRows(index::SearchCollection collection) const;
    quint32 tokenCount(index::SearchCollection collection) const;
    // Calls `visit` for each posting of a token, in source order.
    void forEachPosting(index::SearchCollection collection, quint32 token, const std::function<void(const Posting &)> &visit) const;

    // File row of a virtual path in one of Corpus::collectionNames() (by
    // index), or -1.
    qint64 findPath(int resourceCollection, QStringView path) const;
    qint64 fileCount(int resourceCollection) const;
    QString filePath(int resourceCollection, qint64 row) const;

    // OED2 indexes only (see indexformat.h).
    std::span<const index::OedEntryRecord> oedEntries() const;
    std::span<const index::OedSenseRecord> oedSenses() const;
    std::span<const quint32> oedHeadwordEntries() const;
    std::span<const index::OedLinkRecord> oedLinks() const;

private:
    SearchIndex() = default;
    QByteArrayView section(quint32 id) const;
    template<typename T>
    std::span<const T> array(quint32 id) const;

    QString m_path;
    std::unique_ptr<QFile> m_file;
    const uchar *m_data = nullptr;
    qint64 m_size = 0;
    const index::Header *m_header = nullptr;
    index::IndexKind m_kind = index::IndexKind::Cald3;
    std::span<const index::SectionEntry> m_sections;
    ReleasableMapping m_release; // destroyed before the map
};

struct IndexBuildOptions {
    // (stage, done, total); called from the building thread.
    std::function<void(const QString &, qint64, qint64)> progress;
    const std::atomic<bool> *cancel = nullptr;
};

/*
 * Builds the index for the corpus at `corpusRoot` into `output`, which must be
 * outside the corpus. The build holds `output`.lock (IndexBusy when another
 * process holds it), writes a temporary file beside `output`, checks every
 * section checksum of the written file, and only then renames it over
 * `output`; on failure or cancellation (IndexCancelled) the previous index is
 * left untouched. Returns the build counts.
 */
QJsonObject buildIndex(const QString &corpusRoot, const QString &output, const IndexBuildOptions &options = {});

// Collection name ("fs", "as", "st") of a search collection.
QString searchCollectionName(index::SearchCollection collection);

}
