#include "helpbrowser.h"

#include <QCoreApplication>
#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextDocument>
#include <QThreadPool>

#include <algorithm>
#include <functional>

#include "catalogs.h"
#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"

namespace {

QUrl helpUrl(const QString &path)
{
    QUrl url;
    url.setScheme(QStringLiteral("cald"));
    url.setHost(QStringLiteral("help"));
    url.setPath(u'/' + path);
    return url;
}

QUrl nativeUrl(const QString &topic)
{
    return QUrl(QStringLiteral("cald://native/") + topic + QStringLiteral(".html"));
}

}

HelpBrowser::HelpBrowser(QObject *parent)
    : QAbstractListModel(parent)
{
}

int HelpBrowser::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant HelpBrowser::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const Row &row = m_all[size_t(m_rows[size_t(index.row())])];
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return row.title;
    case UrlRole:
        return row.url;
    case DepthRole:
        return row.depth;
    case BookRole:
        return row.url.isEmpty();
    default:
        return {};
    }
}

QHash<int, QByteArray> HelpBrowser::roleNames() const
{
    return {{TitleRole, "title"}, {UrlRole, "url"}, {DepthRole, "depth"}, {BookRole, "book"}};
}

int HelpBrowser::topicCount() const
{
    return int(std::count_if(m_all.cbegin(), m_all.cend(), [](const Row &row) { return !row.url.isEmpty(); }));
}

QList<QUrl> HelpBrowser::topics() const
{
    QList<QUrl> urls;
    for (const Row &row : m_all) {
        if (!row.url.isEmpty()) {
            urls.append(row.url);
        }
    }
    return urls;
}

void HelpBrowser::setFilter(const QString &filter)
{
    if (filter.trimmed() == m_filter) {
        return;
    }
    m_filter = filter.trimmed();
    beginResetModel();
    rebuild();
    endResetModel();
    Q_EMIT filterChanged();
}

void HelpBrowser::rebuild()
{
    m_rows.clear();
    if (m_filter.isEmpty()) {
        for (size_t i = 0; i < m_all.size(); ++i) {
            m_rows.push_back(qsizetype(i));
        }
        return;
    }
    // Matching topics with the books above them.
    const QStringList words = m_filter.toCaseFolded().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    std::vector<bool> keep(m_all.size(), false);
    for (size_t i = 0; i < m_all.size(); ++i) {
        if (m_all[i].url.isEmpty() || !std::all_of(words.cbegin(), words.cend(), [&](const QString &word) {
                return m_all[i].searchText.contains(word);
            })) {
            continue;
        }
        keep[i] = true;
        int depth = m_all[i].depth;
        for (size_t j = i; j-- > 0 && depth > 0;) {
            if (m_all[j].url.isEmpty() && m_all[j].depth < depth) {
                keep[j] = true;
                depth = m_all[j].depth;
            }
        }
    }
    for (size_t i = 0; i < m_all.size(); ++i) {
        if (keep[i]) {
            m_rows.push_back(qsizetype(i));
        }
    }
}

int HelpBrowser::rowOf(const QUrl &url) const
{
    const QUrl plain = url.adjusted(QUrl::RemoveFragment | QUrl::RemoveQuery);
    for (size_t i = 0; i < m_rows.size(); ++i) {
        if (m_all[size_t(m_rows[i])].url == plain) {
            return int(i);
        }
    }
    return -1;
}

QUrl HelpBrowser::urlAt(int row) const
{
    return row >= 0 && row < rowCount() ? m_all[size_t(m_rows[size_t(row)])].url : QUrl();
}

