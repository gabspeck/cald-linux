#include "thesaurusbrowser.h"

#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <functional>

#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"
#include "searchindex.h"
#include "thesaurus.h"

int RelatedCategories::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant RelatedCategories::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const Row &row = m_rows[size_t(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case LabelRole:
        return row.label;
    case KindRole:
        return row.kind;
    case CodeRole:
        return row.code;
    case TitleRole:
        return row.title;
    case AvailableRole:
        return row.available;
    default:
        return {};
    }
}

QHash<int, QByteArray> RelatedCategories::roleNames() const
{
    return {{KindRole, "kind"}, {LabelRole, "label"}, {CodeRole, "code"}, {TitleRole, "title"}, {AvailableRole, "available"}};
}

void RelatedCategories::replace(std::vector<Row> rows)
{
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
    Q_EMIT countChanged();
}

ThesaurusBrowser::ThesaurusBrowser(QObject *parent)
    : QAbstractListModel(parent)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::corpusChanged, this, [this] {
            beginResetModel();
            m_thesaurus.reset();
            m_rows.clear();
            m_code.clear();
            m_expanded.clear();
            endResetModel();
            m_related.replace({});
            Q_EMIT loadingChanged();
            Q_EMIT selected();
            Q_EMIT currentRowChanged();
        });
    }
}

ThesaurusBrowser::~ThesaurusBrowser() = default;

int ThesaurusBrowser::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant ThesaurusBrowser::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount() || !m_thesaurus) {
        return {};
    }
    const Row &row = m_rows[size_t(index.row())];
    const cald::Category *category = m_thesaurus->category(row.code);
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return category ? category->title : row.code;
    case CodeRole:
        return row.code;
    case DepthRole:
        return row.depth;
    case ExpandableRole:
        return !m_thesaurus->children(row.code).isEmpty();
    case ExpandedRole:
        return !m_filter.isEmpty() || m_expanded.contains(row.code);
    default:
        return {};
    }
}

QHash<int, QByteArray> ThesaurusBrowser::roleNames() const
{
    return {{CodeRole, "code"}, {TitleRole, "title"}, {DepthRole, "depth"}, {ExpandableRole, "expandable"}, {ExpandedRole, "expanded"}};
}

int ThesaurusBrowser::categoryCount() const
{
    return m_thesaurus ? int(m_thesaurus->size()) : 0;
}

QString ThesaurusBrowser::title() const
{
    const cald::Category *category = m_thesaurus ? m_thesaurus->category(m_code) : nullptr;
    return category ? category->title : QString();
}

bool ThesaurusBrowser::isReconstructed() const
{
    const cald::Category *category = m_thesaurus ? m_thesaurus->category(m_code) : nullptr;
    return category && category->reconstructed;
}

QString ThesaurusBrowser::query() const
{
    return m_code.isEmpty() ? QString() : cald::Thesaurus::query(m_code);
}

int ThesaurusBrowser::currentRow() const
{
    for (size_t i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].code == m_code) {
            return int(i);
        }
    }
    return -1;
}

QString ThesaurusBrowser::codeAt(int row) const
{
    return row >= 0 && row < rowCount() ? m_rows[size_t(row)].code : QString();
}

bool ThesaurusBrowser::isExpanded(int row) const
{
    if (row < 0 || row >= rowCount() || !m_thesaurus || m_thesaurus->children(m_rows[size_t(row)].code).isEmpty()) {
        return false;
    }
    return !m_filter.isEmpty() || m_expanded.contains(m_rows[size_t(row)].code);
}

void ThesaurusBrowser::load()
{
    if (m_thesaurus || m_loading) {
        return;
    }
    Dictionary *dictionary = Dictionary::instance();
    const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    const auto index = dictionary ? dictionary->index() : nullptr;
    if (!corpus || !index) {
        m_error = tr("No dictionary is open.");
        Q_EMIT loadingChanged();
        return;
    }
    m_loading = true;
    m_error.clear();
    Q_EMIT loadingChanged();
    QPointer<ThesaurusBrowser> self(this);
    QThreadPool::globalInstance()->start([self, corpus, index] {
        std::shared_ptr<const cald::Thesaurus> thesaurus;
        QString error;
        try {
            thesaurus = cald::Thesaurus::load(*corpus, index.get());
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, thesaurus, error, corpus] {
            Dictionary *dictionary = Dictionary::instance();
            if (!self || !dictionary || dictionary->sharedCorpus() != corpus) {
                return; // another dictionary was opened meanwhile
            }
            self->m_loading = false;
            self->m_error = error.isEmpty() ? QString() : tr("The SMART thesaurus could not be read: %1").arg(error);
            self->m_thesaurus = thesaurus;
            self->beginResetModel();
            self->rebuildRows();
            self->endResetModel();
            Q_EMIT self->loadingChanged();
            if (self->m_hasPending) {
                self->m_hasPending = false;
                self->select(self->m_pending, self->m_pendingAlso);
            }
        }, Qt::QueuedConnection);
    });
}

