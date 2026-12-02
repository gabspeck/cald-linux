#include "personalrowsmodel.h"

int PersonalRowsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QHash<int, QByteArray> PersonalRowsModel::roleNames() const
{
    return {{Qt::UserRole + 1, "rowId"}, {Qt::UserRole + 2, "name"}, {Qt::UserRole + 3, "entryId"},
            {Qt::UserRole + 4, "senseId"}, {Qt::UserRole + 5, "label"}, {Qt::UserRole + 6, "title"},
            {Qt::UserRole + 7, "body"}, {Qt::UserRole + 8, "modified"}, {Qt::UserRole + 9, "dictionary"},
            {Qt::UserRole + 10, "dictionaryLabel"}, {Qt::UserRole + 11, "corpusId"}};
}

QVariant PersonalRowsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.column() != 0 || index.row() >= rowCount()) {
        return {};
    }
    return row(index.row()).value(QString::fromLatin1(roleNames().value(role)));
}

QVariantMap PersonalRowsModel::row(int index) const
{
    return index >= 0 && index < rowCount() ? m_rows.at(index).toMap() : QVariantMap();
}

void PersonalRowsModel::replace(QVariantList rows)
{
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
    Q_EMIT countChanged();
}

int PersonalRowsModel::indexOfId(qint64 id) const
{
    for (int i = 0; i < rowCount(); ++i) {
        if (row(i).value(QStringLiteral("rowId")).toLongLong() == id) {
            return i;
        }
    }
    return -1;
}
