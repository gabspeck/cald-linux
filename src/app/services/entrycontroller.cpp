#include "entrycontroller.h"

#include "audioplayer.h"

#include <QGuiApplication>
#include <QQuickItem>
#include <cmath>

#include "cald3settings.h"
#include "corpus.h"
#include "preferences.h"
#include "corpuserror.h"
#include "dictionary.h"
#include "entrylinks.h"
#include "entryview.h"
#include "htmldocument.h"
#include "lexicon.h"
#include "normalize.h"
#include "queryengine.h"
#include "searchindex.h"
#include "lookupthread.h"
#include "validation.h"

EntryController::EntryController(QObject *parent)
    : QObject(parent)
    , m_font(QGuiApplication::font())
{
    // Resizing and theme changes arrive in bursts; build once they settle.
    m_relayout.setSingleShot(true);
    m_relayout.setInterval(60);
    connect(&m_relayout, &QTimer::timeout, this, &EntryController::relayout);
    connect(this, &EntryController::styleChanged, &m_relayout, qOverload<>(&QTimer::start));
    // Typing moves the word list on every key; build only where it rests.
    m_prefetch.setSingleShot(true);
    m_prefetch.setInterval(120);
    connect(&m_prefetch, &QTimer::timeout, this, [this] {
        Dictionary *dictionary = Dictionary::instance();
        if (!dictionary || !dictionary->isReady()) {
            return;
        }
        if (m_prefetchText.isEmpty()) {
            Request request;
            request.entryId = m_prefetchEntry;
            if (cached(cacheKey(request))) {
                return;
            }
        }
        const std::shared_ptr<const cald::Corpus> corpus = dictionary->sharedCorpus();
        const std::shared_ptr<const cald::SearchIndex> index = dictionary->index();
        const std::shared_ptr<const cald::Lexicon> lexicon = dictionary->lexicon();
        const cald::EntryStyle style = this->style();
        const cald::EntryOptions options = m_options;
        const QString givenEntry = m_prefetchEntry;
        const QString text = m_prefetchText;
        const QString settingsKey = cacheKey(Request{});
        QPointer<EntryController> self(this);
        dictionary->lookup().submit(m_prefetchChannel,
                                    [corpus, index, lexicon, givenEntry, text, style, options](const cald::LookupThread::Cancelled &cancelled) {
            QString entryId = givenEntry;
            if (!text.isEmpty()) {
                // What Enter would open: the first result, else the exact headword.
                std::vector<cald::SearchResult> results;
                try {
                    results = cald::QueryEngine(*index).search(text, cald::index::Dictionary, 1, cancelled);
                } catch (const cald::QueryError &) {
                }
                if (results.empty()) {
                    results = lexicon->headwordResults(text);
                }
                if (results.empty()) {
                    return std::any();
                }
                entryId = index->string(index->entries()[results.front().entry].id);
            }
            std::shared_ptr<cald::EntryDocument> document = cald::buildEntryDocument(*corpus, cald::idPath(entryId), style, options);
            if (!cancelled()) {
                cald::layoutParagraphs(*document, -1);
            }
            return std::any(document);
        }, [self, settingsKey](std::any result, std::exception_ptr error) {
            if (!self || error || !result.has_value()) {
                return;
            }
            auto document = std::any_cast<std::shared_ptr<cald::EntryDocument>>(result);
            // Stored only if the style and options are still the ones it was built for.
            if (self->cacheKey(Request{}) == settingsKey) {
                Request request;
                request.entryId = document->entryId;
                self->store(self->cacheKey(request), document);
            }
        });
    });
    // Documents of another style or width are of no use.
    connect(this, &EntryController::styleChanged, this, [this] { m_cache.clear(); });
    // Display preferences and text size come from the settings and apply to
    // every entry, however it is opened.
    applySettings();
    connect(Settings::self(), &KCoreConfigSkeleton::configChanged, this, &EntryController::applySettings);
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::corpusChanged, this, [this] {
            m_relayout.stop();
            m_prefetch.stop();
            m_cache.clear();
            m_document.reset();
            m_entryId.clear();
            m_current = {};
            m_pending = {};
            m_options.expanded.clear();
            m_query.clear();
            clearHistory();
            if (m_view) {
                m_view->setDocument(nullptr);
            }
            setLoading(false);
            setError({});
            Q_EMIT queryChanged();
            Q_EMIT opened();
        });
    }
}

