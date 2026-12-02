#include "dictionarybackend.h"

#include "corpus.h"
#include "corpuserror.h"
#include "lexicon.h"
#include "oed2data.h"
#include "oed2index.h"
#include "oed2render.h"
#include "searchindex.h"
#include "validation.h"

namespace cald {

DictionaryBackend::~DictionaryBackend() = default;

QByteArray DictionaryBackend::identity() const
{
    return m_index ? m_index->contentHash() : QByteArray();
}

index::SearchCollection DictionaryBackend::fullTextCollection() const
{
    return lookupCollection();
}

QString DictionaryBackend::entryOfHeadwordRow(qint64) const
{
    return {};
}

void DictionaryBackend::setIndex(std::shared_ptr<const SearchIndex> index)
{
    m_index = std::move(index);
    // The lexicon keeps the index alive for as long as anyone holds it.
    m_lexicon = std::shared_ptr<const Lexicon>(new Lexicon(*m_index), [keep = m_index](const Lexicon *lexicon) { delete lexicon; });
}

Cald3Backend::Cald3Backend(std::shared_ptr<Corpus> corpus, std::shared_ptr<const SearchIndex> index)
    : m_corpus(std::move(corpus))
{
    m_corpus->setIndex(index);
    setIndex(std::move(index));
}

QString Cald3Backend::name() const
{
    return QStringLiteral("CALD3");
}

QString Cald3Backend::source() const
{
    return m_corpus->root();
}

DictionaryBackend::Capabilities Cald3Backend::capabilities() const
{
    return Capability::Thesaurus | Capability::AdvancedFilters | Capability::Pictures | Capability::Study | Capability::Exercises
        | Capability::Audio | Capability::Practice | Capability::Supplements;
}

std::unique_ptr<EntryDocument> Cald3Backend::buildEntry(const QString &entryId, const QString &, const EntryStyle &style,
                                                        const EntryOptions &options, bool) const
{
    return buildEntryDocument(*m_corpus, idPath(entryId), style, options);
}

bool Cald3Backend::hasEntry(const QString &entryId) const
{
    return index()->findAnchor(entryId.toUtf8()) != index::NoEntry;
}

QString Cald3Backend::entryLabel(const QString &entryId, const QString &) const
{
    const quint32 anchor = index()->findAnchor(entryId.toUtf8());
    if (anchor == index::NoEntry) {
        return entryId;
    }
    return index()->string(index()->entries()[index()->anchors()[anchor].entry].title);
}

Oed2Backend::Oed2Backend(QString source, std::shared_ptr<const Oed2Data> data, std::shared_ptr<const SearchIndex> index)
    : m_source(std::move(source))
    , m_data(std::move(data))
{
    setIndex(std::move(index));
}

QString Oed2Backend::name() const
{
    return QStringLiteral("OED2");
}

DictionaryBackend::Capabilities Oed2Backend::capabilities() const
{
    return Capability::FullText;
}

std::unique_ptr<EntryDocument> Oed2Backend::buildEntry(const QString &entryId, const QString &focus, const EntryStyle &style,
                                                       const EntryOptions &options, bool firstPart) const
{
    const quint32 entry = oed2EntryOfId(entryId);
    const auto entries = index()->oedEntries();
    if (entry >= entries.size()) {
        throw CorpusError(QStringLiteral("No OED2 entry %1").arg(entryId));
    }
    const QByteArray sgml = oed2EntrySgml(*m_data, entries[entry]);
    return buildOed2EntryDocument(sgml, *index(), entry, style, options, focus, firstPart);
}

bool Oed2Backend::hasEntry(const QString &entryId) const
{
    const quint32 entry = oed2EntryOfId(entryId);
    return entry != index::NoEntry && entry < index()->oedEntries().size() && entryId == oed2EntryId(entry);
}

QString Oed2Backend::entryLabel(const QString &entryId, const QString &focus) const
{
    const quint32 entry = oed2EntryOfId(entryId);
    if (entry == index::NoEntry || entry >= index()->oedEntries().size()) {
        return entryId;
    }
    quint32 sense = 0;
    if (focus.startsWith(entryId + u'.') && !focus.contains(u'q')) {
        sense = focus.section(u'.', 1).toUInt();
    }
    return oed2EntryLabel(*index(), entry, sense);
}

QString Oed2Backend::entryOfHeadwordRow(qint64 row) const
{
    const quint32 entry = lexicon()->entryOf(row);
    return entry == index::NoEntry ? QString() : oed2EntryId(entry);
}

}
