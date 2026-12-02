#pragma once

#include <QColor>
#include <QFont>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

#include "dictionary.h"
#include "entrydocument.h"
#include "entryview.h"
#include "lookupthread.h"

/*
 * Opens entries in an EntryView inside a Flickable. Building and layout run
 * on the lookup thread: the first part (through the target and two screens
 * beyond) before the entry is shown, the rest right after. A newer open
 * supersedes an older one. Width, theme or text-size changes build the entry
 * again in the background and keep the reading position.
 */
class EntryController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(EntryView *view READ view WRITE setView NOTIFY viewChanged FINAL)
    Q_PROPERTY(QQuickItem *flickable READ flickable WRITE setFlickable NOTIFY flickableChanged FINAL)
    Q_PROPERTY(QString entryId READ entryId NOTIFY opened FINAL)
    Q_PROPERTY(QString title READ title NOTIFY opened FINAL)
    Q_PROPERTY(QString focusId READ focusId NOTIFY opened FINAL)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged FINAL)
    // The error is a dictionary that is not configured or cannot be reached;
    // the page offers the dictionary settings.
    Q_PROPERTY(bool sourceMissing READ sourceMissing NOTIFY errorMessageChanged FINAL)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged FINAL)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged FINAL)
    Q_PROPERTY(QStringList historyTitles READ historyTitles NOTIFY historyChanged FINAL)
    Q_PROPERTY(int historyIndex READ historyIndex NOTIFY historyChanged FINAL)
    // The search text the shell shows; recorded with each page in the history.
    Q_PROPERTY(QString query MEMBER m_query NOTIFY queryChanged FINAL)
    // Theme, from Kirigami.Theme in QML.
    Q_PROPERTY(QColor textColor MEMBER m_textColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QColor mutedColor MEMBER m_mutedColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QColor accentColor MEMBER m_accentColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QColor linkColor MEMBER m_linkColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QFont font MEMBER m_font NOTIFY styleChanged FINAL)
    Q_PROPERTY(qreal textScale MEMBER m_textScale NOTIFY styleChanged FINAL)
    // The results view of a discovery page (SMART, advanced search): it uses
    // its own lookup channels, and entry links are passed on as
    // entryRequested instead of opening here.
    Q_PROPERTY(bool discovery MEMBER m_discovery NOTIFY discoveryChanged FINAL)