void EntryController::applySettings()
{
    cald::EntryOptions options = m_options;
    options.phonetics = Settings::showPhonetics();
    options.ukSpeakers = Settings::showUkSpeakers();
    options.usSpeakers = Settings::showUsSpeakers();
    options.microphones = Settings::showMicrophones();
    options.grammar = Settings::showGrammar();
    options.irregular = Settings::showIrregularEndings();
    options.smart = Settings::showSmart();
    options.otherButtons = Settings::showOtherButtons();
    const qreal scale = Preferences::scaleFor(Settings::textSize());
    const bool optionsChanged = options.phonetics != m_options.phonetics || options.ukSpeakers != m_options.ukSpeakers
        || options.usSpeakers != m_options.usSpeakers || options.microphones != m_options.microphones || options.grammar != m_options.grammar
        || options.irregular != m_options.irregular || options.smart != m_options.smart || options.otherButtons != m_options.otherButtons;
    if (optionsChanged) {
        m_cache.clear();
        setOptions(options);
    }
    if (!qFuzzyCompare(scale, m_textScale)) {
        m_textScale = scale;
        Q_EMIT styleChanged();
    }
}

EntryController::~EntryController() = default;

EntryView *EntryController::view() const
{
    return m_view;
}

void EntryController::setView(EntryView *view)
{
    if (m_view == view) {
        return;
    }
    if (m_view) {
        disconnect(m_view, nullptr, this, nullptr);
    }
    m_view = view;
    if (m_view) {
        connect(m_view, &EntryView::linkActivated, this, &EntryController::activateLink);
        connect(m_view, &QQuickItem::widthChanged, this, [this] {
            if (m_document && !qFuzzyCompare(m_view->width(), m_laidOutWidth)) {
                m_relayout.start();
            }
        });
    }
    Q_EMIT viewChanged();
}

QQuickItem *EntryController::flickable() const
{
    return m_flickable;
}

void EntryController::setFlickable(QQuickItem *flickable)
{
    if (m_flickable != flickable) {
        m_flickable = flickable;
        Q_EMIT flickableChanged();
    }
}

QString EntryController::title() const
{
    return m_document ? m_document->title : QString();
}

void EntryController::setOptions(const cald::EntryOptions &options)
{
    m_cache.clear();
    m_options = options;
    if (m_document) {
        m_relayout.start();
    }
}

void EntryController::setLoading(bool loading)
{
    if (m_loading != loading) {
        m_loading = loading;
        Q_EMIT loadingChanged();
    }
}

void EntryController::setError(const QString &message)
{
    if (m_error != message) {
        m_error = message;
        Q_EMIT errorMessageChanged();
    }
}

cald::EntryStyle EntryController::style() const
{
    cald::EntryStyle style;
    style.font = m_font;
    if (m_textScale != 1.0) {
        if (m_font.pixelSize() > 0) {
            style.font.setPixelSize(qMax(1, qRound(m_font.pixelSize() * m_textScale)));
        } else {
            style.font.setPointSizeF((m_font.pointSizeF() > 0 ? m_font.pointSizeF() : 10) * m_textScale);
        }
    }
    style.text = m_textColor;
    style.muted = m_mutedColor;
    style.accent = m_accentColor;
    style.link = m_linkColor;
    style.width = m_view && m_view->width() > 0 ? m_view->width() : 800;
    return style;
}

qreal EntryController::scrollPosition() const
{
    return m_flickable ? m_flickable->property("contentY").toReal() : 0;
}

void EntryController::open(const QString &entryId, const QString &focus, const QString &context, const QString &highlight, qreal scrollY)
{
    Request request;
    request.entryId = entryId;
    request.focus = focus;
    request.context = context.isEmpty() ? focus : context;
    request.highlight = highlight.isEmpty() ? focus : highlight;
    request.scrollY = scrollY;
    request.query = m_query;
    record(request);
    start(request);
}

QString EntryController::cacheKey(const Request &request) const
{
    QStringList expanded(m_options.expanded.cbegin(), m_options.expanded.cend());
    expanded.sort();
    const cald::EntryStyle s = style();
    const auto &o = m_options;
    QStringList parts{request.entryId, request.collection, request.path, request.resultsQuery, request.senseId, QString::number(request.resultsCollection),
                      QString::number(request.resultsLimit), s.font.toString(), QString::number(s.width, 'g', 17),
                      s.text.name(QColor::HexArgb), s.link.name(QColor::HexArgb), s.muted.name(QColor::HexArgb),
                      s.accent.name(QColor::HexArgb), QString::number(int(o.mode)), expanded.join(u',')};
    for (bool value : {o.phonetics, o.ukSpeakers, o.usSpeakers, o.microphones, o.grammar, o.irregular, o.smart, o.otherButtons, o.expandAll}) {
        parts.append(QString::number(int(value)));
    }
    return parts.join(QChar(0x1f));
}

