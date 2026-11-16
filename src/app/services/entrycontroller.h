#pragma once

#include <QColor>
#include <QFont>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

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

    void setOptions(const cald::EntryOptions &options);
    const cald::EntryOptions &options() const
    {
        return m_options;
    }
    std::shared_ptr<const cald::EntryDocument> document() const
    {
        return m_document;
    }

    // Opens an entry at `highlight` (or `focus`), outlining `focus` and boxing
    // `context`, as a search result does. A non-negative `scrollY` restores a
    // reading position instead.
    Q_INVOKABLE void open(const QString &entryId, const QString &focus = {}, const QString &context = {}, const QString &highlight = {},
                          qreal scrollY = -1);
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
    void restoreHistoryState(const QVariantMap &state);
    // The whole page as text, with the dictionary's attribution.
    Q_INVOKABLE QString pageText() const;
    // Builds an entry ahead of time (the headword the word list shows while
    // typing), after a short pause, so opening it shows a ready document.
    Q_INVOKABLE void prefetch(const QString &entryId);
    // Prefetches what looking up `text` would open: its first search result,
    // or the headword with that exact label.
    Q_INVOKABLE void prefetchLookup(const QString &text);
    // Entries held ready, most recent first (at most CacheSize).
    QStringList cachedEntries() const;
    static constexpr int CacheSize = 8;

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
        QString entryId;
        QString focus;
        QString context;
        QString highlight;
        qreal scrollY = -1;
        // A relayout keeps the paragraph at the viewport top in place.
        int keepParagraph = -1;
        qreal keepOffset = 0;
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
    };
    void record(const Request &request);
    void restore(int position);
    QString cacheKey(const Request &request) const;
    std::shared_ptr<cald::EntryDocument> cached(const QString &key);
    void store(const QString &key, std::shared_ptr<cald::EntryDocument> document);
    void start(const Request &request);
    void shown(const Request &request, std::shared_ptr<cald::EntryDocument> document);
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
    cald::RequestChannel m_entryChannel;
    cald::RequestChannel m_restChannel;
    cald::RequestChannel m_prefetchChannel;
};
