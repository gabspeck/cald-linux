#pragma once

#include <QList>
#include <QPointF>
#include <QSize>
#include <QString>

#include <vector>

namespace cald {

class Corpus;

/*
 * The picture dictionary: the pictures listed in pict.skn/toc.skn (the
 * original's Pictures popup) and their pages, an image with an image map
 * whose areas name a dictionary sense (picture.js areaClick).
 */
struct PictureTopic {
    int row;       // table-of-contents row, as entry picture links name it
    QString title;
    QString page;  // pict collection path of its HTML page
};

struct PictureArea {
    QString id;      // the area's id attribute, as entry links name it
    QString title;
    QString shape;   // rect, circle, poly or default
    QList<qreal> coords;
    QString entryId; // empty for the few areas without a target
    QString senseId;

    // Whether `point` (image pixels) lies in the area.
    bool contains(const QPointF &point) const;
    // Smallest rectangle around the area, or empty for "default".
    QList<qreal> bounds() const;
};

struct PicturePage {
    QString title;
    QString image;  // pict collection path
    QSize size;     // declared width and height
    QString entryId; // a click on the picture itself, when the page has one
    QString senseId;
    bool inertClick = false; // the picture's click names no target
    std::vector<PictureArea> areas;

    // The topmost area at `point`, or nullptr.
    const PictureArea *areaAt(const QPointF &point) const;
    const PictureArea *area(const QString &id) const;
};

// Every listed picture (rows with a page), in table order.
std::vector<PictureTopic> pictureTopics(const Corpus &corpus);

// Parses a picture page. Its HTML is not XML (upper-case tags, unquoted
// attributes); only IMG and AREA tags are read. Ids must be nine digits and
// coordinates numbers. Throws CorpusError when the page has no image.
PicturePage parsePicturePage(const QByteArray &html, const QString &path);

// The thumbnail for a picture page: thumb/<name>.jpg when it exists,
// otherwise the picture itself (476 of 677 pictures have a thumbnail).
std::pair<QString, QString> pictureThumbnail(const Corpus &corpus, const QString &page);

}