std::shared_ptr<cald::EntryDocument> EntryController::cached(const QString &key)
{
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        if (it->first == key) {
            auto document = it->second;
            m_cache.erase(it);
            m_cache.insert(m_cache.begin(), {key, document});
            return document;
        }
    }
    return nullptr;
}

void EntryController::store(const QString &key, std::shared_ptr<cald::EntryDocument> document)
{
    if (!document || document->laidOut != int(document->paragraphs.size())) {
        return; // only complete documents are shared between opens
    }
    std::erase_if(m_cache, [&](const auto &item) { return item.first == key; });
    m_cache.insert(m_cache.begin(), {key, std::move(document)});
    if (m_cache.size() > size_t(CacheSize)) {
        m_cache.pop_back();
    }
}

QStringList EntryController::cachedEntries() const
{
    QStringList ids;
    for (const auto &item : m_cache) {
        ids.append(item.second->entryId);
    }
    return ids;
}

void EntryController::prefetch(const QString &entryId)
{
    m_prefetchEntry = entryId;
    m_prefetchText.clear();
    m_prefetch.start();
}

void EntryController::prefetchLookup(const QString &text)
{
    m_prefetchEntry.clear();
    m_prefetchText = text.trimmed();
    if (!m_prefetchText.isEmpty()) {
        m_prefetch.start();
    }
}

void EntryController::start(const Request &startRequest)
{
    Request request = startRequest;
    request.key = cacheKey(request);
    m_pending = request;
    Dictionary *dictionary = Dictionary::instance();
    if (dictionary) {
        // A cache hit is still a new navigation: supersede earlier work even
        // when no replacement lookup job needs to be submitted.
        dictionary->lookup().cancel(m_entryChannel);
        dictionary->lookup().cancel(m_restChannel);
    }
    // A ready document opens without the lookup thread: back, forward and
    // the word-list prefetch land here.
    if (request.keepParagraph < 0) {
        if (auto document = cached(request.key)) {
            shown(request, document);
            return;
        }
    }
    if (!dictionary || !dictionary->corpus()) {
        setError(QStringLiteral("No dictionary is open"));
        return;
    }
    setLoading(true);
    const cald::EntryStyle style = this->style();
    const cald::EntryOptions options = m_options;
    const qreal screen = m_flickable && m_flickable->height() > 0 ? m_flickable->height() : 800;
    // The lookup job keeps the corpus alive even if another one is opened meanwhile.
    const std::shared_ptr<const cald::Corpus> corpus = dictionary->sharedCorpus();
    const std::shared_ptr<const cald::SearchIndex> index = dictionary->index();
    QPointer<EntryController> self(this);
    dictionary->lookup().submit(m_entryChannel, [corpus, index, request, style, options, screen](const cald::LookupThread::Cancelled &cancelled) {
        std::shared_ptr<cald::EntryDocument> document;
        if (!request.senseId.isEmpty()) {
            document = cald::buildResultsDocument(*corpus, {{request.entryId, request.senseId, cald::idPath(request.senseId), request.resultsTitle}},
                                                  request.resultsTitle, style, options);
        } else if (request.resultsCollection >= 0) {
            const auto collection = cald::index::SearchCollection(request.resultsCollection);
            const auto records = index->records(collection);
            std::vector<cald::ResultItem> items;
            for (const cald::SearchResult &result : cald::QueryEngine(*index).search(request.resultsQuery, collection, 0, cancelled)) {
                const cald::index::ArlRecord &record = records[result.record];
                items.push_back({index->string(index->entries()[result.entry].id), index->string(record.sourceId), index->string(record.resource),
                                 cald::plainText(index->string(record.display)).simplified()});
            }
            document = cald::buildResultsDocument(*corpus, items, request.resultsTitle, style, options, size_t(request.resultsLimit));
        } else if (request.collection.isEmpty()) {
            document = cald::buildEntryDocument(*corpus, cald::idPath(request.entryId), style, options);
        } else {
            document = cald::buildHtmlDocument(*corpus, *index, request.collection, request.path, style);
        }
        // Lay out what the first screens need: through the target, two screens on.
        const int target = request.keepParagraph >= 0 ? request.keepParagraph : document->paragraphOf(request.highlight);
        if (request.scrollY >= 0 && request.keepParagraph < 0) {
            cald::layoutParagraphs(*document, request.scrollY + 3 * screen);
        } else {
            cald::layoutThrough(*document, qMax(0, target), 2 * screen);
        }
        return std::any(document);
    }, [self, request](std::any result, std::exception_ptr error) {
        if (!self) {
            return;
        }
        if (error) {
            try {
                std::rethrow_exception(error);
            } catch (const cald::CorpusError &e) {
                self->setError(e.message());
            } catch (const std::exception &e) {
                self->setError(QString::fromLocal8Bit(e.what()));
            }
            self->setLoading(false);
            return;
        }
        self->shown(request, std::any_cast<std::shared_ptr<cald::EntryDocument>>(result));
    });
}

