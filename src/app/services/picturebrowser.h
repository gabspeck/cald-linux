#pragma once

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <vector>

#include "pictures.h"

// The hotspots of the picture shown: label, bounds and outline in image
// pixels, and whether it names a word.
class PictureAreas : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)
public:
    enum Role { AreaIdRole = Qt::UserRole + 1, TitleRole, XRole, YRole, WidthRole, HeightRole, PointsRole, ShapeRole, TargetRole };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(std::vector<cald::PictureArea> areas);
    const std::vector<cald::PictureArea> &areas() const
    {
        return m_areas;
    }
Q_SIGNALS:
    void countChanged();

private:
    std::vector<cald::PictureArea> m_areas;
};

/*
 * The picture dictionary: the listed pictures (filtered by title) with
 * thumbnails, the picture shown with its hotspots, the pictures viewed
 * (Back and Forward), and the meaning of the hotspot last chosen (the
 * original's Picture Look Up). Pages are read on the thread pool.
 */
class PictureBrowser : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged FINAL)
    Q_PROPERTY(int pictureCount READ pictureCount NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    // The picture shown.
    Q_PROPERTY(int tocRow READ tocRow NOTIFY pictureChanged FINAL)
    Q_PROPERTY(int currentRow READ currentRow NOTIFY currentRowChanged FINAL)
    Q_PROPERTY(QString title READ title NOTIFY pictureChanged FINAL)
    Q_PROPERTY(QString image READ image NOTIFY pictureChanged FINAL)
    Q_PROPERTY(int imageWidth READ imageWidth NOTIFY pictureChanged FINAL)
    Q_PROPERTY(int imageHeight READ imageHeight NOTIFY pictureChanged FINAL)
    Q_PROPERTY(bool imageClickable READ imageClickable NOTIFY pictureChanged FINAL)
    Q_PROPERTY(PictureAreas *areas READ areas CONSTANT FINAL)
    // The area an entry link pointed at, outlined until another is chosen.
    Q_PROPERTY(QString focusArea READ focusArea NOTIFY focusAreaChanged FINAL)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged FINAL)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged FINAL)
    // The meaning last looked up from the picture.
    Q_PROPERTY(QString lookupEntry READ lookupEntry NOTIFY lookedUp FINAL)
    Q_PROPERTY(QString lookupSense READ lookupSense NOTIFY lookedUp FINAL)
    Q_PROPERTY(QString lookupTitle READ lookupTitle NOTIFY lookedUp FINAL)

public:
    enum Role { TitleRole = Qt::UserRole + 1, TocRowRole, ThumbnailRole };

    explicit PictureBrowser(QObject *parent = nullptr);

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
    int pictureCount() const
    {
        return int(m_topics.size());
    }
    QString filter() const
    {
        return m_filter;
    }
    void setFilter(const QString &filter);
    int tocRow() const
    {
        return m_tocRow;
    }
    int currentRow() const;
    QString title() const
    {
        return m_title;
    }
    QString image() const;
    int imageWidth() const
    {
        return m_page.size.width();
    }
    int imageHeight() const
    {
        return m_page.size.height();
    }
    bool imageClickable() const
    {
        return !m_page.senseId.isEmpty();
    }
    PictureAreas *areas()
    {
        return &m_areas;
    }
    QString focusArea() const
    {
        return m_focusArea;
    }
    bool canGoBack() const
    {
        return m_position > 0;
    }
    bool canGoForward() const
    {
        return m_position + 1 < int(m_history.size());
    }
    QString lookupEntry() const
    {
        return m_lookupEntry;
    }
    QString lookupSense() const
    {
        return m_lookupSense;
    }
    QString lookupTitle() const
    {
        return m_lookupTitle;
    }

    // Reads the list of pictures if needed.
    Q_INVOKABLE void load();
    // Opens the picture at a table-of-contents row (entry links), outlining
    // `area` when the picture has it. Row -1 opens the first picture.
    Q_INVOKABLE void open(int tocRow, const QString &area = {});
    // Opens the picture at a row of the (filtered) list.
    Q_INVOKABLE void openRow(int row);
    // Shows a picture from outside (an entry link, the Tools menu): clears
    // the filter and opens it as open() does.
    Q_INVOKABLE void reveal(int tocRow, const QString &area = {});
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    // Index of the hotspot at a point of the image (image pixels), or -1.
    Q_INVOKABLE int areaAt(qreal x, qreal y) const;
    // Looks up a hotspot's meaning, or the picture's own when `area` is -1.
    // Returns false when it names no word.
    Q_INVOKABLE bool activate(int area);
    // Looks up whatever is at a point: a hotspot, else the picture's word.
    Q_INVOKABLE bool activateAt(qreal x, qreal y);

Q_SIGNALS:
    void readyChanged();
    void errorMessageChanged();
    void filterChanged();
    void pictureChanged();
    void currentRowChanged();
    void focusAreaChanged();
    void historyChanged();
    void lookedUp();

private:
    struct Visit {
        int tocRow;
        QString area;
    };
    void show(int tocRow, const QString &area, bool record);
    void rebuildRows();
    void setError(const QString &message);

    std::vector<cald::PictureTopic> m_topics;
    std::vector<qsizetype> m_rows; // visible topics
    bool m_loaded = false;
    bool m_loading = false;
    QString m_filter;
    bool m_hasPending = false;
    Visit m_pending{-1, {}};
    int m_tocRow = -1;
    QString m_title;
    cald::PicturePage m_page;
    PictureAreas m_areas;
    QString m_focusArea;
    std::vector<Visit> m_history;
    int m_position = -1;
    quint64 m_generation = 0;
    QString m_error;
    QString m_lookupEntry;
    QString m_lookupSense;
    QString m_lookupTitle;
};
