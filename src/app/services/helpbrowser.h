#pragma once

#include <QAbstractListModel>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <vector>

/*
 * The help contents as list rows: the native Linux pages, then the original
 * help centre's books and topics (whtdata0.xml), each with its depth. A
 * filter matches all query words in each topic's title and text, retaining
 * its books. Searchable text is prepared on the background pool. Topics
 * are cald://help/ and cald://native/ URLs for the help web view.
 */
class HelpBrowser : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    Q_PROPERTY(int topicCount READ topicCount NOTIFY readyChanged FINAL)

public:
    enum Role { TitleRole = Qt::UserRole + 1, UrlRole, DepthRole, BookRole };

    explicit HelpBrowser(QObject *parent = nullptr);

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
    QString filter() const
    {
        return m_filter;
    }
    void setFilter(const QString &filter);
    int topicCount() const;

    Q_INVOKABLE void load();
    // The row showing a topic URL, or -1.
    Q_INVOKABLE int rowOf(const QUrl &url) const;
    Q_INVOKABLE QUrl urlAt(int row) const;
    // The topic for a help route of the application's pages ("smart",
    // "pictures", "exercises", ...), a native topic name, or an original path.
    Q_INVOKABLE static QUrl topic(const QString &route);
    // Every topic URL, in contents order (tests).
    QList<QUrl> topics() const;

Q_SIGNALS:
    void readyChanged();
    void filterChanged();

private:
    struct Row {
        QString title;
        QUrl url; // empty for books
        int depth;
        QString searchText;
    };
    void rebuild();

    std::vector<Row> m_all;
    std::vector<qsizetype> m_rows;
    bool m_loaded = false;
    bool m_loading = false;
    QString m_filter;
    QString m_error;
};