void EntryController::shown(const Request &request, std::shared_ptr<cald::EntryDocument> document)
{
    m_current = request;
    m_document = document;
    m_entryId = request.entryId;
    // The history shows page titles once they are known.
    for (Request &entry : m_history) {
        if (entry.entryId == request.entryId && entry.title.isEmpty()) {
            entry.title = document->title;
            Q_EMIT historyChanged();
        }
    }
    m_laidOutWidth = document->width;
    setError({});
    if (m_view) {
        m_view->setDocument(document);
        m_view->setHighlights(request.focus, request.context);
    }
    // Where to read from: the kept paragraph, a saved position, or the target.
    qreal y = 0;
    if (request.keepParagraph >= 0 && request.keepParagraph < int(document->paragraphs.size())) {
        cald::layoutThrough(*document, request.keepParagraph, 0);
    }
    if (request.keepParagraph >= 0 && request.keepParagraph < document->laidOut) {
        y = document->paragraphs[size_t(request.keepParagraph)].y + request.keepOffset;
    } else if (request.scrollY >= 0) {
        y = request.scrollY;
    } else if (m_view && !request.highlight.isEmpty()) {
        const QRectF target = m_view->elementRect(request.highlight);
        if (!target.isNull()) {
            y = qMax<qreal>(0, target.top() - 2 * document->margin);
        }
    }
    if (m_flickable) {
        m_flickable->setProperty("contentHeight", document->laidOutHeight());
        m_flickable->setProperty("contentY", y);
    }
    setLoading(false);
    Q_EMIT opened();
    if (request.keepParagraph < 0 && request.collection.isEmpty() && request.resultsCollection < 0 && request.senseId.isEmpty()) {
        Q_EMIT navigated();
    }

    // The rest of the entry, laid out right after it is shown.
    if (document->laidOut == int(document->paragraphs.size())) {
        store(request.key, document);
    } else {
        Dictionary *dictionary = Dictionary::instance();
        const std::shared_ptr<const cald::EntryDocument> readOnly = document;
        QPointer<EntryController> self(this);
        dictionary->lookup().submit(m_restChannel, [readOnly](const cald::LookupThread::Cancelled &) {
            return std::any(std::make_shared<cald::ParagraphLayouts>(
                cald::layoutRange(*readOnly, readOnly->laidOut, int(readOnly->paragraphs.size()))));
        }, [self, document, key = request.key](std::any result, std::exception_ptr error) {
            if (!self || error || self->m_document != document) {
                return; // a newer entry or layout replaced this one
            }
            cald::attachLayouts(*document, std::move(*std::any_cast<std::shared_ptr<cald::ParagraphLayouts>>(result)));
            self->store(key, document); // under the options it was built with
            if (self->m_view) {
                self->m_view->documentGrew();
            }
            if (self->m_flickable) {
                self->m_flickable->setProperty("contentHeight", document->laidOutHeight());
            }
        });
    }
}

void EntryController::record(const Request &request)
{
    // The page being left keeps its reading position.
    if (m_position >= 0 && m_position < int(m_history.size()) && m_document) {
        m_history[size_t(m_position)].scrollY = scrollPosition();
    }
    m_history.resize(size_t(m_position + 1));
    Request entry = request;
    entry.keepParagraph = -1;
    m_history.push_back(entry);
    if (m_history.size() > size_t(HistorySize)) {
        m_history.erase(m_history.begin());
    }
    m_position = int(m_history.size()) - 1;
    Q_EMIT historyChanged();
}

