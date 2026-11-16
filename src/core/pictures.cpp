#include "pictures.h"

#include <QPolygonF>
#include <QRegularExpression>

#include <cmath>

#include "corpus.h"
#include "corpuserror.h"
#include "table.h"
#include "virtualfiles.h"

namespace cald {

namespace {

QHash<QString, QString> attributes(QStringView tag)
{
    static const QRegularExpression attribute(QStringLiteral(R"re(([A-Za-z_][\w-]*)\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))re"));
    QHash<QString, QString> result;
    for (const QRegularExpressionMatch &match : attribute.globalMatchView(tag)) {
        const QString value = !match.captured(2).isNull() ? match.captured(2) : !match.captured(3).isNull() ? match.captured(3) : match.captured(4);
        result.insert(match.captured(1).toLower(), value);
    }
    return result;
}

// window.parent.areaClick('<sense id>', '<entry id>'), for example
// areaClick('000011967', '000011960') on the A-frame picture.
bool areaClick(const QString &call, QString &entry, QString &sense)
{
    static const QRegularExpression pattern(QStringLiteral(R"re(^\s*window\.parent\.areaClick\(['"](\d{9}|)['"],\s*['"](\d{9}|)['"]\);?\s*$)re"));
    const QRegularExpressionMatch match = pattern.match(call);
    if (!match.hasMatch()) {
        return false;
    }
    sense = match.captured(1);
    entry = match.captured(2);
    return true;
}

}

bool PictureArea::contains(const QPointF &point) const
{
    if (shape == u"default") {
        return true;
    }
    if (shape == u"rect" && coords.size() >= 4) {
        return QRectF(QPointF(coords[0], coords[1]), QPointF(coords[2], coords[3])).normalized().contains(point);
    }
    if (shape == u"circle" && coords.size() >= 3) {
        return std::hypot(point.x() - coords[0], point.y() - coords[1]) <= coords[2];
    }
    if ((shape == u"poly" || shape == u"polygon") && coords.size() >= 6) {
        QPolygonF polygon;
        for (qsizetype i = 0; i + 1 < coords.size(); i += 2) {
            polygon.append(QPointF(coords[i], coords[i + 1]));
        }
        return polygon.containsPoint(point, Qt::OddEvenFill);
    }
    return false;
}

QList<qreal> PictureArea::bounds() const
{
    if (shape == u"circle" && coords.size() >= 3) {
        return {coords[0] - coords[2], coords[1] - coords[2], 2 * coords[2], 2 * coords[2]};
    }
    if (coords.size() < 4) {
        return {};
    }
    qreal left = coords[0], top = coords[1], right = coords[0], bottom = coords[1];
    for (qsizetype i = 0; i + 1 < coords.size(); i += 2) {
        left = std::min(left, coords[i]);
        right = std::max(right, coords[i]);
        top = std::min(top, coords[i + 1]);
        bottom = std::max(bottom, coords[i + 1]);
    }
    return {left, top, right - left, bottom - top};
}

const PictureArea *PicturePage::areaAt(const QPointF &point) const
{
    // The first matching area wins, as in an HTML image map.
    for (const PictureArea &area : areas) {
        if (area.contains(point)) {
            return &area;
        }
    }
    return nullptr;
}

const PictureArea *PicturePage::area(const QString &id) const
{
    for (const PictureArea &area : areas) {
        if (area.id == id) {
            return &area;
        }
    }
    return nullptr;
}

std::vector<PictureTopic> pictureTopics(const Corpus &corpus)
{
    const Table table(corpus.root(), corpus.root() + QStringLiteral("/cald3.data/pict.skn/toc.skn"));
    std::vector<PictureTopic> topics;
    const int title = table.fieldIndex(u"TITLE");
    const int reference = table.fieldIndex(u"REF");
    for (qint64 row = 0; row < table.count(); ++row) {
        const QString page = table.text(row, reference);
        if (!page.isEmpty()) {
            topics.push_back({int(row), table.text(row, title).simplified(), cleanPath(page)});
        }
    }
    return topics;
}

PicturePage parsePicturePage(const QByteArray &html, const QString &path)
{
    PicturePage page;
    const QString text = QString::fromUtf8(html);
    static const QRegularExpression tags(QStringLiteral(R"re(<(img|area)\b([^>]*)>)re"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression number(QStringLiteral(R"re(^\s*-?\d+(\.\d+)?\s*$)re"));
    for (const QRegularExpressionMatch &match : tags.globalMatch(text)) {
        const QHash<QString, QString> a = attributes(match.capturedView(2));
        if (match.captured(1).compare(u"img", Qt::CaseInsensitive) == 0) {
            if (!page.image.isEmpty()) {
                continue; // the first image is the picture
            }
            const QString base = path.contains(u'/') ? path.section(u'/', 0, -2) + u'/' : QString();
            page.image = cleanPath(base + a.value(QStringLiteral("src")));
            page.size = QSize(a.value(QStringLiteral("width")).toInt(), a.value(QStringLiteral("height")).toInt());
            if (areaClick(a.value(QStringLiteral("area_click")), page.entryId, page.senseId)) {
                page.inertClick = page.senseId.isEmpty() && page.entryId.isEmpty();
            }
            continue;
        }
        PictureArea area;
        area.id = a.value(QStringLiteral("id"));
        area.title = a.value(QStringLiteral("title")).simplified();
        area.shape = a.value(QStringLiteral("shape")).toLower();
        if (area.shape == u"polygon") {
            area.shape = QStringLiteral("poly");
        }
        if (area.shape != u"rect" && area.shape != u"circle" && area.shape != u"poly" && area.shape != u"default") {
            continue;
        }
        bool valid = true;
        for (const QString &value : a.value(QStringLiteral("coords")).split(u',', Qt::SkipEmptyParts)) {
            if (!number.match(value).hasMatch()) {
                valid = false;
                break;
            }
            area.coords.append(value.toDouble());
        }
        if (!valid) {
            continue;
        }
        if (a.contains(QStringLiteral("area_click")) && !areaClick(a.value(QStringLiteral("area_click")), area.entryId, area.senseId)) {
            continue; // an unsupported script is never run
        }
        page.areas.push_back(std::move(area));
    }
    static const QRegularExpression title(QStringLiteral(R"re(<title>([^<]*)</title>)re"), QRegularExpression::CaseInsensitiveOption);
    page.title = title.match(text).captured(1).simplified();
    if (page.image.isEmpty() || !page.size.isValid() || page.size.isEmpty()) {
        throw CorpusError(QStringLiteral("Picture page %1 has no image").arg(path));
    }
    return page;
}

std::pair<QString, QString> pictureThumbnail(const Corpus &corpus, const QString &page)
{
    const QString name = page.section(u'.', 0, -2) + QStringLiteral(".jpg");
    if (corpus.find(QStringLiteral("thumb"), name) >= 0) {
        return {QStringLiteral("thumb"), name};
    }
    return {QStringLiteral("pict"), name};
}

}
