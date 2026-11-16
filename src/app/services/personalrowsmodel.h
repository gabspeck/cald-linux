#pragma once

#include <QAbstractListModel>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

// Small personal collections, independent of the mapped dictionary models.
class PersonalRowsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE QVariantMap row(int index) const;
    Q_INVOKABLE int indexOfId(qint64 id) const;
    const QVariantList &rows() const { return m_rows; }
    void replace(QVariantList rows);
Q_SIGNALS:
    void countChanged();
private:
    QVariantList m_rows;
};
