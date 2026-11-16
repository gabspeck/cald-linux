#pragma once

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace cald {
class Lexicon;
}

/*
 * The complete headword list in alphabetical order, read from the mapped
 * index (no per-row storage). Homographs are separate rows.
 */
class WordListModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

public:
    enum Role { LabelRole = Qt::UserRole + 1, HeadwordRowRole };
    Q_ENUM(Role)

    explicit WordListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The list row the word list shows for typed text (alphabetical
    // positioning), or -1 before the dictionary is ready.
    Q_INVOKABLE int positionFor(const QString &text) const;
    Q_INVOKABLE QString labelAt(int row) const;

private:
    void reset();
    std::shared_ptr<const cald::Lexicon> m_lexicon;
};