void EntryController::restore(int position)
{
    if (position < 0 || position >= int(m_history.size()) || position == m_position) {
        return;
    }
    if (m_position >= 0 && m_position < int(m_history.size()) && m_document) {
        m_history[size_t(m_position)].scrollY = scrollPosition();
    }
    m_position = position;
    Q_EMIT historyChanged();
    const Request request = m_history[size_t(position)];
    m_query = request.query;
    Q_EMIT queryChanged();
    Q_EMIT restored(request.query);
    start(request);
}

QStringList EntryController::historyTitles() const
{
    QStringList titles;
    for (const Request &request : m_history) {
        titles.append(request.title.isEmpty() ? request.entryId : request.title);
    }
    return titles;
}

QVariantMap EntryController::historyState() const
{
    QVariantList entries;
    for (int i = 0; i < int(m_history.size()); ++i) {
        const Request &entry = m_history[size_t(i)];
        const qreal scroll = i == m_position && entry.entryId == m_current.entryId ? scrollPosition() : qMax<qreal>(0, entry.scrollY);
        entries.append(QVariantMap{{QStringLiteral("entryId"), entry.entryId}, {QStringLiteral("senseId"), entry.focus},
                                   {QStringLiteral("query"), entry.query}, {QStringLiteral("scroll"), scroll},
                                   {QStringLiteral("title"), entry.title}});
    }
    return {{QStringLiteral("entries"), entries}, {QStringLiteral("position"), m_position}};
}

void EntryController::restoreHistoryState(const QVariantMap &state)
{
    Dictionary *dictionary = Dictionary::instance();
    if (!dictionary || !dictionary->isReady()) {
        return;
    }
    std::vector<Request> history;
    const QVariantList entries = state.value(QStringLiteral("entries")).toList();
    if (entries.size() > HistorySize) {
        return;
    }
    for (const QVariant &value : entries) {
        const auto row = value.toMap();
        Request request;
        request.entryId = row.value(QStringLiteral("entryId")).toString();
        request.focus = row.value(QStringLiteral("senseId")).toString();
        request.context = request.highlight = request.focus;
        request.query = row.value(QStringLiteral("query")).toString();
        request.title = row.value(QStringLiteral("title")).toString();
        request.scrollY = row.value(QStringLiteral("scroll")).toReal();
        if (!std::isfinite(request.scrollY) || request.scrollY < 0) {
            request.scrollY = 0;
        }
        // Supplement identities already carry collection/path. Other entries
        // must still resolve in this corpus before becoming navigable history.
        if (request.entryId.startsWith(u"extra/wordbuild/") || request.entryId.startsWith(u"extra/vending/")) {
            request.collection = request.entryId.section(u'/', 0, 1);
            request.path = request.entryId.section(u'/', 2);
        } else if (dictionary->index()->findAnchor(request.entryId.toUtf8()) == cald::index::NoEntry) {
            return;
        }
        history.push_back(request);
    }
    const int position = state.value(QStringLiteral("position"), -1).toInt();
    if (position < 0 || position >= int(history.size())) {
        return;
    }
    m_history = std::move(history);
    m_position = -1;
    restore(position);
}

void EntryController::forward()
{
    restore(m_position + 1);
}

void EntryController::goTo(int index)
{
    restore(index);
}

void EntryController::clearHistory()
{
    m_history.clear();
    m_position = -1;
    Q_EMIT historyChanged();
}

void EntryController::openSupplement(const QString &collection, const QString &path)
{
    Request request;
    request.entryId = collection + u'/' + path;
    request.collection = collection;
    request.path = path;
    request.query = m_query;
    record(request);
    start(request);
}

void EntryController::openResults(int collection, const QString &query, const QString &title)
{
    Request request;
    request.resultsCollection = collection;
    request.resultsQuery = query;
    request.resultsTitle = title;
    request.query = m_query;
    record(request);
    start(request);
}

void EntryController::openSense(const QString &entryId, const QString &senseId, const QString &label)
{
    Request request;
    request.entryId = entryId;
    request.senseId = senseId;
    request.resultsTitle = label;
    record(request);
    start(request);
}

