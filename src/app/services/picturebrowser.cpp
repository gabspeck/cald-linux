#include "picturebrowser.h"

#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>

#include "corpus.h"
#include "corpuserror.h"
#include "corpusimageprovider.h"
#include "dictionary.h"
#include "indexformat.h"
#include "searchindex.h"

int PictureAreas::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_areas.size());
}

QVariant PictureAreas::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const cald::PictureArea &area = m_areas[size_t(index.row())];
    const QList<qreal> bounds = area.bounds();
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return area.title;
    case AreaIdRole:
        return area.id;
    case XRole:
        return bounds.value(0);
    case YRole:
        return bounds.value(1);
    case WidthRole:
        return bounds.value(2);
    case HeightRole:
        return bounds.value(3);
    case PointsRole: {
        QVariantList points;
        for (qreal value : area.coords) {
            points.append(value);
        }
        return points;
    }
    case ShapeRole:
        return area.shape;
    case TargetRole:
        return !area.senseId.isEmpty();
    default:
        return {};
    }
}

QHash<int, QByteArray> PictureAreas::roleNames() const
{
    return {{AreaIdRole, "areaId"}, {TitleRole, "title"}, {XRole, "areaX"},      {YRole, "areaY"},     {WidthRole, "areaWidth"},
            {HeightRole, "areaHeight"}, {PointsRole, "points"}, {ShapeRole, "shape"}, {TargetRole, "target"}};
}

void PictureAreas::replace(std::vector<cald::PictureArea> areas)
{
    beginResetModel();
    m_areas = std::move(areas);
    endResetModel();
    Q_EMIT countChanged();
}

PictureBrowser::PictureBrowser(QObject *parent)
    : QAbstractListModel(parent)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::corpusChanged, this, [this] {
            beginResetModel();
            m_topics.clear();
            m_rows.clear();
            m_loaded = false;
            endResetModel();
            m_tocRow = -1;
            m_page = {};
            m_areas.replace({});
            m_history.clear();
            m_position = -1;
            Q_EMIT readyChanged();
            Q_EMIT pictureChanged();
            Q_EMIT historyChanged();
        });
    }
}

int PictureBrowser::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant PictureBrowser::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const cald::PictureTopic &topic = m_topics[size_t(m_rows[size_t(index.row())])];
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return topic.title;
    case TocRowRole:
        return topic.row;
    case ThumbnailRole: {
        // Thumbnails exist for most pictures; the others scale the picture.
        Dictionary *dictionary = Dictionary::instance();
        const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
        if (!corpus) {
            return QString();
        }
        const auto [collection, path] = cald::pictureThumbnail(*corpus, topic.page);
        return CorpusImageProvider::url(collection, path);
    }
    default:
        return {};
    }
}

QHash<int, QByteArray> PictureBrowser::roleNames() const
{
    return {{TitleRole, "title"}, {TocRowRole, "tocRow"}, {ThumbnailRole, "thumbnail"}};
}

int PictureBrowser::currentRow() const
{
    for (size_t i = 0; i < m_rows.size(); ++i) {
        if (m_topics[size_t(m_rows[i])].row == m_tocRow) {
            return int(i);
        }
    }
    return -1;
}

QString PictureBrowser::image() const
{
    return m_page.image.isEmpty() ? QString() : CorpusImageProvider::url(QStringLiteral("pict"), m_page.image);
}

void PictureBrowser::setFilter(const QString &filter)
{
    const QString trimmed = filter.trimmed();
    if (trimmed == m_filter) {
        return;
    }
    m_filter = trimmed;
    beginResetModel();
    rebuildRows();
    endResetModel();
    Q_EMIT filterChanged();
    Q_EMIT currentRowChanged();
}

void PictureBrowser::rebuildRows()
{
    m_rows.clear();
    for (size_t i = 0; i < m_topics.size(); ++i) {
        if (m_filter.isEmpty() || m_topics[i].title.contains(m_filter, Qt::CaseInsensitive)) {
            m_rows.push_back(qsizetype(i));
        }
    }
}

void PictureBrowser::setError(const QString &message)
{
    if (m_error != message) {
        m_error = message;
        Q_EMIT errorMessageChanged();
    }
}

void PictureBrowser::load()
{
    if (m_loaded || m_loading) {
        return;
    }
    Dictionary *dictionary = Dictionary::instance();
    const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    if (!corpus) {
        setError(tr("No dictionary is open."));
        return;
    }
    m_loading = true;
    QPointer<PictureBrowser> self(this);
    QThreadPool::globalInstance()->start([self, corpus] {
        std::vector<cald::PictureTopic> topics;
        QString error;
        try {
            topics = cald::pictureTopics(*corpus);
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, topics = std::move(topics), error] {
            if (!self) {
                return;
            }
            self->m_loading = false;
            self->beginResetModel();
            self->m_topics = topics;
            self->rebuildRows();
            self->endResetModel();
            self->m_loaded = error.isEmpty();
            self->setError(error.isEmpty() ? QString() : tr("The picture list could not be read: %1").arg(error));
            Q_EMIT self->readyChanged();
            if (self->m_hasPending) {
                self->m_hasPending = false;
                self->show(self->m_pending.tocRow, self->m_pending.area, true);
            }
        }, Qt::QueuedConnection);
    });
}

