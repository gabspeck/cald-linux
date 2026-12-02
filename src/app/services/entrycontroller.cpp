#include "entrycontroller.h"

#include "audioplayer.h"

#include <QGuiApplication>
#include <QQuickItem>
#include <cmath>

#include "cald3settings.h"
#include "corpus.h"
#include "dictionarybackend.h"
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
            request.kind = dictionary->activeKind();
            request.entryId = m_prefetchEntry;
            if (cached(cacheKey(request))) {
                return;
            }
        }
        const std::shared_ptr<const cald::DictionaryBackend> backend = dictionary->backend();
        const cald::EntryStyle style = this->style();
        const cald::EntryOptions options = m_options;
        const QString givenEntry = m_prefetchEntry;
        const QString text = m_prefetchText;
        Request settings;
        settings.kind = dictionary->activeKind();
        const QString settingsKey = cacheKey(settings);
        QPointer<EntryController> self(this);
        // Speculative: it gives way to any lookup or open submitted meanwhile.
        dictionary->lookup().submitBackground(m_prefetchChannel, [backend, givenEntry, text, style, options](const cald::LookupThread::Cancelled &cancelled) {
            QString entryId = givenEntry;
            const auto &index = backend->index();
            if (!text.isEmpty()) {
                // What Enter would open: the first result, else the exact headword.
                std::vector<cald::SearchResult> results;
                try {
                    results = cald::QueryEngine(*index).search(text, backend->lookupCollection(), 1, cancelled);
                } catch (const cald::QueryError &) {
                }
                if (results.empty()) {
                    results = backend->lexicon()->headwordResults(text);
                }
                if (results.empty()) {
                    return std::any();
                }
                entryId = index->string(index->entries()[results.front().entry].id);
            }
            cald::EntryOptions stoppable = options;
            stoppable.cancelled = cancelled;
            std::shared_ptr<cald::EntryDocument> document = backend->buildEntry(entryId, {}, style, stoppable);
            // Laid out a few screens at a time, so a lookup arriving meanwhile
            // waits for one step at most.
            while (!cancelled() && document->laidOut < int(document->paragraphs.size())) {
                cald::layoutParagraphs(*document, document->laidOutHeight() + 3000);
            }
            if (cancelled()) {
                return std::any();
            }
            return std::any(document);
        }, [self, settings, settingsKey](std::any result, std::exception_ptr error) {
            if (!self || error || !result.has_value()) {
                return;
            }
            auto document = std::any_cast<std::shared_ptr<cald::EntryDocument>>(result);
            // Stored only if the style and options are still the ones it was built for.
            if (self->cacheKey(settings) == settingsKey) {
                Request request = settings;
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
        connect(dictionary, &Dictionary::activeChanged, this, &EntryController::dictionarySwitched);
        connect(dictionary, &Dictionary::sourceReopened, this, &EntryController::sourceReopened);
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
    if (m_error != message || m_sourceMissing) {
        m_error = message;
        m_sourceMissing = false;
        Q_EMIT errorMessageChanged();
    }
}

void EntryController::reportMissingSource(Dictionary::Kind kind)
{
    Dictionary *dictionary = Dictionary::instance();
    const QString path = !dictionary ? QString() : kind == Dictionary::Kind::Oed2 ? dictionary->oedSource() : dictionary->corpusRoot();
    const QString name = kind == Dictionary::Kind::Oed2 ? QStringLiteral("OED2") : QStringLiteral("CALD3");
    setError(path.isEmpty() ? QStringLiteral("This item was saved from %1, which is not configured. Add it in the dictionary settings.").arg(name)
                            : QStringLiteral("The %1 source %2 cannot be reached. Check that it is mounted, or choose it again in the dictionary settings.")
                                  .arg(name, path));
    m_sourceMissing = true;
    Q_EMIT errorMessageChanged();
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

void EntryController::open(const QString &entryId, const QString &focus, const QString &context, const QString &highlight, qreal scrollY,
                           const QStringList &terms)
{
    Request request;
    if (Dictionary *dictionary = Dictionary::instance()) {
        request.kind = dictionary->activeKind();
    }
    request.terms = terms;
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
    QStringList parts{QString::number(int(request.kind)), request.terms.join(u' '), request.entryId, request.collection, request.path, request.resultsQuery, request.senseId, QString::number(request.resultsCollection),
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
    // One document per entry: the same entry laid out for another width (a
    // long entry is laid out again once the scroll bar appears) or with other
    // options is dropped.
    std::erase_if(m_cache, [&](const auto &item) {
        return item.first == key || (!document->entryId.isEmpty() && item.second->entryId == document->entryId);
    });
    m_cache.insert(m_cache.begin(), {key, std::move(document)});
    if (m_cache.size() > size_t(CacheSize)) {
        m_cache.pop_back();
    }
    qsizetype characters = 0;
    for (auto it = m_cache.begin() + 1; it != m_cache.end(); ++it) {
        for (const auto &paragraph : it->second->paragraphs) {
            characters += paragraph.text.size();
        }
        if (characters > CacheCharacters) {
            m_cache.erase(it, m_cache.end());
            break;
        }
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
    Dictionary *dictionary = Dictionary::instance();
    // The source it is built from: a result arriving after that source was
    // replaced is not continued (shown()).
    if (request.source.isEmpty() && dictionary) {
        if (const auto backend = dictionary->backend(request.kind)) {
            request.source = backend->identity();
        }
    }
    m_pending = request;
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
    const std::shared_ptr<const cald::DictionaryBackend> backend = dictionary ? dictionary->backend(request.kind) : nullptr;
    if (!backend) {
        setError(QStringLiteral("No dictionary is open"));
        return;
    }
    setLoading(true);
    const cald::EntryStyle style = this->style();
    cald::EntryOptions options = m_options;
    options.highlightTerms = request.terms;
    const qreal screen = m_flickable && m_flickable->height() > 0 ? m_flickable->height() : 800;
    // The lookup job keeps its dictionary alive even if another one is opened meanwhile.
    QPointer<EntryController> self(this);
    dictionary->lookup().submit(m_entryChannel, [backend, request, style, options, screen](const cald::LookupThread::Cancelled &cancelled) {
        std::shared_ptr<cald::EntryDocument> document;
        const std::shared_ptr<const cald::Corpus> corpus = backend->corpus();
        const std::shared_ptr<const cald::SearchIndex> index = backend->index();
        if (!corpus && !(request.senseId.isEmpty() && request.resultsCollection < 0 && request.collection.isEmpty())) {
            throw cald::CorpusError(QStringLiteral("This page belongs to CALD3"));
        }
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
            // A long OED2 entry opened at a sense: that part first (document->partial).
            document = backend->buildEntry(request.entryId, request.highlight, style, options, request.scrollY < 0 && request.keepParagraph < 0);
        } else {
            document = cald::buildHtmlDocument(*corpus, *index, request.collection, request.path, style);
        }
        // Lay out what the first screens need: through the target, two screens on.
        const int kept = keptParagraph(request, *document);
        const int target = kept >= 0 ? kept : document->paragraphOf(request.highlight);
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

int EntryController::keptParagraph(const Request &request, const cald::EntryDocument &document)
{
    if (request.keepParagraph < 0 || request.keepAnchor.isEmpty()) {
        return request.keepParagraph;
    }
    const int base = document.paragraphOf(request.keepAnchor);
    return base >= 0 ? base + request.keepParagraph : -1;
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
    // A relayout of the page shown (a width or style change, such as when the
    // lists page closes) keeps the message of a navigation that failed.
    if (request.keepParagraph < 0) {
        setError({});
    }
    if (m_view) {
        m_view->setDocument(document);
        m_view->setHighlights(request.focus, request.context);
    }
    // Where to read from: the kept paragraph, a saved position, or the target.
    qreal y = 0;
    const int kept = keptParagraph(request, *document);
    if (kept >= 0 && kept < int(document->paragraphs.size())) {
        cald::layoutThrough(*document, kept, 0);
    }
    if (kept >= 0 && kept < document->laidOut) {
        y = document->paragraphs[size_t(kept)].y + request.keepOffset;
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
    if (document->partial) {
        // Only the part from the target on was built: build the whole entry
        // and put it in place, keeping what is on screen where it is.
        Dictionary *dictionary = Dictionary::instance();
        const auto backend = dictionary ? dictionary->backend(request.kind) : nullptr;
        if (!backend || (!request.source.isEmpty() && backend->identity() != request.source)) {
            return; // its source went away: the first part stays as it is
        }
        const cald::EntryStyle style = this->style();
        cald::EntryOptions options = m_options;
        options.highlightTerms = request.terms;
        QPointer<EntryController> self(this);
        dictionary->lookup().submit(m_restChannel, [backend, request, style, options](const cald::LookupThread::Cancelled &cancelled) {
            std::shared_ptr<cald::EntryDocument> full = backend->buildEntry(request.entryId, request.highlight, style, options, false);
            if (!cancelled()) {
                cald::layoutParagraphs(*full, -1);
            }
            return std::any(full);
        }, [self, document, request](std::any result, std::exception_ptr error) {
            if (!self || error || self->m_document != document) {
                return;
            }
            self->showRest(request, std::any_cast<std::shared_ptr<cald::EntryDocument>>(result));
        });
    } else if (document->laidOut == int(document->paragraphs.size())) {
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

void EntryController::showRest(const Request &request, std::shared_ptr<cald::EntryDocument> full)
{
    // The paragraph at the top of the view, and where it is in the full entry.
    const qreal top = scrollPosition();
    int shown = 0;
    for (int i = 0; i < m_document->laidOut; ++i) {
        const auto &paragraph = m_document->paragraphs[size_t(i)];
        if (paragraph.y + paragraph.height > top) {
            shown = i;
            break;
        }
    }
    const int base = m_document->anchors.empty() ? -1 : full->paragraphOf(m_document->anchors.front().id);
    qreal y = top;
    if (base >= 0 && shown < m_document->laidOut && base + shown < full->laidOut) {
        y = full->paragraphs[size_t(base + shown)].y + (top - m_document->paragraphs[size_t(shown)].y);
    }
    m_document = full;
    m_laidOutWidth = full->width;
    if (m_view) {
        m_view->setDocument(full);
        m_view->setHighlights(request.focus, request.context);
    }
    if (m_flickable) {
        m_flickable->setProperty("contentHeight", full->laidOutHeight());
        m_flickable->setProperty("contentY", y);
    }
    store(request.key, full);
}

void EntryController::dictionarySwitched()
{
    Dictionary *dictionary = Dictionary::instance();
    if (!dictionary) {
        return;
    }
    dictionary->lookup().cancel(m_entryChannel);
    dictionary->lookup().cancel(m_restChannel);
    dictionary->lookup().cancel(m_prefetchChannel);
    m_prefetch.stop();
    m_relayout.stop();
    if (m_switching) {
        return; // the navigation that switched shows its own page
    }
    const Dictionary::Kind kind = dictionary->activeKind();
    // Keep what the dictionary being left showed, and show what this one did.
    if (m_current.kind != kind) {
        rememberReading();
    }
    const Reading back = m_readings[int(kind)];
    if (back.valid && dictionary->backend(kind)) {
        m_query = back.query;
        Q_EMIT queryChanged();
        Q_EMIT restored(m_query);
        Request request = back.request;
        request.scrollY = back.scrollY;
        request.keepParagraph = -1;
        request.keepAnchor.clear();
        // The page shown again becomes the current page of the one history,
        // so Back from what opens next returns to it, not to an earlier page
        // of this dictionary.
        const bool alreadyCurrent = m_position >= 0 && m_position < int(m_history.size())
            && m_history[size_t(m_position)].kind == request.kind && m_history[size_t(m_position)].entryId == request.entryId
            && m_history[size_t(m_position)].collection == request.collection && m_history[size_t(m_position)].path == request.path;
        if (!alreadyCurrent) {
            record(request);
        }
        start(request);
        return;
    }
    clear();
    m_query.clear();
    Q_EMIT queryChanged();
    Q_EMIT restored(m_query); // the search field shows this dictionary's (empty) search
}

void EntryController::rememberReading()
{
    if (!m_document) {
        return;
    }
    Reading &left = m_readings[int(m_current.kind)];
    left.request = m_current;
    left.scrollY = scrollPosition();
    left.query = m_query;
    left.valid = true;
}

void EntryController::sourceReopened(Dictionary::Kind kind)
{
    Dictionary *dictionary = Dictionary::instance();
    // Work for the source that went away is dropped: its result would show a
    // page of it, and building the rest needs its backend.
    if (dictionary) {
        if (m_loading && m_pending.kind == kind) {
            dictionary->lookup().cancel(m_entryChannel);
            setLoading(false);
        }
        if (m_current.kind == kind) {
            dictionary->lookup().cancel(m_restChannel);
        }
        dictionary->lookup().cancel(m_prefetchChannel);
    }
    m_prefetch.stop();
    // Its documents and saved reading are of no use; the other dictionary's
    // stay. The history keeps every page: one of the old source no longer
    // opens (canOpen()), and its saved row keeps its corpus.
    const QString prefix = QString::number(int(kind)) + QChar(0x1f);
    std::erase_if(m_cache, [&](const auto &item) { return item.first.startsWith(prefix); });
    m_readings[int(kind)] = {};
    if (m_document && m_current.kind == kind) {
        m_relayout.stop();
        m_document.reset();
        m_entryId.clear();
        m_current = {};
        m_options.expanded.clear();
        m_query.clear();
        if (m_view) {
            m_view->setDocument(nullptr);
        }
        setError({});
        Q_EMIT queryChanged();
        Q_EMIT opened();
    }
}

bool EntryController::canOpen(const Request &request, bool report)
{
    Dictionary *dictionary = Dictionary::instance();
    if (!dictionary) {
        return false;
    }
    const auto backend = dictionary->backend(request.kind);
    if (!backend || (dictionary->activeKind() != request.kind && !dictionary->reachable(request.kind))) {
        if (report) {
            reportMissingSource(request.kind);
        }
        return false;
    }
    if (!request.source.isEmpty() && backend->identity() != request.source) {
        if (report) {
            const QString name = request.kind == Dictionary::Kind::Oed2 ? QStringLiteral("OED2") : QStringLiteral("CALD3");
            setError(QStringLiteral("This page was opened from another %1 source, which is no longer configured.").arg(name));
            m_sourceMissing = false;
            Q_EMIT errorMessageChanged();
        }
        return false;
    }
    return true;
}

bool EntryController::openIn(int dictionaryKind, const QString &entryId, const QString &focus, qreal scrollY)
{
    Dictionary *dictionary = Dictionary::instance();
    const auto kind = Dictionary::Kind(dictionaryKind);
    if (!dictionary || !dictionary->backend(kind) || !dictionary->reachable(kind)) {
        reportMissingSource(kind);
        return false;
    }
    if (dictionary->activeKind() != kind) {
        rememberReading();
        m_switching = true;
        dictionary->switchTo(kind);
        m_switching = false;
    }
    open(entryId, focus, focus, focus, scrollY);
    return true;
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
    entry.keepAnchor.clear();
    if (entry.source.isEmpty()) {
        if (Dictionary *dictionary = Dictionary::instance()) {
            if (const auto backend = dictionary->backend(entry.kind)) {
                entry.source = backend->identity();
            }
        }
    }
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
    const Request request = m_history[size_t(position)];
    // A page that cannot open leaves the history position and the page shown
    // as they are.
    if (!canOpen(request, true)) {
        return;
    }
    if (m_position >= 0 && m_position < int(m_history.size()) && m_document) {
        m_history[size_t(m_position)].scrollY = scrollPosition();
    }
    m_position = position;
    Q_EMIT historyChanged();
    // A page of the other dictionary switches to it first, keeping what this
    // one shows for a switch back.
    Dictionary *dictionary = Dictionary::instance();
    if (dictionary && dictionary->activeKind() != request.kind) {
        rememberReading();
        m_switching = true;
        dictionary->switchTo(request.kind);
        m_switching = false;
    }
    m_query = request.query;
    Q_EMIT queryChanged();
    Q_EMIT restored(request.query);
    start(request);
}

QStringList EntryController::historyTitles() const
{
    // With both dictionaries configured, each page names its dictionary.
    Dictionary *dictionary = Dictionary::instance();
    const bool both = dictionary && dictionary->canSwitch();
    QStringList titles;
    for (const Request &request : m_history) {
        const QString title = request.title.isEmpty() ? request.entryId : request.title;
        titles.append(both ? QStringLiteral("%1 · %2").arg(title, request.kind == Dictionary::Kind::Oed2 ? QStringLiteral("OED2") : QStringLiteral("CALD3"))
                           : title);
    }
    return titles;
}

QVariantMap EntryController::reading(int dictionary) const
{
    if (dictionary < 0 || dictionary > 1) {
        return {};
    }
    if (m_document && int(m_current.kind) == dictionary && m_current.collection.isEmpty() && m_current.resultsCollection < 0
        && m_current.senseId.isEmpty()) {
        return {{QStringLiteral("entryId"), m_current.entryId}, {QStringLiteral("focus"), m_current.focus},
                {QStringLiteral("scroll"), scrollPosition()}, {QStringLiteral("query"), m_query}};
    }
    const Reading &saved = m_readings[dictionary];
    if (!saved.valid || int(m_current.kind) == dictionary) {
        return {};
    }
    return {{QStringLiteral("entryId"), saved.request.entryId}, {QStringLiteral("focus"), saved.request.focus},
            {QStringLiteral("scroll"), saved.scrollY}, {QStringLiteral("query"), saved.query}};
}

void EntryController::setReading(int dictionary, const QVariantMap &reading)
{
    Dictionary *instance = Dictionary::instance();
    if (dictionary < 0 || dictionary > 1 || !instance || int(instance->activeKind()) == dictionary) {
        return;
    }
    const QString entryId = reading.value(QStringLiteral("entryId")).toString();
    const auto backend = instance->backend(Dictionary::Kind(dictionary));
    if (entryId.isEmpty() || (backend && !backend->hasEntry(entryId))) {
        return;
    }
    Reading &saved = m_readings[dictionary];
    saved.request = {};
    saved.request.kind = Dictionary::Kind(dictionary);
    saved.request.entryId = entryId;
    saved.request.focus = saved.request.context = saved.request.highlight = reading.value(QStringLiteral("focus")).toString();
    saved.request.query = reading.value(QStringLiteral("query")).toString();
    saved.scrollY = qMax<qreal>(0, reading.value(QStringLiteral("scroll")).toReal());
    saved.query = saved.request.query;
    saved.valid = true;
}

QVariantMap EntryController::historyState() const
{
    QVariantList entries;
    for (int i = 0; i < int(m_history.size()); ++i) {
        const Request &entry = m_history[size_t(i)];
        const qreal scroll = i == m_position && entry.entryId == m_current.entryId ? scrollPosition() : qMax<qreal>(0, entry.scrollY);
        entries.append(QVariantMap{{QStringLiteral("entryId"), entry.entryId}, {QStringLiteral("senseId"), entry.focus},
                                   {QStringLiteral("query"), entry.query}, {QStringLiteral("scroll"), scroll},
                                   {QStringLiteral("title"), entry.title}, {QStringLiteral("dictionary"), int(entry.kind)},
                                   {QStringLiteral("corpusId"), entry.corpus}, {QStringLiteral("identity"), entry.source}});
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
    // The saved position, counted among the pages kept.
    int position = state.value(QStringLiteral("position"), -1).toInt();
    if (position < 0 || position >= int(entries.size())) {
        return;
    }
    for (int i = 0; i < int(entries.size()); ++i) {
        const QVariant &value = entries.at(i);
        const auto row = value.toMap();
        Request request;
        request.kind = Dictionary::Kind(row.value(QStringLiteral("dictionary"), int(dictionary->activeKind())).toInt());
        request.corpus = row.value(QStringLiteral("corpusId")).toLongLong();
        request.source = row.value(QStringLiteral("identity")).toByteArray();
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
        // Pages of a dictionary that is not open stay in the history; those
        // of an open one must still exist there.
        const auto backend = dictionary->backend(request.kind);
        if (request.kind == Dictionary::Kind::Cald3 && (request.entryId.startsWith(u"extra/wordbuild/") || request.entryId.startsWith(u"extra/vending/"))) {
            request.collection = request.entryId.section(u'/', 0, 1);
            request.path = request.entryId.section(u'/', 2);
        } else if (backend && (request.source.isEmpty() || backend->identity() == request.source) && !backend->hasEntry(request.entryId)) {
            // A page that no longer exists is left out; the rest stay.
            if (i <= position && position > 0) {
                --position;
            }
            continue;
        }
        history.push_back(request);
    }
    if (history.empty()) {
        return;
    }
    position = qBound(0, position, int(history.size()) - 1);
    m_history = std::move(history);
    m_position = -1;
    // The saved page of a dictionary that is not open (or not ready yet) stays
    // the current page without being shown or reported, so the history from
    // it on is kept when the next page opens.
    if (!canOpen(m_history[size_t(position)], false)) {
        m_position = position;
        Q_EMIT historyChanged();
        return;
    }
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
    request.kind = Dictionary::Kind::Cald3;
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
    request.kind = Dictionary::Kind::Cald3;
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
    request.kind = Dictionary::Kind::Cald3;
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
        } else if (link.oed != (m_current.kind == Dictionary::Kind::Oed2)) {
            openIn(int(link.oed ? Dictionary::Kind::Oed2 : Dictionary::Kind::Cald3), link.target, link.fragment);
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
                request.keepAnchor.clear();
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
    // Keep the paragraph at the top of the viewport where it is. A first part
    // starts at its sense, and the page built again is the whole entry.
    Request request = m_current;
    request.keepAnchor = m_document->partial && !m_document->anchors.empty() ? m_document->anchors.front().id : QString();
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
    if (m_current.kind == Dictionary::Kind::Oed2) {
        return m_document->plainText() + QStringLiteral("\n\nThe Oxford English Dictionary, second edition. © Oxford University Press 1989");
    }
    return m_document->plainText() + QStringLiteral("\n\nCambridge Advanced Learner’s Dictionary, third edition. © Cambridge University Press 2008");
}
