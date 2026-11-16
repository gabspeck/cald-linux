#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "application.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entrylinks.h"
#include "nomodal.h"
#include "searchmodel.h"
#include "thesaurusbrowser.h"

// The SMART thesaurus page in the main window, against the full corpus.
class ThesaurusPageTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;

    // Objects of the thesaurus page first (other pages reuse some names).
    QObject *find(const char *name) const
    {
        QObject *own = page() ? page()->findChild<QObject *>(QString::fromLatin1(name)) : nullptr;
        return own ? own : m_window->findChild<QObject *>(QString::fromLatin1(name));
    }
    QQuickItem *page() const
    {
        return m_window->findChild<QQuickItem *>(QStringLiteral("thesaurusPage"));
    }
    ThesaurusBrowser *browser() const
    {
        return page()->property("browser").value<ThesaurusBrowser *>();
    }
    SearchModel *results() const
    {
        return page()->property("results").value<SearchModel *>();
    }
    EntryController *expanded() const
    {
        return page()->property("expandedController").value<EntryController *>();
    }
    EntryController *entry() const
    {
        return m_window->findChild<EntryController *>(QStringLiteral("entryController"));
    }
    bool lookUp(const QString &word)
    {
        QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, word));
        return QTest::qWaitFor([this, word] { return entry()->title() == word && !entry()->isLoading(); }, 10000);
    }
    bool closePage()
    {
        QObject *layers = m_window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
        QMetaObject::invokeMethod(layers, "popCurrentItem");
        return QTest::qWaitFor([this] { return !page()->isVisible(); }, 5000);
    }
    bool settled(const QString &code)
    {
        return QTest::qWaitFor([&] {
            return browser()->code() == code && !results()->isSearching() && results()->query() == browser()->query() && !expanded()->isLoading();
        }, 15000);
    }
    // For the HIG review: CALD_SCREENSHOT_DIR=<dir> saves what the page shows.
    void screenshot(const QString &name)
    {
        const QString dir = qEnvironmentVariable("CALD_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QTest::qWait(1000); // past the page transition
            m_window->grabWindow().save(dir + u'/' + name + QStringLiteral(".png"));
        }
    }
    QStringList related(const QString &kind) const
    {
        QStringList codes;
        for (const auto &row : browser()->related()->rows()) {
            if (row.kind == kind) {
                codes.append(row.code);
            }
        }
        return codes;
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for SMART scenarios");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    void cleanup()
    {
        if (page()->isVisible()) {
            QVERIFY(closePage());
        }
    }

    // Tools → SMART Thesaurus opens the root; a category shows its words,
    // count and related categories; related categories can be followed.
    void browseFromTheRoot()
    {
        QObject *action = find("smart");
        QVERIFY(action && action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(page()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(browser()->isReady(), 15000);
        QCOMPARE(browser()->categoryCount(), 2177);
        QVERIFY(browser()->rowCount() > 0);
        QVERIFY(noModalDialogs(m_window));

        // The filter finds a category and keeps its broader ones.
        browser()->setFilter(QStringLiteral("drawing and painting"));
        QStringList shown;
        for (int row = 0; row < browser()->rowCount(); ++row) {
            shown.append(browser()->codeAt(row));
        }
        QVERIFY(shown.contains(QStringLiteral("KJA")));
        QVERIFY(shown.contains(QStringLiteral("KJ")) && shown.contains(QStringLiteral("K")));
        browser()->selectRow(int(shown.indexOf(QStringLiteral("KJA"))));
        browser()->setFilter(QString());
        QVERIFY(settled(QStringLiteral("KJA")));
        QCOMPARE(browser()->title(), QStringLiteral("Drawing and painting"));
        QCOMPARE(results()->rowCount(), 219);
        QCOMPARE(find("matchCount")->property("text").toString(), QStringLiteral("219 matches"));
        QCOMPARE(related(QStringLiteral("Parent")), QStringList{QStringLiteral("KJ")});
        QCOMPARE(related(QStringLiteral("Narrower")).size(), 5);
        QCOMPARE(related(QStringLiteral("Related")).size(), 9);
        // The tree shows the way to it.
        QCOMPARE(browser()->codeAt(browser()->currentRow()), QStringLiteral("KJA"));
        // Expanded view: the category's words in full, linked to entries.
        QCOMPARE(expanded()->title(), QStringLiteral("Drawing and painting"));
        QVERIFY(expanded()->document()->links.size() > 200);
        screenshot(QStringLiteral("thesaurus-expanded"));

        // Follow a narrower category.
        const QString narrower = related(QStringLiteral("Narrower")).constFirst();
        int row = 0;
        while (browser()->related()->rows()[size_t(row)].code != narrower) {
            ++row;
        }
        browser()->selectRelated(row);
        QVERIFY(settled(narrower));
        QCOMPARE(related(QStringLiteral("Parent")), QStringList{QStringLiteral("KJA")});
    }

    // A result opens its entry at the sense in the main window; Back returns
    // to the entry read before.
    void openAResult()
    {
        QVERIFY(lookUp(QStringLiteral("look")));
        const QString before = entry()->entryId();
        QMetaObject::invokeMethod(m_window, "showThesaurus", Q_ARG(QString, QStringLiteral("KJA")), Q_ARG(QStringList, {}));
        QVERIFY(settled(QStringLiteral("KJA")));
        // Compact list.
        QObject *toggle = find("thesaurusExpanded");
        QVERIFY(QMetaObject::invokeMethod(toggle, "trigger"));
        QVERIFY(!page()->property("expanded").toBool());
        QTRY_VERIFY(find("compactResults")->property("visible").toBool());
        screenshot(QStringLiteral("thesaurus-compact"));
        const QVariantMap target = results()->result(0);
        QMetaObject::invokeMethod(page(), "openResult", Q_ARG(int, 0));
        QTRY_VERIFY(!page()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(entry()->entryId() == target.value(QStringLiteral("entryId")).toString() && !entry()->isLoading(), 10000);
        QCOMPARE(entry()->focusId(), target.value(QStringLiteral("focus")).toString());
        entry()->back();
        QTRY_VERIFY_WITH_TIMEOUT(entry()->entryId() == before && !entry()->isLoading(), 10000);
        QVERIFY(QMetaObject::invokeMethod(toggle, "trigger"));
        QVERIFY(page()->property("expanded").toBool());

        // A heading link in the expanded view does the same.
        QMetaObject::invokeMethod(m_window, "showThesaurus", Q_ARG(QString, QStringLiteral("KJA")), Q_ARG(QStringList, {}));
        QTRY_VERIFY_WITH_TIMEOUT(expanded()->document() && expanded()->title() == u"Drawing and painting" && !expanded()->isLoading(), 15000);
        const QString heading = expanded()->document()->links.front().href;
        const cald::EntryLink link = cald::parseEntryLink(heading);
        expanded()->activateLink(heading);
        QTRY_VERIFY(!page()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(entry()->entryId() == link.target && entry()->focusId() == link.fragment, 10000);
    }

    // A SMART link in an entry opens its category with the panel's other
    // categories under "See also"; closing returns to the unchanged entry.
    void openFromAnEntry()
    {
        QVERIFY(lookUp(QStringLiteral("paint")));
        const QString paint = entry()->entryId();
        // Open the entry's SMART panels.
        for (const auto &supplement : std::vector(entry()->document()->supplements)) {
            if (supplement.label.contains(QStringLiteral("SMART"), Qt::CaseInsensitive) && !supplement.expanded) {
                QSignalSpy opened(entry(), &EntryController::opened);
                entry()->activateLink(cald::actionLink(QStringLiteral("expand"), {{QStringLiteral("key"), supplement.key}}));
                QVERIFY(opened.wait(10000));
            }
        }
        QString href;
        for (const auto &link : entry()->document()->links) {
            if (link.href.startsWith(u"cald:category/") && link.href.contains(u"also=")) {
                href = link.href;
                break;
            }
        }
        QVERIFY2(!href.isEmpty(), "paint has a SMART panel with several categories");
        const cald::EntryLink link = cald::parseEntryLink(href);
        const qreal position = entry()->scrollPosition();
        entry()->activateLink(href);
        QTRY_VERIFY(page()->isVisible());
        QVERIFY(settled(link.target));
        QVERIFY(results()->rowCount() > 0);
        const QStringList also = link.args.value(QStringLiteral("also")).split(u',');
        QCOMPARE(related(QStringLiteral("SeeAlso")), also);
        // See also stays while moving to one of them.
        int row = 0;
        while (browser()->related()->rows()[size_t(row)].kind != u"SeeAlso") {
            ++row;
        }
        browser()->selectRelated(row);
        QVERIFY(settled(also.constFirst()));
        QVERIFY(related(QStringLiteral("SeeAlso")).contains(link.target));
        QVERIFY(noModalDialogs(m_window));
        QVERIFY(closePage());
        QCOMPARE(entry()->entryId(), paint);
        QCOMPARE(entry()->scrollPosition(), position);
    }

    // A word double-clicked in the full results is looked up in the main window.
    void doubleClickLooksUp()
    {
        QMetaObject::invokeMethod(m_window, "showThesaurus", Q_ARG(QString, QStringLiteral("KJA")), Q_ARG(QStringList, {}));
        QVERIFY(settled(QStringLiteral("KJA")));
        QTRY_VERIFY(page()->isVisible());
        QObject *view = find("expandedResults");
        QVERIFY(view);
        QVERIFY(QMetaObject::invokeMethod(view, "lookupRequested", Q_ARG(QString, QStringLiteral("easel"))));
        QTRY_VERIFY(!page()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(entry()->title() == u"easel" && !entry()->isLoading(), 10000);
    }

    // A reconstructed category says so, lists its surviving words and marks
    // its hierarchy as unavailable.
    void reconstructedCategory()
    {
        QMetaObject::invokeMethod(m_window, "showThesaurus", Q_ARG(QString, QStringLiteral("IID")), Q_ARG(QStringList, {}));
        QVERIFY(settled(QStringLiteral("IID")));
        QVERIFY(browser()->isReconstructed());
        // Reopened right after the last test closed it, the page still shows.
        QTRY_VERIFY(page()->isVisible());
        QTRY_COMPARE(page()->opacity(), 1.0);
        QTRY_VERIFY(find("reconstructedNotice")->property("visible").toBool());
        QCOMPARE(results()->rowCount(), 7);
        screenshot(QStringLiteral("thesaurus-reconstructed"));
        QCOMPARE(related(QStringLiteral("Unavailable")).size(), 1);
        QVERIFY(related(QStringLiteral("Narrower")).isEmpty());
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    QTemporaryDir data;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    ThesaurusPageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_thesauruspage.moc"