void EntryController::clear()
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        dictionary->lookup().cancel(m_entryChannel);
        dictionary->lookup().cancel(m_restChannel);
    }
    m_current = Request();
    m_pending = Request();
    m_document.reset();
    m_entryId.clear();
    if (m_view) {
        m_view->setDocument(nullptr);
    }
    if (m_flickable) {
        m_flickable->setProperty("contentHeight", 0);
        m_flickable->setProperty("contentY", 0);
    }
    setLoading(false);
    setError({});
    Q_EMIT opened();
}

void EntryController::activateLink(const QString &href)
{
    cald::EntryLink link;
    try {
        link = cald::parseEntryLink(href);
    } catch (const cald::CorpusError &error) {
        setError(error.message());
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Entry) {
        if (m_discovery) {
            Q_EMIT entryRequested(link.target, link.fragment);
        } else {
            open(link.target, link.fragment, link.fragment, link.fragment);
        }
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Action && link.target == u"study") {
        Q_EMIT studyRequested(link.args.value(QStringLiteral("group")).toInt(), link.args.value(QStringLiteral("row")).toInt());
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Action && link.target == u"picture") {
        Q_EMIT pictureRequested(link.args.value(QStringLiteral("row")).toInt(), link.args.value(QStringLiteral("area")));
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Category) {
        Q_EMIT categoryRequested(link.target, link.args.value(QStringLiteral("also")).split(u',', Qt::SkipEmptyParts));
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Action && link.target == u"more" && m_current.resultsCollection >= 0) {
        // More results below the ones shown, keeping the reading position.
        Request request = m_current;
        request.resultsLimit = link.args.value(QStringLiteral("count")).toInt();
        request.scrollY = scrollPosition();
        m_current.resultsLimit = request.resultsLimit;
        if (m_position >= 0 && m_position < int(m_history.size())) {
            m_history[size_t(m_position)].resultsLimit = request.resultsLimit;
        }
        start(request);
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Action && link.target == u"supplement") {
        openSupplement(link.args.value(QStringLiteral("collection")), link.args.value(QStringLiteral("path")));
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Action && link.target == u"play") {
        const QString path = link.args.value(QStringLiteral("path"));
        QString variant;
        if (m_document) {
            for (const auto &recording : m_document->recordings) {
                if (recording.path == path) {
                    variant = recording.variant;
                    break;
                }
            }
        }
        if (AudioPlayer *player = AudioPlayer::instance()) {
            player->play(path, variant);
        }
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Action && link.target == u"record") {
        Q_EMIT practiceRequested(link.args.value(QStringLiteral("word")), link.args.value(QStringLiteral("uk")), link.args.value(QStringLiteral("us")));
        return;
    }
    if (link.kind == cald::EntryLink::Kind::Action && link.target == u"expand" && m_document) {
        // Open or close the panel, keeping its header where it is on screen.
        const QString key = link.args.value(QStringLiteral("key"));
        if (!m_options.expanded.remove(key)) {
            m_options.expanded.insert(key);
        }
        Request request = m_current;
        request.scrollY = -1;
        for (const auto &supplement : m_document->supplements) {
            if (supplement.key == key && supplement.paragraph < m_document->laidOut) {
                request.keepParagraph = supplement.paragraph;
                request.keepOffset = scrollPosition() - m_document->paragraphs[size_t(supplement.paragraph)].y;
            }
        }
        start(request);
        return;
    }
    Q_EMIT actionRequested(href);
}

void EntryController::back()
{
    restore(m_position - 1);
}

void EntryController::relayout()
{
    if (m_loading) {
        // A request is in flight: build it again with the new style rather
        // than going back to the entry shown before it.
        Request request = m_pending;
        start(request);
        return;
    }
    if (!m_document) {
        return;
    }
    // Keep the paragraph at the top of the viewport where it is.
    Request request = m_current;
    const qreal top = scrollPosition();
    const auto &paragraphs = m_document->paragraphs;
    for (int i = 0; i < m_document->laidOut; ++i) {
        if (paragraphs[size_t(i)].y + paragraphs[size_t(i)].height > top) {
            request.keepParagraph = i;
            request.keepOffset = top - paragraphs[size_t(i)].y;
            break;
        }
    }
    request.scrollY = -1;
    start(request);
}

QString EntryController::pageText() const
{
    if (!m_document) {
        return {};
    }
    return m_document->plainText() + QStringLiteral("\n\nCambridge Advanced Learner’s Dictionary, third edition. © Cambridge University Press 2008");
}