void PictureBrowser::open(int tocRow, const QString &area)
{
    if (!m_loaded) {
        m_pending = {tocRow, area};
        m_hasPending = true;
        load();
        return;
    }
    show(tocRow, area, true);
}

void PictureBrowser::reveal(int tocRow, const QString &area)
{
    setFilter(QString());
    open(tocRow, area);
}

void PictureBrowser::openRow(int row)
{
    if (row >= 0 && row < rowCount()) {
        show(m_topics[size_t(m_rows[size_t(row)])].row, {}, true);
    }
}

void PictureBrowser::back()
{
    if (canGoBack()) {
        --m_position;
        show(m_history[size_t(m_position)].tocRow, m_history[size_t(m_position)].area, false);
        Q_EMIT historyChanged();
    }
}

void PictureBrowser::forward()
{
    if (canGoForward()) {
        ++m_position;
        show(m_history[size_t(m_position)].tocRow, m_history[size_t(m_position)].area, false);
        Q_EMIT historyChanged();
    }
}

void PictureBrowser::show(int tocRow, const QString &area, bool record)
{
    if (m_topics.empty()) {
        return;
    }
    // Entry links name a table-of-contents row; anything else opens the first.
    auto topic = std::find_if(m_topics.cbegin(), m_topics.cend(), [&](const cald::PictureTopic &t) { return t.row == tocRow; });
    if (topic == m_topics.cend()) {
        topic = m_topics.cbegin();
    }
    if (record) {
        if (m_position >= 0 && m_history[size_t(m_position)].tocRow == topic->row && m_history[size_t(m_position)].area == area) {
            record = false; // already shown
        } else {
            m_history.resize(size_t(m_position + 1));
            m_history.push_back({topic->row, area});
            m_position = int(m_history.size()) - 1;
            Q_EMIT historyChanged();
        }
    }
    Dictionary *dictionary = Dictionary::instance();
    const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    if (!corpus) {
        return;
    }
    const quint64 generation = ++m_generation;
    const cald::PictureTopic chosen = *topic;
    QPointer<PictureBrowser> self(this);
    QThreadPool::globalInstance()->start([self, corpus, chosen, area, generation] {
        cald::PicturePage page;
        QString error;
        try {
            page = cald::parsePicturePage(corpus->read(QStringLiteral("pict"), chosen.page), chosen.page);
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, chosen, area, generation, page = std::move(page), error] {
            if (!self || generation != self->m_generation) {
                return; // a newer picture was chosen
            }
            if (!error.isEmpty()) {
                self->setError(tr("The picture “%1” could not be opened: %2").arg(chosen.title, error));
                return;
            }
            self->setError({});
            self->m_tocRow = chosen.row;
            self->m_title = chosen.title;
            self->m_page = page;
            self->m_areas.replace(page.areas);
            // An area id the picture does not have opens it without an outline.
            self->m_focusArea = page.area(area) ? area : QString();
            Q_EMIT self->pictureChanged();
            Q_EMIT self->focusAreaChanged();
            Q_EMIT self->currentRowChanged();
        }, Qt::QueuedConnection);
    });
}

int PictureBrowser::areaAt(qreal x, qreal y) const
{
    const cald::PictureArea *area = m_page.areaAt(QPointF(x, y));
    return area ? int(area - m_page.areas.data()) : -1;
}

bool PictureBrowser::activate(int area)
{
    QString entry;
    QString sense;
    QString title;
    if (area >= 0 && area < int(m_page.areas.size())) {
        const cald::PictureArea &chosen = m_page.areas[size_t(area)];
        entry = chosen.entryId;
        sense = chosen.senseId;
        title = chosen.title;
        if (m_focusArea != chosen.id) {
            m_focusArea = chosen.id;
            Q_EMIT focusAreaChanged();
        }
    } else {
        entry = m_page.entryId;
        sense = m_page.senseId;
        title = m_title;
    }
    if (sense.isEmpty()) {
        return false;
    }
    if (entry.isEmpty()) {
        // A few areas name only the sense; its entry comes from the index.
        Dictionary *dictionary = Dictionary::instance();
        const auto index = dictionary ? dictionary->index() : nullptr;
        const quint32 anchor = index ? index->findAnchor(sense.toLatin1()) : cald::index::NoEntry;
        if (anchor == cald::index::NoEntry) {
            setError(tr("The meaning of “%1” is not in this dictionary.").arg(title));
            return false;
        }
        entry = index->string(index->entries()[index->anchors()[anchor].entry].id);
    }
    m_lookupEntry = entry;
    m_lookupSense = sense;
    m_lookupTitle = title;
    Q_EMIT lookedUp();
    return true;
}

bool PictureBrowser::activateAt(qreal x, qreal y)
{
    const int area = areaAt(x, y);
    if (area >= 0) {
        return activate(area);
    }
    return activate(-1);
}
