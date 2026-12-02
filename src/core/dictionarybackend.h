#pragma once

#include <QByteArray>
#include <QFlags>
#include <QString>

#include <memory>

#include "entrydocument.h"
#include "indexformat.h"

namespace cald {

class Corpus;
class Lexicon;
class Oed2Data;
class SearchIndex;

enum class DictionaryKind { Cald3, Oed2 };

/*
 * One dictionary as the lookup services see it: its search index, headword
 * list and entries. CALD3 and OED2 implement it; the services that are not
 * CALD-specific (lookup, word list, entries, lists, notes, history, output)
 * use only this interface. A backend is immutable once made and may be read
 * from any thread; lookup jobs keep the shared_ptr they started with, so a
 * switch of dictionary never frees what a running job reads.
 */
class DictionaryBackend
{
public:
    // What a dictionary offers beyond lookup and entries.
    enum class Capability {
        Thesaurus = 0x01,       // SMART thesaurus
        AdvancedFilters = 0x02, // advanced search filters
        Pictures = 0x04,
        Study = 0x08,
        Exercises = 0x10,
        Audio = 0x20,           // pronunciation recordings
        Practice = 0x40,        // pronunciation practice
        Supplements = 0x80,     // entry buttons for word building, verb endings and panels
        FullText = 0x100,       // the full-text search scope
    };
    Q_DECLARE_FLAGS(Capabilities, Capability)

    virtual ~DictionaryBackend();

    virtual DictionaryKind kind() const = 0;
    // "CALD3" or "OED2", as menus and labels show it.
    virtual QString name() const = 0;
    // The folder, disc image or data file it was opened from.
    virtual QString source() const = 0;
    virtual Capabilities capabilities() const = 0;

    const std::shared_ptr<const SearchIndex> &index() const
    {
        return m_index;
    }
    const std::shared_ptr<const Lexicon> &lexicon() const
    {
        return m_lexicon;
    }
    // The content hash of the index: what personal data is keyed by.
    QByteArray identity() const;

    // The collection lookup searches, and the full-text one (OED2 only).
    virtual index::SearchCollection lookupCollection() const = 0;
    virtual index::SearchCollection fullTextCollection() const;

    // Builds an entry without laying it out. `focus` is where it opens;
    // with `firstPart`, a long entry may be built only from there on
    // (EntryDocument::partial), and a full build follows.
    virtual std::unique_ptr<EntryDocument> buildEntry(const QString &entryId, const QString &focus, const EntryStyle &style,
                                                      const EntryOptions &options, bool firstPart = false) const = 0;
    // Whether `entryId` names an entry of this dictionary.
    virtual bool hasEntry(const QString &entryId) const = 0;
    // What lists and history show for an entry (and sense, when `focus` names one).
    virtual QString entryLabel(const QString &entryId, const QString &focus = {}) const = 0;
    // The entry id of a word-list row.
    virtual QString entryOfHeadwordRow(qint64 row) const;

    // The CALD3 corpus, for the services only CALD3 has; nullptr otherwise.
    virtual std::shared_ptr<const Corpus> corpus() const
    {
        return nullptr;
    }

protected:
    // Sets the index and builds the lexicon over it.
    void setIndex(std::shared_ptr<const SearchIndex> index);

private:
    std::shared_ptr<const SearchIndex> m_index;
    std::shared_ptr<const Lexicon> m_lexicon;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(DictionaryBackend::Capabilities)

// CALD3: the corpus folder and its index.
class Cald3Backend final : public DictionaryBackend
{
public:
    Cald3Backend(std::shared_ptr<Corpus> corpus, std::shared_ptr<const SearchIndex> index);

    DictionaryKind kind() const override
    {
        return DictionaryKind::Cald3;
    }
    QString name() const override;
    QString source() const override;
    Capabilities capabilities() const override;
    index::SearchCollection lookupCollection() const override
    {
        return index::Dictionary;
    }
    std::unique_ptr<EntryDocument> buildEntry(const QString &entryId, const QString &focus, const EntryStyle &style, const EntryOptions &options,
                                              bool firstPart = false) const override;
    bool hasEntry(const QString &entryId) const override;
    QString entryLabel(const QString &entryId, const QString &focus = {}) const override;
    std::shared_ptr<const Corpus> corpus() const override
    {
        return m_corpus;
    }

private:
    std::shared_ptr<Corpus> m_corpus;
};

// OED2: the disc's data file and its index.
class Oed2Backend final : public DictionaryBackend
{
public:
    Oed2Backend(QString source, std::shared_ptr<const Oed2Data> data, std::shared_ptr<const SearchIndex> index);

    DictionaryKind kind() const override
    {
        return DictionaryKind::Oed2;
    }
    QString name() const override;
    QString source() const override
    {
        return m_source;
    }
    Capabilities capabilities() const override;
    index::SearchCollection lookupCollection() const override
    {
        return index::OedForms;
    }
    index::SearchCollection fullTextCollection() const override
    {
        return index::OedText;
    }
    std::unique_ptr<EntryDocument> buildEntry(const QString &entryId, const QString &focus, const EntryStyle &style, const EntryOptions &options,
                                              bool firstPart = false) const override;
    bool hasEntry(const QString &entryId) const override;
    QString entryLabel(const QString &entryId, const QString &focus = {}) const override;
    QString entryOfHeadwordRow(qint64 row) const override;
    const Oed2Data &data() const
    {
        return *m_data;
    }

private:
    QString m_source;
    std::shared_ptr<const Oed2Data> m_data;
};

}
