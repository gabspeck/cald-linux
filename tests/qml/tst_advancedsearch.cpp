#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

#include "advancedfilters.h"
#include "application.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "nomodal.h"
#include "queryengine.h"
#include "searchindex.h"
#include "searchmodel.h"

// The advanced-search page in the main window, against the full corpus.
class AdvancedSearchTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;

    QQuickItem *page() const
    {
        return m_window->findChild<QQuickItem *>(QStringLiteral("advancedSearchPage"));
    }
    QObject *find(const char *name) const
    {
        return page()->findChild<QObject *>(QString::fromLatin1(name));
    }
    AdvancedFilters *filters() const
    {
        return page()->property("filters").value<AdvancedFilters *>();
    }
    SearchModel *results() const
    {
        return page()->property("results").value<SearchModel *>();
    }
    EntryController *expanded() const
    {
        return page()->property("expandedController").value<EntryController *>();
    }
    int filterRow(const QString &name) const
    {
        for (int row = 0; row < filters()->rowCount(); ++row) {
            if (filters()->data(filters()->index(row), AdvancedFilters::NameRole).toString() == name) {
                return row;
            }
        }
        return -1;
    }
    // Chooses a filter value by its label, as the combo box does.
    bool choose(const QString &filter, const QString &value)
    {
        const int row = filterRow(filter);
        const QStringList choices = filters()->data(filters()->index(row), AdvancedFilters::ChoicesRole).toStringList();
        const int choice = int(choices.indexOf(value));
        if (row < 0 || choice < 0) {
            return false;
        }
        filters()->choose(row, choice);
        return true;
    }
    bool find()
    {
        QMetaObject::invokeMethod(find("advancedFind"), "trigger");
        return QTest::qWaitFor([this] { return !results()->isSearching() && !expanded()->isLoading(); }, 15000);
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
    size_t engineCount(const QString &query) const
    {
        return cald::QueryEngine(*m_dictionary->index()).search(query, cald::index::Advanced).size();
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for advanced search scenarios");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QObject *action = m_window->findChild<QObject *>(QStringLiteral("advancedSearch"));
        QVERIFY(action && action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(page()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(filters()->isReady(), 10000);
    }

    // Every source filter is offered with "any" first.
    void form()
    {
        QCOMPARE(filters()->rowCount(), 7);
        for (int row = 0; row < filters()->rowCount(); ++row) {
            QCOMPARE(filters()->data(filters()->index(row), AdvancedFilters::ChoicesRole).toStringList().constFirst(), QStringLiteral("any"));
            QCOMPARE(filters()->chosen(row), 0);
        }
        // Combo boxes for all of them in the form (Repeater delegates are
        // visual children only).
        int combos = 0;
        const std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
            combos += item->inherits("QQuickComboBox") && item->isVisible();
            for (QQuickItem *child : item->childItems()) {
                walk(child);
            }
        };
        walk(page());
        QCOMPARE(combos, 7);
    }

    // Filters without words return the records carrying all their tokens.
    void filtersWithoutWords()
    {
        QVERIFY(choose(QStringLiteral("Part of speech"), QStringLiteral("all nouns")));
        QVERIFY(find());
        QCOMPARE(results()->query(), QStringLiteral("|15|"));
        QCOMPARE(size_t(results()->rowCount()), engineCount(QStringLiteral("|15|")));
        QVERIFY(results()->rowCount() > 1000);
        QVERIFY(choose(QStringLiteral("Topic"), QStringLiteral("Weather & climate")));
        QVERIFY(choose(QStringLiteral("Frequency"), QStringLiteral("Essential")));
        QVERIFY(find());
        QCOMPARE(results()->query(), QStringLiteral("|7| |15| |99|"));
        const size_t combined = engineCount(QStringLiteral("|7| |15| |99|"));
        QVERIFY(combined > 0 && combined < 200);
        QCOMPARE(size_t(results()->rowCount()), combined);
        QCOMPARE(find("advancedCount")->property("text").toString(), QStringLiteral("%1 matches").arg(combined));
        // Expanded by default: each match in full, linked to its entry.
        QVERIFY(page()->property("expanded").toBool());
        QVERIFY(expanded()->document());
        QVERIFY(expanded()->document()->links.size() >= combined);
        screenshot(QStringLiteral("advanced-search"));
        QVERIFY(noModalDialogs(m_window));
    }

    void wordsAndFilters()
    {
        QMetaObject::invokeMethod(page(), "clear");
        page()->property("wordsField").value<QObject *>()->setProperty("text", QStringLiteral("lake"));
        QVERIFY(choose(QStringLiteral("Category"), QStringLiteral("examples")));
        QVERIFY(find());
        QCOMPARE(results()->query(), QStringLiteral("lake |6|"));
        QCOMPARE(size_t(results()->rowCount()), engineCount(QStringLiteral("lake |6|")));
        QVERIFY(results()->rowCount() > 0);
        // Compact list, and opening a match in the main window.
        QVERIFY(QMetaObject::invokeMethod(find("advancedExpanded"), "trigger"));
        QVERIFY(!page()->property("expanded").toBool());
        QTRY_VERIFY(find("compactResults")->property("visible").toBool());
        const QVariantMap target = results()->result(0);
        QMetaObject::invokeMethod(page(), "openResult", Q_ARG(int, 0));
        QTRY_VERIFY(!page()->isVisible());
        auto *entry = m_window->findChild<EntryController *>(QStringLiteral("entryController"));
        QTRY_VERIFY_WITH_TIMEOUT(entry->entryId() == target.value(QStringLiteral("entryId")).toString() && !entry->isLoading(), 10000);
        QCOMPARE(entry->focusId(), target.value(QStringLiteral("focus")).toString());
        // The page comes back as it was.
        QMetaObject::invokeMethod(m_window, "showAdvancedSearch");
        QTRY_VERIFY(page()->isVisible());
        QCOMPARE(results()->query(), QStringLiteral("lake |6|"));
        QVERIFY(QMetaObject::invokeMethod(find("advancedExpanded"), "trigger"));
    }

    // Clear resets every filter and removes results and counts.
    void clearResets()
    {
        QVERIFY(choose(QStringLiteral("Region"), QStringLiteral("British English only")));
        QVERIFY(find());
        QVERIFY(results()->rowCount() > 0);
        QVERIFY(QMetaObject::invokeMethod(find("advancedClear"), "trigger"));
        for (int row = 0; row < filters()->rowCount(); ++row) {
            QCOMPARE(filters()->chosen(row), 0);
        }
        QVERIFY(!filters()->anySelected());
        QCOMPARE(page()->property("wordsField").value<QObject *>()->property("text").toString(), QString());
        QCOMPARE(results()->rowCount(), 0);
        QCOMPARE(results()->query(), QString());
        QVERIFY(!find("advancedCount")->property("visible").toBool());
        QVERIFY(!expanded()->document());
    }

    // Find with nothing chosen searches nothing and says why; a malformed
    // query is explained in place.
    void emptyAndMalformed()
    {
        QVERIFY(QMetaObject::invokeMethod(find("advancedFind"), "trigger"));
        QCOMPARE(results()->query(), QString());
        QTRY_VERIFY(find("advancedMessage")->property("visible").toBool());
        page()->property("wordsField").value<QObject *>()->setProperty("text", QStringLiteral("look/"));
        QVERIFY(find());
        QVERIFY(!results()->errorMessage().isEmpty());
        QCOMPARE(find("advancedMessage")->property("text").toString(), results()->errorMessage());
        QVERIFY(noModalDialogs(m_window));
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
    AdvancedSearchTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_advancedsearch.moc"
