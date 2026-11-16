#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <vector>

namespace cald {

class Corpus;
class SearchIndex;

/*
 * The SMART thesaurus: every category page of the st collection, with the
 * relations its page records. The hierarchy comes from each page's parent;
 * nothing is inferred from the spelling of codes.
 *
 * Three category pages (IID, KJAA, F+B) are missing from the supplied
 * distribution while entries still link to them. When absent they are
 * reconstructed from the surviving SMART index token, the indexed sense
 * records and the category labels on those senses' advanced-search pages.
 * A reconstructed page has no hierarchy details; it is listed under the root
 * and marked as reconstructed. An original page, when present, is used
 * instead.
 */
struct CategoryRelation {
    QString kind; // ancestor, parent, sibling or child, as on the source page
    QString code; // empty for the thesaurus root
    QString title;
};

struct Category {
    QString code;
    QString title;
    QString parent; // empty: the thesaurus root
    std::vector<CategoryRelation> relations; // source order
    bool reconstructed = false;
};

// A sense of a reconstructed category: the surviving index record and the
// advanced-search page that names the category.
struct ReconstructedResult {
    quint32 record;    // SMART ARL row
    QString senseId;   // the record's guid
    QString sensePath; // as collection
    QString display;   // the record's display markup
    QString label;     // headword of the display
};

struct ReconstructedCategory {
    QString code;
    QString title;
    std::vector<ReconstructedResult> results;

    // The page in the original's format, with a reconstruction notice and
    // unavailable hierarchy.
    QByteArray xml() const;
    // Label sources, index rows, sense ids, format version and the page's
    // SHA-256, for review.
    QByteArray provenanceJson() const;
};

class Thesaurus
{
public:
    // Category codes that may be reconstructed when their page is absent.
    static const QStringList &reconstructableCodes();
    static constexpr int ReconstructionVersion = 1;

    // Reads every category page and reconstructs absent known pages (without
    // an index they are reported in problems()). `cancelled` is polled
    // between pages. Throws CorpusError when a page is malformed.
    static std::shared_ptr<const Thesaurus> load(const Corpus &corpus, const SearchIndex *index, const std::function<bool()> &cancelled = {});

    // Throws CorpusError when `code` is not reconstructable, its original page
    // exists, or the surviving evidence is missing or conflicting.
    static ReconstructedCategory reconstruct(const Corpus &corpus, const SearchIndex &index, const QString &code);

    // One indexed record of the category's token and its sense page.
    struct Evidence {
        quint32 record;
        QString senseId;
        QString sensePath;
        QString display;
        QByteArray sensePage; // as collection XML
    };
    // The checks of reconstruct(): each sense page must have the record's id
    // and a non-empty label for `code`, all labels must agree, and at least
    // one sense must remain. Throws CorpusError naming what is missing or
    // conflicting.
    static ReconstructedCategory fromEvidence(const QString &code, const std::vector<Evidence> &evidence);

    // Writes the reconstructed pages (original path layout) and
    // provenance.json into `folder`, which must lie outside the corpus.
    // Everything is computed before anything is written. Returns the codes.
    static QStringList exportReconstructed(const Corpus &corpus, const SearchIndex &index, const QString &folder);

    const Category *category(const QString &code) const;
    // Categories under `code` ("" for the root), ordered by title.
    QStringList children(const QString &code) const;
    // From the root down to `code`'s parent.
    QStringList ancestors(const QString &code) const;
    qsizetype size() const
    {
        return qsizetype(m_categories.size());
    }
    // Absent known pages that could not be reconstructed, with the reason.
    const QStringList &problems() const
    {
        return m_problems;
    }

    // The SMART query for a category's vocabulary: its code as a prefix.
    static QString query(const QString &code);

private:
    std::vector<Category> m_categories;
    QHash<QString, qsizetype> m_byCode;
    QHash<QString, QStringList> m_children;
    QStringList m_problems;
};

}
