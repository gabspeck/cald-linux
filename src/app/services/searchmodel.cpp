#include "searchmodel.h"

#include <QPointer>

#include "dictionary.h"
#include "dictionarybackend.h"
#include "lexicon.h"
#include "lookupthread.h"
#include "normalize.h"
#include "searchindex.h"

SearchModel::SearchModel(QObject *parent)
    : QAbstractListModel(parent)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        auto reset = [this, dictionary] {
            // A search still running for the dictionary being left is
            // dropped: its results belong to that dictionary.
            dictionary->lookup().cancel(m_channel);
            beginResetModel();
            m_results.clear();
            m_query.clear();
            m_error.clear();
            m_suggestions.clear();
            endResetModel();
            setSearching(false);
            Q_EMIT finished();
        };
        connect(dictionary, &Dictionary::activeChanged, this, reset);
        connect(dictionary, &Dictionary::sourceReopened, this, reset);
    }
}

int SearchModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_results.size());
}

QVariant SearchModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= int(m_results.size()) || !m_backend) {
        return {};
    }
    const auto &index_ = *m_backend->index();
    const cald::SearchResult &r = m_results[size_t(index.row())];
    if (r.record == cald::index::NoEntry) {
        // An OED2 entry found by its exact headword: no search record.
        const QString entryId = index_.string(index_.entries()[r.entry].id);
        switch (role) {
        case Qt::DisplayRole:
        case DisplayRole:
            return m_backend->entryLabel(entryId);
        case EntryIdRole:
        case FocusRole:
            return entryId;
        default:
            return QString();
        }
    }
    const cald::index::ArlRecord &record = index_.records(m_searched)[r.record];
    switch (role) {
    case Qt::DisplayRole:
    case DisplayRole:
        return cald::plainText(index_.string(record.display)).simplified();
    case EntryIdRole:
        return index_.string(index_.entries()[r.entry].id);
    case FocusRole:
        return index_.string(record.sourceId);
    case ContextRole:
        return index_.string(record.context);
    case HighlightRole:
        return index_.string(record.highlight);
    case ColourRole: {
        // The original result colours by kind (see Help → Colour key): the
        // display's leading <span class='arlN'>.
        static const QHash<QString, QString> colours{
            {QStringLiteral("arl1"), QStringLiteral("#003088")}, {QStringLiteral("arl2"), QStringLiteral("#003088")},
            {QStringLiteral("arl3"), QStringLiteral("#003088")}, {QStringLiteral("arl4"), QStringLiteral("#003088")},
            {QStringLiteral("arl5"), QStringLiteral("#006000")}, {QStringLiteral("arl6"), QStringLiteral("#0000ff")},
            {QStringLiteral("arl7"), QStringLiteral("#c00000")}};
        const QByteArrayView display = index_.bytes(record.display);
        static const QByteArray prefix("<span class='");
        if (!display.startsWith(prefix)) {
            return QString();
        }
        const QByteArrayView rest = display.mid(prefix.size());
        return colours.value(QString::fromLatin1(rest.left(rest.indexOf('\''))));
    }
    default:
        return {};
    }
}

QHash<int, QByteArray> SearchModel::roleNames() const
{
    return {{DisplayRole, "summary"}, {EntryIdRole, "entryId"}, {FocusRole, "focus"},
            {ContextRole, "context"}, {HighlightRole, "highlight"}, {ColourRole, "colour"}};
}

QVariantMap SearchModel::result(int row) const
{
    const QModelIndex i = index(row);
    return {{QStringLiteral("entryId"), data(i, EntryIdRole)},
            {QStringLiteral("focus"), data(i, FocusRole)},
            {QStringLiteral("context"), data(i, ContextRole)},
            {QStringLiteral("highlight"), data(i, HighlightRole)}};
}

void SearchModel::clear()
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        dictionary->lookup().cancel(m_channel);
    }
    beginResetModel();
    m_results.clear();
    m_query.clear();
    m_error.clear();
    m_suggestions.clear();
    endResetModel();
    setSearching(false);
    Q_EMIT finished();
}

void SearchModel::setSearching(bool searching)
{
    if (m_searching != searching) {
        m_searching = searching;
        Q_EMIT searchingChanged();
    }
}