void ThesaurusBrowser::select(const QString &code, const QStringList &also)
{
    if (!m_thesaurus) {
        m_pending = code;
        m_pendingAlso = also;
        m_hasPending = true;
        load();
        return;
    }
    if (!code.isEmpty() && !m_thesaurus->category(code)) {
        m_error = tr("The SMART category %1 is not in this dictionary.").arg(code);
        Q_EMIT loadingChanged();
        return;
    }
    if (!m_error.isEmpty() && m_thesaurus) {
        m_error.clear();
        Q_EMIT loadingChanged();
    }
    m_code = code;
    m_also = also;
    bool changed = false;
    for (const QString &ancestor : m_thesaurus->ancestors(code)) {
        if (!m_expanded.contains(ancestor)) {
            m_expanded.insert(ancestor);
            changed = true;
        }
    }
    if (changed) {
        beginResetModel();
        rebuildRows();
        endResetModel();
    }
    updateRelated();
    Q_EMIT selected();
    Q_EMIT currentRowChanged();
}

void ThesaurusBrowser::selectRow(int row)
{
    if (row >= 0 && row < rowCount()) {
        // The sense's other categories stay listed while browsing among them.
        select(m_rows[size_t(row)].code, m_also);
    }
}

void ThesaurusBrowser::reveal(const QString &code, const QStringList &also)
{
    setFilter(QString());
    select(code, also);
    if (code.isEmpty()) {
        load();
    }
}

void ThesaurusBrowser::selectRelated(int row)
{
    if (row >= 0 && row < m_related.rowCount() && m_related.rows()[size_t(row)].available) {
        QStringList also = m_also;
        if (!m_code.isEmpty() && also.contains(m_related.rows()[size_t(row)].code) && !also.contains(m_code)) {
            also.append(m_code); // moving among See also keeps the one left
        }
        select(m_related.rows()[size_t(row)].code, also);
    }
}

void ThesaurusBrowser::toggle(int row)
{
    if (row < 0 || row >= rowCount() || !m_filter.isEmpty()) {
        return;
    }
    const QString code = m_rows[size_t(row)].code;
    if (!m_expanded.remove(code)) {
        m_expanded.insert(code);
    }
    beginResetModel();
    rebuildRows();
    endResetModel();
    Q_EMIT currentRowChanged();
}

void ThesaurusBrowser::setFilter(const QString &filter)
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

void ThesaurusBrowser::rebuildRows()
{
    m_rows.clear();
    if (!m_thesaurus) {
        return;
    }
    QSet<QString> shown;
    if (!m_filter.isEmpty()) {
        // Matching titles and their broader categories, fully expanded.
        const std::function<void(const QString &)> collect = [&](const QString &code) {
            for (const QString &child : m_thesaurus->children(code)) {
                if (m_thesaurus->category(child)->title.contains(m_filter, Qt::CaseInsensitive)) {
                    shown.insert(child);
                    for (const QString &ancestor : m_thesaurus->ancestors(child)) {
                        shown.insert(ancestor);
                    }
                }
                collect(child);
            }
        };
        collect(QString());
    }
    const std::function<void(const QString &, int)> add = [&](const QString &code, int depth) {
        for (const QString &child : m_thesaurus->children(code)) {
            if (!m_filter.isEmpty() && !shown.contains(child)) {
                continue;
            }
            m_rows.push_back({child, depth});
            if (!m_filter.isEmpty() || m_expanded.contains(child)) {
                add(child, depth + 1);
            }
        }
    };
    add(QString(), 0);
}

void ThesaurusBrowser::updateRelated()
{
    std::vector<RelatedCategories::Row> rows;
    const cald::Category *current = m_thesaurus ? m_thesaurus->category(m_code) : nullptr;
    if (!current) {
        m_related.replace({});
        return;
    }
    const auto available = [&](const QString &code) {
        return !code.isEmpty() && m_thesaurus->category(code) != nullptr;
    };
    std::vector<cald::CategoryRelation> narrower;
    std::vector<cald::CategoryRelation> siblings;
    for (const cald::CategoryRelation &relation : current->relations) {
        if (relation.kind == u"ancestor" && !relation.code.isEmpty()) {
            rows.push_back({QStringLiteral("Broader"), tr("Broader: %1").arg(relation.title), relation.code, relation.title, available(relation.code)});
        } else if (relation.kind == u"parent" && !relation.code.isEmpty()) {
            rows.push_back({QStringLiteral("Parent"), tr("Parent: %1").arg(relation.title), relation.code, relation.title, available(relation.code)});
        } else if (relation.kind == u"child") {
            narrower.push_back(relation);
        } else if (relation.kind == u"sibling") {
            siblings.push_back(relation);
        }
    }
    rows.push_back({QStringLiteral("Current"), tr("This category: %1").arg(current->title), current->code, current->title, true});
    const auto byTitle = [](const cald::CategoryRelation &a, const cald::CategoryRelation &b) {
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    };
    std::stable_sort(narrower.begin(), narrower.end(), byTitle);
    std::stable_sort(siblings.begin(), siblings.end(), byTitle);
    for (const auto &relation : narrower) {
        rows.push_back({QStringLiteral("Narrower"), tr("Narrower: %1").arg(relation.title), relation.code, relation.title, available(relation.code)});
    }
    for (const auto &relation : siblings) {
        rows.push_back({QStringLiteral("Related"), tr("Related: %1").arg(relation.title), relation.code, relation.title, available(relation.code)});
    }
    for (const QString &code : m_also) {
        if (code != m_code && m_thesaurus->category(code)) {
            const QString title = m_thesaurus->category(code)->title;
            rows.push_back({QStringLiteral("SeeAlso"), tr("See also: %1").arg(title), code, title, true});
        }
    }
    if (current->reconstructed) {
        rows.push_back({QStringLiteral("Unavailable"), tr("Hierarchy details are unavailable for this reconstructed category."), QString(), QString(), false});
    }
    m_related.replace(std::move(rows));
}
