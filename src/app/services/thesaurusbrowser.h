#pragma once

#include <QAbstractListModel>
#include <QSet>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace cald {
class Thesaurus;
}

// The related categories of the selected SMART category, as the original's
// browse view listed them: broader, parent, the category itself, narrower,
// related (siblings), then "See also" categories of the sense it came from.
class RelatedCategories : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)
public:
    enum Role { KindRole = Qt::UserRole + 1, LabelRole, CodeRole, TitleRole, AvailableRole };
    struct Row {
        QString kind; // Broader, Parent, Current, Narrower, Related, SeeAlso, Unavailable
        QString label;
        QString code;
        QString title;
        bool available;
    };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(std::vector<Row> rows);
    const std::vector<Row> &rows() const
    {
        return m_rows;
    }
Q_SIGNALS:
    void countChanged();

private:
    std::vector<Row> m_rows;
};

/*
 * The SMART category hierarchy as rows for a list view: each visible
 * category with its depth and whether it is expanded. Selecting a category
 * expands the way to it. A filter shows the categories whose title contains
 * it, with their broader categories. The thesaurus is read on the thread pool
 * the first time it is needed and kept for the open dictionary.
 */
class ThesaurusBrowser : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged FINAL)
    Q_PROPERTY(bool ready READ isReady NOTIFY loadingChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY loadingChanged FINAL)
    Q_PROPERTY(int categoryCount READ categoryCount NOTIFY loadingChanged FINAL)
    Q_PROPERTY(QString code READ code NOTIFY selected FINAL)
    Q_PROPERTY(QString title READ title NOTIFY selected FINAL)
    Q_PROPERTY(bool reconstructed READ isReconstructed NOTIFY selected FINAL)
    // The SMART query for the selected category's vocabulary.
    Q_PROPERTY(QString query READ query NOTIFY selected FINAL)
    // Row of the selected category in the visible rows, or -1.
    Q_PROPERTY(int currentRow READ currentRow NOTIFY currentRowChanged FINAL)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    Q_PROPERTY(RelatedCategories *related READ related CONSTANT FINAL)

public:
    enum Role { CodeRole = Qt::UserRole + 1, TitleRole, DepthRole, ExpandableRole, ExpandedRole };

    explicit ThesaurusBrowser(QObject *parent = nullptr);
    ~ThesaurusBrowser() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool isLoading() const
    {
        return m_loading;
    }
    bool isReady() const
    {
        return m_thesaurus != nullptr;
    }
    QString errorMessage() const
    {
        return m_error;
    }
    int categoryCount() const;
    QString code() const
    {
        return m_code;
    }
    QString title() const;
    bool isReconstructed() const;
    QString query() const;
    int currentRow() const;
    QString filter() const
    {
        return m_filter;
    }
    void setFilter(const QString &filter);
    RelatedCategories *related()
    {
        return &m_related;
    }

    // Reads the thesaurus if needed; selects any pending category when done.
    Q_INVOKABLE void load();
    // Selects a category ("" for none), expanding the way to it. `also` are
    // the other categories of the sense it was opened from.
    Q_INVOKABLE void select(const QString &code, const QStringList &also = {});
    Q_INVOKABLE void selectRow(int row);
    // Shows a category from outside (an entry link, the Tools menu): clears
    // the filter, selects it, and reads the thesaurus first if needed.
    Q_INVOKABLE void reveal(const QString &code, const QStringList &also = {});
    // Follows a related category; the sense's other categories stay listed.
    Q_INVOKABLE void selectRelated(int row);
    Q_INVOKABLE void toggle(int row);
    Q_INVOKABLE QString codeAt(int row) const;
    // Whether the row's narrower categories are shown (false without any).
    Q_INVOKABLE bool isExpanded(int row) const;

Q_SIGNALS:
    void loadingChanged();
    void selected();
    void currentRowChanged();
    void filterChanged();

private:
    void rebuildRows();
    void updateRelated();

    std::shared_ptr<const cald::Thesaurus> m_thesaurus;
    bool m_loading = false;
    QString m_error;
    QString m_code;
    QStringList m_also;
    QString m_pending;
    QStringList m_pendingAlso;
    bool m_hasPending = false;
    QString m_filter;
    QSet<QString> m_expanded;
    struct Row {
        QString code;
        int depth;
    };
    std::vector<Row> m_rows;
    RelatedCategories m_related;
};