void SearchModel::search(const QString &query, bool headword)
{
    Dictionary *dictionary = Dictionary::instance();
    if (!dictionary || !dictionary->isReady() || query.trimmed().isEmpty()) {
        return;
    }
    setSearching(true);
    struct Outcome {
        std::vector<cald::SearchResult> results;
        QStringList suggestions;
        QString error;
    };
    const auto backend = dictionary->backend();
    const auto index = backend->index();
    const auto lexicon = backend->lexicon();
    const bool main = m_collection == Collection::Dictionary;
    const bool fullText = main && m_fullText && backend->capabilities().testFlag(cald::DictionaryBackend::Capability::FullText);
    // The main lookup searches the active dictionary's own collections.
    const auto collection = !main ? cald::index::SearchCollection(m_collection)
        : fullText                ? backend->fullTextCollection()
                                  : backend->lookupCollection();
    QPointer<SearchModel> self(this);
    dictionary->lookup().submit(m_channel,
                                [index, lexicon, query, headword, collection, main, fullText](const cald::LookupThread::Cancelled &cancelled) {
        Outcome outcome;
        try {
            outcome.results = cald::QueryEngine(*index).search(query, collection, 0, cancelled);
        } catch (const cald::QueryError &error) {
            outcome.error = error.message();
        }
        if (!main || fullText) {
            return std::any(std::make_shared<Outcome>(std::move(outcome)));
        }
        // A chosen headword always opens, even when its spelling cannot be typed as a query.
        if (outcome.results.empty() && headword) {
            outcome.results = lexicon->headwordResults(query);
            outcome.error.clear();
        }
        if (outcome.results.empty() && outcome.error.isEmpty()) {
            outcome.suggestions = lexicon->suggestions(query);
        }
        return std::any(std::make_shared<Outcome>(std::move(outcome)));
    }, [self, query, backend, collection, fullText](std::any result, std::exception_ptr error) {
        if (!self) {
            return;
        }
        self->m_query = query;
        self->m_backend = backend;
        self->m_searched = collection;
        self->m_terms.clear();
        if (fullText) {
            // The query's words, without operators, for highlighting.
            for (const QString &word : QString(query).replace(u'"', u' ').replace(u'&', u' ').replace(u'|', u' ').split(u' ', Qt::SkipEmptyParts)) {
                self->m_terms.append(word);
            }
        }
        if (error) {
            self->replaceResults({});
            self->m_suggestions.clear();
            self->m_error = QStringLiteral("The search failed.");
        } else {
            auto outcome = std::any_cast<std::shared_ptr<Outcome>>(result);
            self->replaceResults(std::move(outcome->results));
            self->m_suggestions = outcome->suggestions;
            self->m_error = outcome->error;
        }
        self->setSearching(false);
        Q_EMIT self->finished();
    });
}

// A reset would make the views destroy and create every visible row, about
// a frame's worth of interface time per search on slow machines. Changing
// rows in place lets them keep their delegates and only rebind the roles.
void SearchModel::replaceResults(std::vector<cald::SearchResult> results)
{
    const int before = int(m_results.size());
    const int after = int(results.size());
    if (before == 0 || after == 0) {
        // No rows to keep: a reset creates only the visible rows, where an
        // insertion into an empty list builds more than the viewport holds.
        beginResetModel();
        m_results = std::move(results);
        endResetModel();
        return;
    }
    if (after < before) {
        beginRemoveRows({}, after, before - 1);
        m_results.resize(size_t(after));
        endRemoveRows();
    }
    const int kept = qMin(before, after);
    std::copy(results.begin(), results.begin() + kept, m_results.begin());
    if (kept > 0) {
        Q_EMIT dataChanged(index(0), index(kept - 1));
    }
    if (after > before) {
        beginInsertRows({}, before, after - 1);
        m_results.insert(m_results.end(), results.begin() + before, results.end());
        endInsertRows();
    }
    Q_EMIT rowsReplaced();
}

QString SearchModel::resultsText() const
{
    QStringList lines{QStringLiteral("Results for “%1”").arg(m_query)};
    for (int row = 0; row < rowCount(); ++row) {
        lines.append(data(index(row), DisplayRole).toString());
    }
    return lines.join(u'\n');
}
