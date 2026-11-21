#include <QAccessible>
#include <QClipboard>
#include <QQmlComponent>
#include <QRegularExpression>
#include <QTextLayout>
#include <QUrl>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>
#include <QTemporaryDir>
#include <QtQml/QQmlExtensionPlugin>

#include "dictionary.h"
#include "entrycontroller.h"
#include "entrylinks.h"
#include "entryview.h"
#include "lookupthread.h"

Q_IMPORT_QML_PLUGIN(io_gabriels_cald3_servicesPlugin)

namespace {

const QString Run = QStringLiteral("000645710");

}

// The entry page's controller against the full corpus.
class EntryControllerTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Dictionary> m_dictionary;
    QQmlEngine m_engine;
    std::unique_ptr<QObject> m_root;
    QQuickWindow *m_window = nullptr;
    EntryView *m_view = nullptr;
    EntryController *m_controller = nullptr;
    QQuickItem *m_flickable = nullptr;

    bool openAndWait(const QString &id, const QString &focus = {}, const QString &context = {}, const QString &highlight = {}, qreal scroll = -1)
    {
        QSignalSpy opened(m_controller, &EntryController::opened);
        m_controller->open(id, focus, context, highlight, scroll);
        // A cached entry opens synchronously.
        return opened.count() > 0 || opened.wait(10000);
    }

    // Waits for the next `opened` unless it already arrived.
    static bool openedAfter(QSignalSpy &spy, qsizetype before)
    {
        return spy.count() > before || spy.wait(5000);
    }

    qreal contentY() const
    {
        return m_flickable->property("contentY").toReal();
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX to run entry page tests");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY2(m_dictionary->openCorpusWithIndex(corpus, index), qPrintable(m_dictionary->errorMessage()));
        QQmlComponent component(&m_engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls
            import io.gabriels.cald3.services
            Window {
                width: 900; height: 600; visible: true; color: "white"
                TextField {
                    id: search
                    objectName: "search"
                    width: parent.width; height: 40
                    focus: true
                }
                // F6 moves between the search field and the entry, as in the application.
                Shortcut {
                    sequence: "F6"
                    onActivated: view.activeFocus ? search.forceActiveFocus() : view.forceActiveFocus()
                }
                Flickable {
                    id: flick
                    objectName: "flickable"
                    anchors.fill: parent
                    anchors.topMargin: 40
                    clip: true
                    contentWidth: width
                    EntryView {
                        id: view
                        objectName: "view"
                        width: flick.width
                        height: implicitHeight
                        viewportTop: flick.contentY
                        viewportHeight: flick.height
                    }
                }
                EntryController {
                    objectName: "controller"
                    view: view
                    flickable: flick
                }
            })", QUrl());
        m_root.reset(component.create());
        QVERIFY2(m_root, qPrintable(component.errorString()));
        m_window = qobject_cast<QQuickWindow *>(m_root.get());
        m_view = m_root->findChild<EntryView *>(QStringLiteral("view"));
        m_flickable = m_root->findChild<QQuickItem *>(QStringLiteral("flickable"));
        m_controller = m_root->findChild<EntryController *>(QStringLiteral("controller"));
        QVERIFY(m_view && m_flickable && m_controller);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    // A result for a late sense opens there, boxed and outlined, and the rest
    // of the entry is laid out afterwards.
    void opensAtTheMatchingSense()
    {
        QVERIFY(openAndWait(Run));
        const auto document = m_controller->document();
        QVERIFY(document);
        // A sense well down the entry.
        QString late;
        for (const auto &anchor : document->anchors) {
            if (anchor.tag == u"sense" && anchor.paragraph > int(document->paragraphs.size()) * 2 / 3) {
                late = anchor.id;
                break;
            }
        }
        QVERIFY(!late.isEmpty());
        QVERIFY(openAndWait(Run, late, QString(), late));
        const QRectF target = m_view->elementRect(late);
        QVERIFY(!target.isNull());
        QVERIFY2(contentY() > 1000, qPrintable(QString::number(contentY())));
        QVERIFY(target.top() >= contentY() && target.top() < contentY() + m_flickable->height());
        QCOMPARE(m_view->entryId(), Run);
        QTRY_COMPARE(m_controller->document()->laidOut, int(m_controller->document()->paragraphs.size()));
    }

    void restoresAScrollOffset()
    {
        QVERIFY(openAndWait(Run, {}, {}, {}, 3000));
        QCOMPARE(contentY(), 3000.0);
    }

    // A color-scheme change builds the entry again with the new colors and
    // keeps the reading position.
    void switchesColorsLive()
    {
        QVERIFY(openAndWait(Run, {}, {}, {}, 2500));
        const QColor before = m_controller->document()->paragraphs.front().formats.front().format.foreground().color();
        QSignalSpy opened(m_controller, &EntryController::opened);
        m_controller->setProperty("textColor", QColor(Qt::red));
        QVERIFY(opened.wait(5000));
        const QColor after = m_controller->document()->paragraphs.front().formats.front().format.foreground().color();
        QVERIFY(before != after);
        QCOMPARE(after, QColor(Qt::red));
        QVERIFY2(std::abs(contentY() - 2500) < 1, qPrintable(QString::number(contentY())));
        QCOMPARE(m_view->entryId(), Run);
    }

    // A narrower window lays the entry out again around the same paragraph.
    void keepsThePositionOnResize()
    {
        QVERIFY(openAndWait(Run, {}, {}, {}, 4000));
        const auto before = m_controller->document();
        int paragraph = -1;
        for (int i = 0; i < before->laidOut; ++i) {
            if (before->paragraphs[size_t(i)].y + before->paragraphs[size_t(i)].height > 4000) {
                paragraph = i;
                break;
            }
        }
        QVERIFY(paragraph >= 0);
        QSignalSpy opened(m_controller, &EntryController::opened);
        m_window->setWidth(500);
        QVERIFY(opened.wait(5000));
        const auto after = m_controller->document();
        QVERIFY(after != before);
        QCOMPARE(after->width, 500.0);
        const auto &kept = after->paragraphs[size_t(paragraph)];
        QVERIFY2(contentY() >= kept.y - 1 && contentY() < kept.y + kept.height, qPrintable(QString::number(contentY())));
    }

    // Window point of a text position in the entry.
    QPoint pointOf(int paragraph, int offset)
    {
        const auto &p = m_controller->document()->paragraphs[size_t(paragraph)];
        const QTextLine line = p.layout->lineForTextPosition(offset);
        const QPointF item(p.layout->position().x() + line.cursorToX(offset) + 1, p.layout->position().y() + line.y() + line.height() / 2);
        return m_view->mapToScene(item).toPoint();
    }

    // A text paragraph near the top of the viewport with at least `length` characters.
    int visibleParagraph(int length)
    {
        const auto document = m_controller->document();
        for (int i = 0; i < document->laidOut; ++i) {
            const auto &p = document->paragraphs[size_t(i)];
            if (p.layout && p.y > contentY() + 10 && p.y < contentY() + 300 && p.text.size() >= length) {
                return i;
            }
        }
        return -1;
    }

    void copiesOnlyTheSelection()
    {
        QVERIFY(openAndWait(Run, {}, {}, {}, 600));
        const int paragraph = visibleParagraph(30);
        QVERIFY(paragraph >= 0);
        const QString text = m_controller->document()->paragraphs[size_t(paragraph)].text;
        QTest::mousePress(m_window, Qt::LeftButton, {}, pointOf(paragraph, 5));
        QTest::mouseMove(m_window, pointOf(paragraph, 12));
        QTest::mouseMove(m_window, pointOf(paragraph, 20));
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, pointOf(paragraph, 20));
        QVERIFY(m_view->hasSelection());
        QGuiApplication::clipboard()->clear();
        QTest::keySequence(m_window, QKeySequence::Copy);
        const QString copied = QGuiApplication::clipboard()->text();
        QCOMPARE(copied, text.mid(5, 15).trimmed());
        QVERIFY(copied.size() < 20);
        // Across paragraphs: one line per paragraph, nothing outside the range.
        int next = paragraph + 1;
        const auto document = m_controller->document();
        while (next < document->laidOut && (!document->paragraphs[size_t(next)].layout || document->paragraphs[size_t(next)].text.trimmed().size() < 12)) {
            ++next;
        }
        QVERIFY(next < document->laidOut);
        QTest::mousePress(m_window, Qt::LeftButton, {}, pointOf(paragraph, 3));
        QTest::mouseMove(m_window, pointOf(next, 4));
        QTest::mouseMove(m_window, pointOf(next, 10));
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, pointOf(next, 10));
        QVERIFY(m_view->selectedText().contains(u'\n'));
        QVERIFY(!m_view->selectedText().contains(m_controller->document()->title + QStringLiteral(" ") + m_controller->document()->title));
    }

    void doubleClickLooksUpTheWord()
    {
        QVERIFY(openAndWait(Run, {}, {}, {}, 600));
        const int paragraph = visibleParagraph(30);
        const QString text = m_controller->document()->paragraphs[size_t(paragraph)].text;
        // The first word of at least four letters in the paragraph.
        static const QRegularExpression word(QStringLiteral("\\b([A-Za-z]{4,})\\b"));
        const QRegularExpressionMatch match = word.match(text);
        QVERIFY(match.hasMatch());
        QSignalSpy lookups(m_view, &EntryView::lookupRequested);
        QTest::mouseDClick(m_window, Qt::LeftButton, {}, pointOf(paragraph, int(match.capturedStart(1)) + 2));
        QCOMPARE(lookups.count(), 1);
        QCOMPARE(lookups.at(0).at(0).toString(), match.captured(1));
    }

    void keyboardLinksAndNoFocusTrap()
    {
        QVERIFY(openAndWait(Run));
        QQuickItem *search = m_root->findChild<QQuickItem *>(QStringLiteral("search"));
        search->forceActiveFocus();
        QVERIFY(search->hasActiveFocus());
        // F6 into the entry and out again.
        QTest::keyClick(m_window, Qt::Key_F6);
        QTRY_VERIFY(m_view->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_F6);
        QTRY_VERIFY(search->hasActiveFocus());
        // Tab moves through links; Enter activates the focused one.
        m_view->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(m_view->focusedLink() >= 0);
        const int first = m_view->focusedLink();
        QTest::keyClick(m_window, Qt::Key_Tab);
        QCOMPARE(m_view->focusedLink(), first + 1);
        QSignalSpy activated(m_view, &EntryView::linkActivated);
        QTest::keyClick(m_window, Qt::Key_Return);
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.at(0).at(0).toString(), m_controller->document()->links[size_t(first + 1)].href);
        // Shift+Tab before the first link leaves the view.
        QTest::keyClick(m_window, Qt::Key_Backtab);
        QCOMPARE(m_view->focusedLink(), first);
        QTest::keyClick(m_window, Qt::Key_Backtab);
        QTRY_VERIFY(!m_view->hasActiveFocus());
    }

    void contextMenuIsRequested()
    {
        QVERIFY(openAndWait(Run));
        QSignalSpy menu(m_view, &EntryView::contextMenuRequested);
        QTest::mouseClick(m_window, Qt::RightButton, {}, m_view->mapToScene(QPointF(100, contentY() + 100)).toPoint());
        QCOMPARE(menu.count(), 1);
    }

    // Screen readers get the entry text and its links through the
    // accessibility API, and can follow a link.
    void accessibility()
    {
        QVERIFY(openAndWait(Run));
        QAccessibleInterface *entry = QAccessible::queryAccessibleInterface(m_view);
        QVERIFY(entry);
        QCOMPARE(entry->role(), QAccessible::Document);
        QCOMPARE(entry->text(QAccessible::Name), QStringLiteral("run"));
        QVERIFY(entry->state().readOnly);
        QAccessibleTextInterface *text = entry->textInterface();
        QVERIFY(text);
        const QString all = text->text(0, text->characterCount());
        QVERIFY(all.contains(QStringLiteral("to move along, faster than walking")));
        QVERIFY(!all.contains(QChar(cald::EntryIconSlot)));
        QVERIFY(!all.contains(QChar(cald::EntryIconGap)));
        QVERIFY(entry->childCount() > 10);
        QAccessibleInterface *link = entry->child(0);
        QCOMPARE(link->role(), QAccessible::Link);
        QAccessibleHyperlinkInterface *hyperlink = link->hyperlinkInterface();
        QCOMPARE(hyperlink->anchorTarget(), m_controller->document()->links.front().href);
        QCOMPARE(text->text(hyperlink->startIndex(), hyperlink->endIndex()).trimmed(), link->text(QAccessible::Name));
        QSignalSpy activated(m_view, &EntryView::linkActivated);
        link->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        QCOMPARE(activated.count(), 1);
        // Selection through the text interface selects in the view.
        text->setSelection(0, 0, 3);
        QVERIFY(m_view->hasSelection());
        int start = -1;
        int end = -1;
        text->selection(0, &start, &end);
        QCOMPARE(start, 0);
        QCOMPARE(end, 3);
    }

    void panels_data()
    {
        QTest::addColumn<QString>("entry");
        QTest::addColumn<QString>("label");
        QTest::newRow("collocations") << QStringLiteral("000000900") << QStringLiteral("Collocations");
        QTest::newRow("learner errors") << QStringLiteral("000000058") << QStringLiteral("Common learner errors");
        QTest::newRow("extra examples") << QStringLiteral("000000058") << QStringLiteral("Extra examples");
        QTest::newRow("usage note") << QStringLiteral("000102572") << QStringLiteral("Usage note");
        QTest::newRow("SMART thesaurus") << QStringLiteral("000000000") << QStringLiteral("SMART thesaurus");
    }

    // A panel opens in place with its header where it was, its links work,
    // and it closes again.
    void panels()
    {
        QFETCH(QString, entry);
        QFETCH(QString, label);
        QVERIFY(openAndWait(entry));
        auto document = m_controller->document();
        const auto panel = std::find_if(document->supplements.begin(), document->supplements.end(), [&](const auto &s) { return s.label == label; });
        QVERIFY(panel != document->supplements.end());
        QVERIFY(!panel->expanded);
        const int header = panel->paragraph;
        const qreal screenY = document->paragraphs[size_t(header)].y - contentY();
        const size_t paragraphs = document->paragraphs.size();
        const QString href = std::find_if(document->links.begin(), document->links.end(), [&](const auto &l) { return l.paragraph == header; })->href;
        QSignalSpy opened(m_controller, &EntryController::opened);
        {
            const qsizetype before = opened.count();
            m_controller->activateLink(href);
            QVERIFY(openedAfter(opened, before));
        }
        document = m_controller->document();
        QVERIFY(document->paragraphs.size() > paragraphs);
        QVERIFY(std::any_of(document->supplements.begin(), document->supplements.end(), [&](const auto &s) { return s.label == label && s.expanded; }));
        QVERIFY2(std::abs(document->paragraphs[size_t(header)].y - contentY() - screenY) < 1, "the header stays in place");
        if (label == u"SMART thesaurus") {
            const auto category = std::find_if(document->links.begin(), document->links.end(), [](const auto &l) { return l.href.startsWith(u"cald:category/"); });
            QVERIFY(category != document->links.end());
            // The thesaurus opens at the category, with the panel's others as See also.
            QSignalSpy categories(m_controller, &EntryController::categoryRequested);
            m_view->activateLink(int(category - document->links.begin()));
            QCOMPARE(categories.count(), 1);
            const cald::EntryLink link = cald::parseEntryLink(category->href);
            QCOMPARE(categories.at(0).at(0).toString(), link.target);
            QCOMPARE(categories.at(0).at(1).toStringList(), link.args.value(QStringLiteral("also")).split(u',', Qt::SkipEmptyParts));
        }
        {
            const qsizetype before = opened.count();
            m_controller->activateLink(href); // close it again
            QVERIFY(openedAfter(opened, before));
        }
        QCOMPARE(m_controller->document()->paragraphs.size(), paragraphs);
    }

    void supplementPages_data()
    {
        QTest::addColumn<QString>("collection");
        QTest::addColumn<QStringList>("contains");
        QTest::newRow("word building") << QStringLiteral("extra/wordbuild") << QStringList{QStringLiteral("Nouns"), QStringLiteral("runner")};
        QTest::newRow("verb endings") << QStringLiteral("extra/vending") << QStringList{QStringLiteral("past simple"), QStringLiteral("ran")};
    }

    // Word building and verb endings open as pages; their entry links work
    // and Back returns to the entry at the same reading position.
    void supplementPages()
    {
        QFETCH(QString, collection);
        QFETCH(QStringList, contains);
        m_controller->clearHistory();
        QVERIFY(openAndWait(Run, {}, {}, {}, 300));
        const qreal reading = contentY();
        const auto entry = m_controller->document();
        const auto link = std::find_if(entry->links.begin(), entry->links.end(), [&](const auto &l) {
            return l.href.startsWith(QStringLiteral("cald:action/supplement?collection=") + QString::fromLatin1(QUrl::toPercentEncoding(collection)));
        });
        QVERIFY(link != entry->links.end());
        QSignalSpy opened(m_controller, &EntryController::opened);
        {
            const qsizetype before = opened.count();
            m_controller->activateLink(link->href);
            QVERIFY(openedAfter(opened, before));
        }
        const auto page = m_controller->document();
        QVERIFY(page->entryId.startsWith(collection));
        for (const QString &text : contains) {
            QVERIFY2(page->plainText().contains(text), qPrintable(page->plainText()));
        }
        QVERIFY(m_controller->canGoBack());
        if (collection == u"extra/wordbuild") {
            // "runner" links to its entry.
            const auto runner = std::find_if(page->links.begin(), page->links.end(), [&](const auto &l) {
                return page->paragraphs[size_t(l.paragraph)].text.mid(l.start, l.end - l.start) == u"runner";
            });
            QVERIFY(runner != page->links.end());
            QVERIFY(runner->href.startsWith(u"cald:entry/"));
            {
                const qsizetype before = opened.count();
                m_controller->activateLink(runner->href);
                QVERIFY(openedAfter(opened, before));
            }
            QCOMPARE(m_controller->document()->title, QStringLiteral("runner"));
            {
                const qsizetype before = opened.count();
                m_controller->back();
                QVERIFY(openedAfter(opened, before));
            }
            QVERIFY(m_controller->document()->entryId.startsWith(collection));
        }
        {
            const qsizetype before = opened.count();
            m_controller->back();
            QVERIFY(openedAfter(opened, before));
        }
        QCOMPARE(m_controller->entryId(), Run);
        QCOMPARE(contentY(), reading);
        QVERIFY(!m_controller->canGoBack());
    }

    // Waits until the shown entry is completely laid out (and so cached).
    void waitComplete()
    {
        QTRY_VERIFY(m_controller->document() && m_controller->document()->laidOut == int(m_controller->document()->paragraphs.size()));
    }

    void cachesRecentEntries()
    {
        const QStringList ids{QStringLiteral("000000900"), QStringLiteral("000000058"), QStringLiteral("000102572"), QStringLiteral("000000000"),
                              QStringLiteral("000311998"), QStringLiteral("000140895"), QStringLiteral("000598707"), QStringLiteral("000319186"),
                              QStringLiteral("000763064"), Run};
        for (const QString &id : ids) {
            QVERIFY(openAndWait(id));
            waitComplete();
        }
        const QStringList cached = m_controller->cachedEntries();
        QCOMPARE(cached.size(), EntryController::CacheSize);
        QCOMPARE(cached.constFirst(), Run);
        QVERIFY(!cached.contains(ids.at(0)) && !cached.contains(ids.at(1)));
        // A cached entry opens at once, without the lookup thread.
        QSignalSpy opened(m_controller, &EntryController::opened);
        m_controller->open(QStringLiteral("000311998"));
        QCOMPARE(opened.count(), 1);
        QCOMPARE(m_view->entryId(), QStringLiteral("000311998"));
    }

    void prefetchesWhileTyping()
    {
        const QString come = QStringLiteral("000213007"); // "do", not opened before
        QVERIFY(!m_controller->cachedEntries().contains(come));
        // Positions that pass quickly are not built; the one that rests is.
        m_controller->prefetch(QStringLiteral("000000001"));
        m_controller->prefetch(come);
        QTRY_VERIFY(m_controller->cachedEntries().contains(come));
        QVERIFY(!m_controller->cachedEntries().contains(QStringLiteral("000000001")));
        QSignalSpy opened(m_controller, &EntryController::opened);
        m_controller->open(come);
        QCOMPARE(opened.count(), 1);
    }

    void cachedOpenSupersedesAnUncachedRequest()
    {
        QVERIFY(openAndWait(Run));
        waitComplete();
        const QString other = QStringLiteral("000032589");
        QVERIFY(!m_controller->cachedEntries().contains(other));
        m_controller->open(other);
        QSignalSpy opened(m_controller, &EntryController::opened);
        m_controller->open(Run);
        QCOMPARE(opened.count(), 1); // the cached destination opens immediately
        QCOMPARE(m_controller->entryId(), Run);

        // Drain the worker and its queued callbacks, so an older result has
        // had a chance to arrive. It must not replace the cached destination.
        bool drained = false;
        m_dictionary->lookup().submit(cald::LookupThread::Warmup,
                                     [](const cald::LookupThread::Cancelled &) { return std::any(); },
                                     [&drained](std::any, std::exception_ptr) { drained = true; });
        QTRY_VERIFY(drained);
        QCOMPARE(m_controller->entryId(), Run);
        QCOMPARE(m_view->entryId(), Run);
    }

    // A style change while an entry is opening must not bring back the
    // entry shown before it.
    void styleChangeDuringOpenKeepsTheNewEntry()
    {
        QVERIFY(openAndWait(Run));
        QSignalSpy opened(m_controller, &EntryController::opened);
        m_controller->setProperty("linkColor", QColor(Qt::blue));
        m_controller->open(QStringLiteral("000032589")); // Argentinian, not cached
        QTRY_VERIFY(!m_controller->isLoading() && m_controller->entryId() == QStringLiteral("000032589"));
        QTest::qWait(200); // past the relayout delay
        QCOMPARE(m_controller->entryId(), QStringLiteral("000032589"));
        QCOMPARE(m_controller->title(), QStringLiteral("Argentinian"));
        QCOMPARE(m_view->entryId(), QStringLiteral("000032589"));
    }

    void reportsMissingEntries()
    {
        QSignalSpy errors(m_controller, &EntryController::errorMessageChanged);
        m_controller->open(QStringLiteral("999999999"));
        QVERIFY(errors.wait(5000));
        QVERIFY(!m_controller->errorMessage().isEmpty());
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    EntryControllerTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_entrycontroller.moc"
