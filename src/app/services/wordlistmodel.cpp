#include "wordlistmodel.h"

#include "dictionary.h"
#include "lexicon.h"

WordListModel::WordListModel(QObject *parent)
    : QAbstractListModel(parent)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::readyChanged, this, &WordListModel::reset);
    }
    reset();
}

void WordListModel::reset()
{
    beginResetModel();
    Dictionary *dictionary = Dictionary::instance();
    m_lexicon = dictionary ? dictionary->lexicon() : nullptr;
    endResetModel();
}

int WordListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() || !m_lexicon ? 0 : int(m_lexicon->count());
}

QVariant WordListModel::data(const QModelIndex &index, int role) const
{
    if (!m_lexicon || !index.isValid()) {
        return {};
    }
    const qint64 row = m_lexicon->rowAt(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case LabelRole:
        return m_lexicon->label(row);
    case HeadwordRowRole:
        return row;
    default:
        return {};
    }
}

QHash<int, QByteArray> WordListModel::roleNames() const
{
    return {{LabelRole, "label"}, {HeadwordRowRole, "headwordRow"}};
}

int WordListModel::positionFor(const QString &text) const
{
    return m_lexicon ? int(m_lexicon->orderOf(m_lexicon->position(text))) : -1;
}

QString WordListModel::labelAt(int row) const
{
    return m_lexicon && row >= 0 && row < m_lexicon->count() ? m_lexicon->label(m_lexicon->rowAt(row)) : QString();
}
