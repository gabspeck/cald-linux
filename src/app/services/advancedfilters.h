#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <vector>

#include "catalogs.h"

/*
 * The advanced-search form: every filter of the original as.js with its
 * values, and the value chosen for each ("any" is row 0). Read from the
 * corpus on the thread pool when first loaded.
 */
class AdvancedFilters : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY readyChanged FINAL)
    // Whether any filter has a value other than "any".
    Q_PROPERTY(bool anySelected READ anySelected NOTIFY selectionChanged FINAL)

public:
    enum Role { NameRole = Qt::UserRole + 1, ChoicesRole, SelectedRole };

    explicit AdvancedFilters(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool isReady() const
    {
        return m_loaded;
    }
    QString errorMessage() const
    {
        return m_error;
    }
    bool anySelected() const;

    Q_INVOKABLE void load();
    // `choice` 0 is "any", then the filter's values in source order.
    Q_INVOKABLE void choose(int row, int choice);
    Q_INVOKABLE int chosen(int row) const;
    // Sets every filter back to "any".
    Q_INVOKABLE void clear();
    // The advanced-search query for these filters and the optional words.
    Q_INVOKABLE QString query(const QString &words) const;
    // A short description of the search, for the results' heading.
    Q_INVOKABLE QString summary(const QString &words) const;

Q_SIGNALS:
    void readyChanged();
    void selectionChanged();

private:
    std::vector<cald::AdvancedFilter> m_filters;
    std::vector<int> m_chosen;
    bool m_loaded = false;
    bool m_loading = false;
    QString m_error;
};