public:
    explicit EntryController(QObject *parent = nullptr);
    ~EntryController() override;

    EntryView *view() const;
    void setView(EntryView *view);
    QQuickItem *flickable() const;
    void setFlickable(QQuickItem *flickable);
    QString entryId() const
    {
        return m_entryId;
    }
    QString title() const;
    QString focusId() const { return m_current.focus; }
    bool isLoading() const
    {
        return m_loading;
    }
    QString errorMessage() const
    {
        return m_error;
    }
    bool sourceMissing() const
    {
        return m_sourceMissing;
    }

    void setOptions(const cald::EntryOptions &options);
    const cald::EntryOptions &options() const
    {
        return m_options;
    }
    std::shared_ptr<const cald::EntryDocument> document() const
    {
        return m_document;
    }

    // Opens an entry of the active dictionary at `highlight` (or `focus`),
    // outlining `focus` and boxing `context`, as a search result does. A
    // non-negative `scrollY` restores a reading position instead. `terms`
    // (OED2 full-text results) are the query's words, highlighted in the text.
    Q_INVOKABLE void open(const QString &entryId, const QString &focus = {}, const QString &context = {}, const QString &highlight = {},
                          qreal scrollY = -1, const QStringList &terms = {});
    // Opens an entry of `dictionary` (a Dictionary::Kind), switching to it
    // first when it is not active (lists, notes and history of the other
    // dictionary). Returns false, without switching, when that dictionary
    // is not configured or not reachable.
    Q_INVOKABLE bool openIn(int dictionary, const QString &entryId, const QString &focus = {}, qreal scrollY = -1);
    // The current reading position (the Flickable's contentY).
    Q_INVOKABLE qreal scrollPosition() const;
    // Opens a word-building or verb-ending page.
    Q_INVOKABLE void openSupplement(const QString &collection, const QString &path);
    // Shows the expanded results of a SMART (collection 2) or advanced
    // (collection 1) search under `title`: each result's sense as in its
    // entry, the first 200 at once and more on request.
    Q_INVOKABLE void openResults(int collection, const QString &query, const QString &title);
    // Shows one meaning as the original's Picture Look Up did: its
    // advanced-search page under a heading linked to the entry.
    Q_INVOKABLE void openSense(const QString &entryId, const QString &senseId, const QString &label);
    // Empties the view (a cleared search).
    Q_INVOKABLE void clear();
    static constexpr int ResultsPage = 200;
    // Follows a link of the shown page: entry links and supplement pages open
    // here (remembering the way back), panel headers open or close in place,
    // and every other action is passed on as actionRequested.
    Q_INVOKABLE void activateLink(const QString &href);
    bool canGoBack() const
    {
        return m_position > 0;
    }
    bool canGoForward() const
    {
        return m_position + 1 < int(m_history.size());
    }
    QStringList historyTitles() const;
    int historyIndex() const
    {
        return m_position;
    }
    // Back, Forward and the history menu: the page, its reading position and
    // the search text it was opened from are restored. The history keeps the
    // last 20 pages.
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void goTo(int index);
    Q_INVOKABLE void clearHistory();
    static constexpr int HistorySize = 20;
    QVariantMap historyState() const;
    // What a dictionary (Dictionary::Kind) shows: entryId, focus, scroll and
    // query; the active one's current page, the other's when it was left.
    // An empty map when it showed nothing.
    QVariantMap reading(int dictionary) const;
    // Sets what the inactive dictionary shows when the user switches to it
    // (a saved session).
    void setReading(int dictionary, const QVariantMap &reading);
    void restoreHistoryState(const QVariantMap &state);
    // The whole page as text, with the dictionary's attribution.
    Q_INVOKABLE QString pageText() const;
    // Builds an entry ahead of time (the headword the word list shows while
    // typing), after a short pause, so opening it shows a ready document.
    Q_INVOKABLE void prefetch(const QString &entryId);
    // Prefetches what looking up `text` would open: its first search result,
    // or the headword with that exact label.
    Q_INVOKABLE void prefetchLookup(const QString &text);
    // Entries held ready, most recent first: at most CacheSize, and beyond the
    // most recent one at most CacheCharacters of text, since a laid-out
    // document costs about 140 bytes per character. The largest CALD3 entries
    // hold 20,000 to 40,000 characters, the largest OED2 entries a few
    // hundred thousand.
    QStringList cachedEntries() const;
    static constexpr int CacheSize = 8;
    static constexpr qsizetype CacheCharacters = 200000;

Q_SIGNALS:
    void viewChanged();
    void flickableChanged();
    void opened();
    void loadingChanged();
    void errorMessageChanged();
    void styleChanged();
    void historyChanged();
    void queryChanged();
    // Back, Forward or the history menu restored a page opened from `query`.
    void restored(const QString &query);
    // A new page was shown by navigation (search result, link, history),
    // not by a relayout or by opening a panel in place. Autoplay follows it.
    void navigated();
    // The microphone icon: practise `word` against its UK and US recordings.
    void practiceRequested(const QString &word, const QString &ukPath, const QString &usPath);
    // A SMART category link: the category and the panel's other categories.
    void categoryRequested(const QString &code, const QStringList &also);
    // An entry link in a discovery view.
    void entryRequested(const QString &entryId, const QString &focus);
    // A picture link or thumbnail: the picture dictionary's table-of-contents
    // row and the area to outline.
    void pictureRequested(int row, const QString &area);
    // A study page link: the original group (0 or 1) and row.
    void studyRequested(int group, int row);
    void discoveryChanged();
    // An action for the window: play, note, record, lookup, picture, study,
    // category, help, external (the link, already validated).
    void actionRequested(const QString &href);

