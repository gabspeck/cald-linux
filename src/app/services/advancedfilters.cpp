#include "advancedfilters.h"

#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>

#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"

AdvancedFilters::AdvancedFilters(QObject *parent)
    : QAbstractListModel(parent)
{
}

int AdvancedFilters::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_filters.size());
}

QVariant AdvancedFilters::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const cald::AdvancedFilter &filter = m_filters[size_t(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return filter.name;
    case ChoicesRole: {
        QStringList choices{tr("any")};
        for (const auto &[label, token] : filter.values) {
            choices.append(label);
        }
        return choices;
    }
    case SelectedRole:
        return m_chosen[size_t(index.row())];
    default:
        return {};
    }
}

QHash<int, QByteArray> AdvancedFilters::roleNames() const
{
    return {{NameRole, "name"}, {ChoicesRole, "choices"}, {SelectedRole, "selected"}};
}

bool AdvancedFilters::anySelected() const
{
    return std::any_of(m_chosen.cbegin(), m_chosen.cend(), [](int choice) { return choice > 0; });
}

void AdvancedFilters::load()
{
    if (m_loaded || m_loading) {
        return;
    }
    Dictionary *dictionary = Dictionary::instance();
    const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    if (!corpus) {
        m_error = tr("No dictionary is open.");
        Q_EMIT readyChanged();
        return;
    }
    m_loading = true;
    QPointer<AdvancedFilters> self(this);
    QThreadPool::globalInstance()->start([self, corpus] {
        std::vector<cald::AdvancedFilter> filters;
        QString error;
        try {
            filters = cald::advancedFilters(*corpus);
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, filters = std::move(filters), error] {
            if (!self) {
                return;
            }
            self->m_loading = false;
            self->beginResetModel();
            self->m_filters = filters;
            self->m_chosen.assign(filters.size(), 0);
            self->endResetModel();
            self->m_loaded = error.isEmpty();
            self->m_error = error.isEmpty() ? QString() : tr("The advanced-search filters could not be read: %1").arg(error);
            Q_EMIT self->readyChanged();
            Q_EMIT self->selectionChanged();
        }, Qt::QueuedConnection);
    });
}

void AdvancedFilters::choose(int row, int choice)
{
    if (row < 0 || row >= rowCount() || choice < 0 || choice > int(m_filters[size_t(row)].values.size()) || m_chosen[size_t(row)] == choice) {
        return;
    }
    m_chosen[size_t(row)] = choice;
    Q_EMIT dataChanged(index(row), index(row), {SelectedRole});
    Q_EMIT selectionChanged();
}

int AdvancedFilters::chosen(int row) const
{
    return row >= 0 && row < rowCount() ? m_chosen[size_t(row)] : 0;
}

void AdvancedFilters::clear()
{
    for (int row = 0; row < rowCount(); ++row) {
        if (m_chosen[size_t(row)] != 0) {
            m_chosen[size_t(row)] = 0;
            Q_EMIT dataChanged(index(row), index(row), {SelectedRole});
        }
    }
    Q_EMIT selectionChanged();
}

QString AdvancedFilters::query(const QString &words) const
{
    QStringList tokens;
    for (size_t row = 0; row < m_filters.size(); ++row) {
        if (m_chosen[row] > 0) {
            tokens.append(m_filters[row].values[size_t(m_chosen[row] - 1)].second);
        }
    }
    return cald::advancedQuery(words, tokens);
}

QString AdvancedFilters::summary(const QString &words) const
{
    QStringList parts;
    if (!words.trimmed().isEmpty()) {
        parts.append(QStringLiteral("“%1”").arg(words.trimmed()));
    }
    for (size_t row = 0; row < m_filters.size(); ++row) {
        if (m_chosen[row] > 0) {
            parts.append(m_filters[row].values[size_t(m_chosen[row] - 1)].first);
        }
    }
    return parts.join(QStringLiteral(", "));
}
