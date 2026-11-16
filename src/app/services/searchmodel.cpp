#include "searchmodel.h"

#include <QPointer>

#include "dictionary.h"
#include "lexicon.h"
#include "lookupthread.h"
#include "normalize.h"
#include "searchindex.h"

SearchModel::SearchModel(QObject *parent)
    : QAbstractListModel(parent)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::corpusChanged, this, [this] {
            beginResetModel();
            m_results.clear();
            m_query.clear();
            m_error.clear();
            m_suggestions.clear();
            endResetModel();
            setSearching(false);
            Q_EMIT finished();
        });
    }
}

int SearchModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_results.size());
}

QVariant SearchModel::data(const QModelIndex &index, int role) const
{
    Dictionary *dictionary = Dictionary::instance();
    if (!index.isValid() || index.row() >= int(m_results.size()) || !dictionary || !dictionary->index()) {
        return {};
    }
    const auto &index_ = *dictionary->index();
    const cald::SearchResult &r = m_results[size_t(index.row())];
    const cald::index::ArlRecord &record = index_.records(cald::index::SearchCollection(m_collection))[r.record];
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
    const auto index = dictionary->index();
    const auto lexicon = dictionary->lexicon();
    const auto collection = cald::index::SearchCollection(m_collection);
    const bool main = collection == cald::index::Dictionary;
    QPointer<SearchModel> self(this);
    dictionary->lookup().submit(m_channel,
                                [index, lexicon, query, headword, collection, main](const cald::LookupThread::Cancelled &cancelled) {
        Outcome outcome;
        try {
            outcome.results = cald::QueryEngine(*index).search(query, collection, 0, cancelled);
        } catch (const cald::QueryError &error) {
            outcome.error = error.message();
        }
        if (!main) {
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
    }, [self, query](std::any result, std::exception_ptr error) {
        if (!self) {
            return;
        }
        self->beginResetModel();
        self->m_query = query;
        if (error) {
            self->m_results.clear();
            self->m_suggestions.clear();
            self->m_error = QStringLiteral("The search failed.");
        } else {
            auto outcome = std::any_cast<std::shared_ptr<Outcome>>(result);
            self->m_results = std::move(outcome->results);
            self->m_suggestions = outcome->suggestions;
            self->m_error = outcome->error;
        }
        self->endResetModel();
        self->setSearching(false);
        Q_EMIT self->finished();
    });
}

QString SearchModel::resultsText() const
{
    QStringList lines{QStringLiteral("Results for “%1”").arg(m_query)};
    for (int row = 0; row < rowCount(); ++row) {
        lines.append(data(index(row), DisplayRole).toString());
    }
    return lines.join(u'\n');
}