private:
    struct Request {
        Dictionary::Kind kind = Dictionary::Kind::Cald3;
        // The personal-data corpus row of a page restored from saved
        // history, kept when its dictionary is not open (0: by kind).
        qint64 corpus = 0;
        // The identity of the source the page was opened from (empty: not
        // known yet). A page of a source that was since replaced or removed
        // does not open from the history.
        QByteArray source;
        QString entryId;
        QString focus;
        QString context;
        QString highlight;
        qreal scrollY = -1;
        // A relayout keeps the paragraph at the viewport top in place.
        int keepParagraph = -1;
        qreal keepOffset = 0;
        // Set when the page was a first part (from a sense on): keepParagraph
        // counts from this anchor, since the rebuilt page is the whole entry.
        QString keepAnchor;
        // A supplement page instead of an entry.
        QString collection;
        QString path;
        // Or the expanded results of a discovery search.
        QString resultsQuery;
        int resultsCollection = -1;
        int resultsLimit = ResultsPage;
        QString resultsTitle;
        // Or one meaning (Picture Look Up).
        QString senseId;
        // The cache key of the style and options the document is built with.
        QString key;
        // History: the search text and the page title.
        QString query;
        QString title;
        // OED2 full-text results: the words to highlight.
        QStringList terms;
    };
    // What a dictionary showed when the user switched away from it.
    struct Reading {
        Request request;
        qreal scrollY = 0;
        QString query;
        bool valid = false;
    };
    void dictionarySwitched();
    // Keeps what the active dictionary shows, for a switch back to it.
    void rememberReading();
    // A source was replaced or removed: drops what belongs to it.
    void sourceReopened(Dictionary::Kind kind);
    // Whether a history page can open now; reports why not when `report`.
    bool canOpen(const Request &request, bool report);
    void showRest(const Request &request, std::shared_ptr<cald::EntryDocument> document);
    void record(const Request &request);
    void restore(int position);
    QString cacheKey(const Request &request) const;
    std::shared_ptr<cald::EntryDocument> cached(const QString &key);
    void store(const QString &key, std::shared_ptr<cald::EntryDocument> document);
    void start(const Request &request);
    void shown(const Request &request, std::shared_ptr<cald::EntryDocument> document);
    // The paragraph of `document` a relayout keeps in place, or -1.
    static int keptParagraph(const Request &request, const cald::EntryDocument &document);
    void relayout();
    void applySettings();
    void setLoading(bool loading);
    void setError(const QString &message);
    cald::EntryStyle style() const;

    QPointer<EntryView> m_view;
    QPointer<QQuickItem> m_flickable;
    QString m_entryId;
    Request m_current;
    Request m_pending; // the latest request started, until it is shown
    std::shared_ptr<cald::EntryDocument> m_document;
    cald::EntryOptions m_options;
    bool m_loading = false;
    QString m_error;
    QColor m_textColor = Qt::black;
    QColor m_mutedColor = QColor(0x55, 0x55, 0x55);
    QColor m_accentColor = QColor(0xac, 0x6b, 0x24);
    QColor m_linkColor = QColor(0x00, 0x6d, 0x62);
    QFont m_font;
    qreal m_textScale = 1.0;
    qreal m_laidOutWidth = 0;
    QTimer m_relayout;
    std::vector<Request> m_history;
    int m_position = -1;
    QString m_query;
    // Fully laid-out documents for the current style, options and width.
    std::vector<std::pair<QString, std::shared_ptr<cald::EntryDocument>>> m_cache;
    QTimer m_prefetch;
    QString m_prefetchEntry;
    QString m_prefetchText; // resolved to an entry on the lookup thread
    bool m_discovery = false;
    Reading m_readings[2];   // per Dictionary::Kind
    bool m_switching = false; // this controller is switching the dictionary
    bool m_sourceMissing = false;
    // Reports that `kind`'s source is not configured or cannot be reached.
    void reportMissingSource(Dictionary::Kind kind);
    cald::RequestChannel m_entryChannel;
    cald::RequestChannel m_restChannel;
    cald::RequestChannel m_prefetchChannel;
};