QUrl HelpBrowser::topic(const QString &route)
{
    static const QHash<QString, QString> routes{
        {QStringLiteral("main"), QStringLiteral("the_dictionary_window_explained.htm")},
        {QStringLiteral("quick"), QStringLiteral("the_quickfind_window_explained.htm")},
        {QStringLiteral("super"), QStringLiteral("the_superwrite_window_explained.htm")},
        {QStringLiteral("smart"), QStringLiteral("using_smart_thesaurus.htm")},
        {QStringLiteral("advanced"), QStringLiteral("to_do_an_advanced_search.htm")},
        {QStringLiteral("pictures"), QStringLiteral("finding_and_working_with_pictures.htm")},
        {QStringLiteral("study"), QStringLiteral("to_view_study_pages.htm")},
        {QStringLiteral("exercises"), QStringLiteral("to_do_an_exercise.htm")},
        {QStringLiteral("lists"), QStringLiteral("working_with_your_lists.htm")},
        {QStringLiteral("notes"), QStringLiteral("to_view_your_notes.htm")},
        {QStringLiteral("preferences"), QStringLiteral("to_customise_the_dictionary.htm")},
        {QStringLiteral("legal"), QStringLiteral("legal.htm")},
        {QStringLiteral("editorial"), QStringLiteral("editorial_acknowledgements.htm")},
        {QStringLiteral("software"), QStringLiteral("software_acknowledgements.htm")},
    };
    static const QStringList native{QStringLiteral("linux"), QStringLiteral("keyboard"), QStringLiteral("desktop"), QStringLiteral("pronunciation"),
                                    QStringLiteral("recovery"), QStringLiteral("colours")};
    if (route.isEmpty()) {
        return helpUrl(QStringLiteral("welcome.htm"));
    }
    if (native.contains(route)) {
        return nativeUrl(route);
    }
    return helpUrl(routes.value(route, route));
}

void HelpBrowser::load()
{
    if (m_loaded || m_loading) {
        return;
    }
    Dictionary *dictionary = Dictionary::instance();
    const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    if (!corpus) {
        m_error = tr("No dictionary is open.");
        Q_EMIT readyChanged();
        return;
    }
    m_loading = true;
    QPointer<HelpBrowser> self(this);
    QThreadPool::globalInstance()->start([self, corpus] {
        std::vector<cald::HelpNode> contents;
        QString error;
        try {
            contents = cald::helpContents(*corpus);
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        std::vector<Row> rows{
            {tr("CALD3 on Linux"), QUrl(), 0, {}},
            {tr("CALD3 on Linux"), nativeUrl(QStringLiteral("linux")), 1, {}},
            {tr("Keyboard shortcuts"), nativeUrl(QStringLiteral("keyboard")), 1, {}},
            {tr("Looking up words from other applications"), nativeUrl(QStringLiteral("desktop")), 1, {}},
            {tr("Pronunciation practice"), nativeUrl(QStringLiteral("pronunciation")), 1, {}},
            {tr("Colour key"), nativeUrl(QStringLiteral("colours")), 1, {}},
            {tr("Solving problems"), nativeUrl(QStringLiteral("recovery")), 1, {}},
        };
        const std::function<void(const std::vector<cald::HelpNode> &, int)> add = [&](const std::vector<cald::HelpNode> &nodes, int depth) {
            for (const cald::HelpNode &node : nodes) {
                rows.push_back({node.name, node.url.isEmpty() ? QUrl() : helpUrl(node.url), depth, {}});
                add(node.children, depth + 1);
            }
        };
        add(contents, 0);
        try {
            for (Row &row : rows) {
                if (row.url.isEmpty()) {
                    continue;
                }
                QString html;
                if (row.url.host() == u"native") {
                    QFile file(QStringLiteral(":/assets/help") + row.url.path());
                    if (!file.open(QIODevice::ReadOnly)) {
                        throw cald::CorpusError(tr("Missing native help topic: %1").arg(row.url.path()));
                    }
                    html = QString::fromUtf8(file.readAll());
                } else {
                    const QByteArray bytes = corpus->read(QStringLiteral("help"), row.url.path().mid(1));
                    auto decoder = QStringDecoder("windows-1252");
                    html = decoder.isValid() ? decoder.decode(bytes) : QString::fromLatin1(bytes);
                }
                QTextDocument text;
                text.setHtml(html);
                const QString combined = row.title + u' ' + text.toPlainText();
                row.searchText = combined.toCaseFolded();
            }
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, rows = std::move(rows), error] {
            if (!self) {
                return;
            }
            self->m_loading = false;
            self->beginResetModel();
            self->m_all = std::move(rows);
            self->rebuild();
            self->endResetModel();
            self->m_loaded = error.isEmpty();
            self->m_error = error.isEmpty() ? QString() : tr("The help contents could not be read: %1").arg(error);
            Q_EMIT self->readyChanged();
        }, Qt::QueuedConnection);
    });
}
