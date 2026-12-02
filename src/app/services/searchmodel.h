#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <vector>

#include <memory>

#include "lookupthread.h"
#include "queryengine.h"

namespace cald {
class DictionaryBackend;
}

/*
 * Results of a dictionary, advanced or SMART search, run on the lookup
 * thread. A newer search supersedes an older one; its results never replace
 * newer ones. When a dictionary search matches nothing, `suggestions` holds
 * headwords with a similar spelling.
 */
class SearchModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString query READ query NOTIFY finished FINAL)
    Q_PROPERTY(bool searching READ isSearching NOTIFY searchingChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY finished FINAL)
    Q_PROPERTY(QStringList suggestions READ suggestions NOTIFY finished FINAL)
    Q_PROPERTY(int count READ rowCount NOTIFY finished FINAL)
    // Which index the model searches; set before searching. Dictionary is
    // the active dictionary's lookup (OED2: headwords, forms and lemmas).
    Q_PROPERTY(Collection collection MEMBER m_collection NOTIFY collectionChanged FINAL)
    // OED2: search the whole entry text instead (the Full text scope).
    Q_PROPERTY(bool fullText MEMBER m_fullText NOTIFY collectionChanged FINAL)
    // The words of the last full-text query, to highlight in its results.
    Q_PROPERTY(QStringList terms READ terms NOTIFY finished FINAL)

public:
    enum Role { DisplayRole = Qt::UserRole + 1, EntryIdRole, FocusRole, ContextRole, HighlightRole, ColourRole };
    Q_ENUM(Role)
    // The values of cald::index::SearchCollection.
    enum class Collection { Dictionary = 0, Advanced = 1, Smart = 2 };
    Q_ENUM(Collection)

    explicit SearchModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString query() const
    {
        return m_query;
    }
    bool isSearching() const
    {
        return m_searching;
    }
    QString errorMessage() const
    {
        return m_error;
    }
    QStringList suggestions() const
    {
        return m_suggestions;
    }
    QStringList terms() const
    {
        return m_terms;
    }

    // Searches the dictionary. With `headword`, a word-list label that a
    // typed query cannot reach still finds its entries (exact headword).
    Q_INVOKABLE void search(const QString &query, bool headword = false);
    // Drops the results and any search still running.
    Q_INVOKABLE void clear();
    // Entry id, focus, context and highlight of a result, for opening it.
    Q_INVOKABLE QVariantMap result(int row) const;
    // All results as text, one per line, with the query.
    Q_INVOKABLE QString resultsText() const;

Q_SIGNALS:
    void finished();
    void collectionChanged();
    void searchingChanged();
    // New results replaced the old rows in place, without a reset: views
    // keep their scroll position and current row unless they move them.
    void rowsReplaced();

private:
    void replaceResults(std::vector<cald::SearchResult> results);
    void setSearching(bool searching);

    QString m_query;
    QStringList m_terms;
    std::vector<cald::SearchResult> m_results;
    // What the results were searched in.
    std::shared_ptr<const cald::DictionaryBackend> m_backend;
    cald::index::SearchCollection m_searched = cald::index::Dictionary;
    bool m_fullText = false;
    QStringList m_suggestions;
    QString m_error;
    bool m_searching = false;
    Collection m_collection = Collection::Dictionary;
    cald::RequestChannel m_channel;
};
