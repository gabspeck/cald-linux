#include <QClipboard>
#include <QQmlApplicationEngine>
#include <QQmlListReference>
#include <QRegularExpression>
#include <QTextLayout>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>
#include <QTemporaryDir>

#include "application.h"
#include "nomodal.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entryview.h"
#include "searchmodel.h"

// The real main window against the full corpus.
class MainWindowTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QQuickItem *m_lookup = nullptr;
    QQuickItem *m_entry = nullptr;
    QObject *m_pageStack = nullptr;

    template<typename T = QQuickItem>
    T *find(const char *name) const
    {
        return m_window->findChild<T *>(QString::fromLatin1(name));
    }
    QQuickItem *searchField() const
    {
        return m_lookup->property("field").value<QQuickItem *>();
    }
    EntryController *controller() const
    {
        return m_entry->property("entryController").value<EntryController *>();
    }
    EntryView *view() const
    {
        return m_entry->property("entryView").value<EntryView *>();
    }
    QQuickItem *wordList() const
    {
        return find("wordList");
    }
    QString currentWord() const
    {
        QString label;
        QMetaObject::invokeMethod(wordList()->property("model").value<QObject *>(), "labelAt", Q_RETURN_ARG(QString, label),
                                  Q_ARG(int, wordList()->property("currentIndex").toInt()));
        return label;
    }
    void type(const QString &text)
    {
        // After a resize or a page change the field takes focus once the
        // page row settles; keys sent earlier go elsewhere (Backspace is Back).
        QTest::qWaitFor([this] {
            searchField()->forceActiveFocus();
            return searchField()->hasActiveFocus();
        }, 5000);
        QMetaObject::invokeMethod(searchField(), "selectAll");
        QTest::keyClick(m_window, Qt::Key_Backspace);
        QTest::qWaitFor([this] { return searchField()->property("text").toString().isEmpty(); }, 2000);
        for (QChar c : text) {
            const auto key = c.isLetter() ? Qt::Key(Qt::Key_A + (c.toUpper().unicode() - 'A')) : c == u' ' ? Qt::Key_Space : Qt::Key_unknown;
            QTest::sendKeyEvent(QTest::Press, m_window, c.unicode() < 128 ? key : Qt::Key_unknown, QString(c), Qt::NoModifier);
            QTest::sendKeyEvent(QTest::Release, m_window, c.unicode() < 128 ? key : Qt::Key_unknown, QString(c), Qt::NoModifier);
        }
    }
    bool visibleInWindow(QQuickItem *item) const
    {
        const QRectF r = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
        return item->isVisible() && r.right() > 1 && r.left() < m_window->width() - 1 && r.width() > 10;
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX to run main window tests");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        m_window->resize(1200, 800);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_lookup = find("lookupPage");
        m_entry = find("entryPage");
        m_pageStack = m_window->property("pageStack").value<QObject *>();
        QVERIFY(m_lookup && m_entry && m_pageStack);
    }

    void searchFieldHasFocusAtLaunch()
    {
        QTRY_VERIFY(searchField()->hasActiveFocus());
    }

    void twoColumnsWhenWide()
    {
        m_window->resize(1200, 800);
        QTRY_VERIFY(m_pageStack->property("wideMode").toBool());
        QVERIFY(visibleInWindow(m_lookup));
        QVERIFY(visibleInWindow(m_entry));
    }

    // In a narrow window the entry replaces the list, and Back returns.
    void oneColumnWhenNarrow()
    {
        m_window->resize(420, 700);
        QTRY_VERIFY(!m_pageStack->property("wideMode").toBool());
        type(QStringLiteral("dictionary"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_COMPARE(view()->entryId().isEmpty(), false);
        QTRY_VERIFY(visibleInWindow(m_entry));
        QTRY_VERIFY(!visibleInWindow(m_lookup));
        QVERIFY(QMetaObject::invokeMethod(m_pageStack, "goBack", Q_ARG(QVariant, QVariant())));
        QTRY_VERIFY(visibleInWindow(m_lookup));
        QCOMPARE(m_pageStack->property("currentIndex").toInt(), 0);
        m_window->resize(1200, 800);
    }

    void typingPositionsTheWordList()
    {
        type(QStringLiteral("abominable sno"));
        QTRY_COMPARE(currentWord(), QStringLiteral("abominable snowman"));
        type(QStringLiteral("CAFÉ"));
        QTRY_VERIFY(currentWord().compare(QStringLiteral("café"), Qt::CaseInsensitive) == 0 || currentWord().startsWith(u"cafe"));
    }

    // Homographs are separate rows; each opens its own entry.
    void homographsOpenSeparately()
    {
        type(QStringLiteral("bank"));
        QTRY_COMPARE(currentWord(), QStringLiteral("bank"));
        const int first = wordList()->property("currentIndex").toInt();
        QStringList entries;
        for (int row = first; row < first + 2; ++row) {
            wordList()->forceActiveFocus();
            wordList()->setProperty("currentIndex", row);
            QTest::keyClick(m_window, Qt::Key_Return);
            QTRY_VERIFY(!controller()->isLoading() && !view()->entryId().isEmpty() && !entries.contains(view()->entryId()));
            entries.append(view()->entryId());
        }
        QCOMPARE(entries.size(), 2);
    }

    void enterSearchesAndOpensTheFirstResult()
    {
        type(QStringLiteral("look up"));
        QTest::keyClick(m_window, Qt::Key_Return);
        auto *results = find<SearchModel>("");
        Q_UNUSED(results)
        QTRY_VERIFY(m_lookup->property("showingResults").toBool());
        QTRY_VERIFY(!view()->entryId().isEmpty() && !controller()->isLoading());
        QQuickItem *resultList = find("resultList");
        QVERIFY(resultList->property("count").toInt() > 1);
        QCOMPARE(resultList->property("currentIndex").toInt(), 0);
    }

    // A double-click lookup inside an entry, then Back: the earlier entry,
    // reading position, search text and result row come back. Forward too.
    void nestedLookupAndBack()
    {
        controller()->clearHistory();
        type(QStringLiteral("run"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_VERIFY(controller()->title() == u"run" && !controller()->isLoading());
        QTRY_VERIFY(controller()->document()->laidOut == int(controller()->document()->paragraphs.size()));
        QQuickItem *flick = m_entry->property("entryFlickable").value<QQuickItem *>();
        flick->setProperty("contentY", 1500);
        // A word of four or more letters in a paragraph on screen.
        const auto document = controller()->document();
        int paragraph = -1;
        int offset = -1;
        static const QRegularExpression word(QStringLiteral("\\b([a-z]{5,})\\b"));
        for (int i = 0; i < document->laidOut && paragraph < 0; ++i) {
            const auto &p = document->paragraphs[size_t(i)];
            if (p.layout && p.y > 1520 && p.y < 1900) {
                auto matches = word.globalMatch(p.text);
                while (matches.hasNext()) {
                    const QRegularExpressionMatch m = matches.next();
                    const bool linked = std::any_of(document->links.begin(), document->links.end(), [&](const auto &link) {
                        return link.paragraph == i && m.capturedStart(1) < link.end && m.capturedEnd(1) > link.start;
                    });
                    if (m.captured(1) != u"run" && !linked) {
                        paragraph = i;
                        offset = int(m.capturedStart(1)) + 2;
                        break;
                    }
                }
            }
        }
        QVERIFY(paragraph >= 0);
        const auto &p = document->paragraphs[size_t(paragraph)];
        const QTextLine line = p.layout->lineForTextPosition(offset);
        const QPointF item(p.layout->position().x() + line.cursorToX(offset), p.layout->position().y() + line.y() + line.height() / 2);
        const QString looked = view()->wordAt(item);
        QTest::mouseDClick(m_window, Qt::LeftButton, {}, view()->mapToScene(item).toPoint());
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() != document->entryId);
        QCOMPARE(searchField()->property("text").toString(), looked);
        const QString nested = controller()->entryId();

        QTest::keySequence(m_window, QKeySequence::Back);
        QTRY_VERIFY(controller()->entryId() == document->entryId && !controller()->isLoading());
        QTRY_COMPARE(flick->property("contentY").toInt(), 1500);
        QCOMPARE(searchField()->property("text").toString(), QStringLiteral("run"));
        QQuickItem *results = find("resultList");
        QObject *model = results->property("model").value<QObject *>();
        QTRY_VERIFY(model->property("query").toString() == u"run" && !model->property("searching").toBool());
        QVariantMap row;
        QMetaObject::invokeMethod(model, "result", Q_RETURN_ARG(QVariantMap, row), Q_ARG(int, results->property("currentIndex").toInt()));
        QCOMPARE(row.value(QStringLiteral("entryId")).toString(), document->entryId);

        QTest::keySequence(m_window, QKeySequence::Forward);
        QTRY_VERIFY(controller()->entryId() == nested && !controller()->isLoading());
        QCOMPARE(searchField()->property("text").toString(), looked);
        QVERIFY(controller()->historyTitles().contains(QStringLiteral("run")));
        QCOMPARE(controller()->historyIndex(), 1);
    }

    void noMatchesOffersSuggestions()
    {
        type(QStringLiteral("dictionry"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QObject *model = find("resultList")->property("model").value<QObject *>();
        QTRY_VERIFY(!model->property("searching").toBool() && model->property("query").toString() == u"dictionry");
        QCOMPARE(model->property("count").toInt(), 0);
        QVERIFY(model->property("suggestions").toStringList().contains(QStringLiteral("dictionary")));
        // Said in place, with the suggestions as buttons that search.
        QQuickItem *placeholder = find("noMatches");
        QTRY_VERIFY(placeholder->isVisible());
        QVERIFY(placeholder->property("text").toString().contains(u"dictionry"));
        QVERIFY(noModalDialogs(m_window));
        // Repeater items are in the visual tree only, so walk childItems.
        QQuickItem *button = nullptr;
        const std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
            if (item->inherits("QQuickAbstractButton") && item->property("text").toString() == u"dictionary") {
                button = item;
            }
            for (QQuickItem *child : item->childItems()) {
                walk(child);
            }
        };
        walk(placeholder);
        QVERIFY(button);
        QMetaObject::invokeMethod(button, "clicked");
        QTRY_VERIFY(model->property("query").toString() == u"dictionary" && model->property("count").toInt() > 0);
        QVERIFY(!placeholder->isVisible());
    }

    // Every command is in the hamburger menu with its documented shortcut.
    void broadResultsStayVirtualized()
    {
        type(QStringLiteral("get"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_VERIFY(!controller()->isLoading() && controller()->title() == u"get");
        auto *list = find<QQuickItem>("resultList");
        QVERIFY(list);
        QTRY_VERIFY(list->height() > 0);
        auto *content = list->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        QVERIFY(list->property("count").toInt() > 200);
        QVERIFY2(content->childItems().size() < 50, "The results tab created controls for offscreen rows");
    }

    // A new search changes the rows in place: the visible row controls are
    // kept, the list returns to its top and the first row is current.
    void newResultsKeepRowControls()
    {
        type(QStringLiteral("get"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_VERIFY(!controller()->isLoading() && controller()->title() == u"get");
        auto *list = find<QQuickItem>("resultList");
        QVERIFY(list);
        QTRY_VERIFY(list->height() > 0);
        QMetaObject::invokeMethod(list, "positionViewAtEnd");
        QVERIFY(list->property("contentY").toReal() > 0);
        const auto *content = list->property("contentItem").value<QQuickItem *>();
        const QList<QQuickItem *> before = content->childItems();
        type(QStringLiteral("set"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_VERIFY(!controller()->isLoading() && controller()->title() == u"set");
        QTRY_COMPARE(list->property("contentY").toReal(), list->property("originY").toReal());
        QCOMPARE(list->property("currentIndex").toInt(), 0);
        int kept = 0;
        for (QQuickItem *row : content->childItems()) kept += before.contains(row);
        QVERIFY2(kept > 0, "Every row control was created again");
    }

    // Kirigami's menu button has only a tooltip; the application names it
    // for screen readers.
    void menuButtonHasAnAccessibleName()
    {
        const auto menuButton = [this]() -> QQuickItem * {
            for (QQuickItem *item : m_window->findChildren<QQuickItem *>()) {
                if (QByteArrayView(item->metaObject()->className()).startsWith("HandleButton") && item->isVisible()) return item;
            }
            return nullptr;
        };
        QTRY_VERIFY(menuButton());
        const auto name = [&menuButton] {
            for (QObject *child : menuButton()->children()) {
                if (qstrcmp(child->metaObject()->className(), "QQuickAccessibleAttached") == 0) return child->property("name").toString();
            }
            return QString();
        };
        QTRY_VERIFY(!name().isEmpty());
    }

    void commandsAndShortcuts()
    {
        QObject *drawer = find<QObject>("globalDrawer");
        QVERIFY(drawer);
        QHash<QString, QObject *> commands;
        const std::function<void(QObject *)> collect = [&](QObject *action) {
            // Contextual page menus appear after that page is created.
            if (!action->property("visible").toBool()) return;
            const QQmlListReference children(action, "children");
            if (children.count() == 0) {
                commands.insert(action->objectName(), action);
            }
            for (qsizetype i = 0; i < children.count(); ++i) {
                collect(children.at(i));
            }
        };
        const QQmlListReference actions(drawer, "actions");
        for (qsizetype i = 0; i < actions.count(); ++i) {
            collect(actions.at(i));
        }
        auto shortcutOf = [](QObject *action) {
            const QVariant value = action->property("shortcut");
            if (value.metaType() == QMetaType::fromType<QKeySequence>()) {
                return value.value<QKeySequence>();
            }
            if (value.canConvert<int>() && value.metaType() != QMetaType::fromType<QString>()) {
                const auto bindings = QKeySequence::keyBindings(QKeySequence::StandardKey(value.toInt()));
                return bindings.isEmpty() ? QKeySequence() : bindings.constFirst();
            }
            return QKeySequence(value.toString());
        };
        const auto standard = [](QKeySequence::StandardKey key) { return QKeySequence::keyBindings(key).value(0); };
        const QList<std::pair<const char *, QKeySequence>> expected{
            {"find", standard(QKeySequence::Find)},
            {"switchDictionary", QKeySequence(QStringLiteral("Ctrl+Shift+D"))},
            {"lookupSelection", QKeySequence(QStringLiteral("Ctrl+L"))},
            {"lookupClipboard", QKeySequence(QStringLiteral("Ctrl+Shift+V"))},
            {"back", standard(QKeySequence::Back)},
            {"forward", standard(QKeySequence::Forward)},
            {"copySelection", QKeySequence(QStringLiteral("Ctrl+Shift+C"))},
            {"copyEntry", {}},
            {"copyResults", {}},
            {"print", standard(QKeySequence::Print)},
            {"printSelection", {}},
            {"printResults", {}},
            {"quit", standard(QKeySequence::Quit)},
            {"largerText", standard(QKeySequence::ZoomIn)},
            {"smallerText", standard(QKeySequence::ZoomOut)},
            {"normalText", QKeySequence(QStringLiteral("Ctrl+0"))},
            {"showMenuBar", QKeySequence(QStringLiteral("Ctrl+M"))},
            {"quickFind", {}},
            {"superWrite", {}},
            {"smart", {}},
            {"advancedSearch", {}},
            {"pictures", {}},
            {"study", {}},
            {"exercises", {}},
            {"lists", QKeySequence(QStringLiteral("Ctrl+Shift+M"))},
            {"newList", {}},
            {"renameList", {}},
            {"deleteList", {}},
            {"addListEntry", {}},
            {"removeListEntry", {}},
            {"openListEntry", {}},
            {"copyListSelection", {}},
            {"copyList", {}},
            {"printListSelection", {}},
            {"printList", {}},
            {"note", QKeySequence(QStringLiteral("Ctrl+Shift+N"))},
            {"notes", {}},
            {"saveNote", {}},
            {"editSavedNote", {}},
            {"deleteNote", {}},
            {"deleteAllNotes", {}},
            {"openNoteEntry", {}},
            {"preferences", standard(QKeySequence::Preferences)},
            {"help", standard(QKeySequence::HelpContents)},
            {"colourKey", {}},
            {"about", {}},
        };
        QCOMPARE(commands.size(), expected.size());
        for (const auto &[name, sequence] : expected) {
            QObject *action = commands.value(QString::fromLatin1(name));
            QVERIFY2(action, name);
            QVERIFY2(!action->property("text").toString().isEmpty(), name);
            QCOMPARE(shortcutOf(action), sequence);
        }
    }

    void menuBarToggles()
    {
        QQuickItem *menuBar = m_window->property("menuBar").value<QQuickItem *>();
        QVERIFY(menuBar);
        QVERIFY(!menuBar->isVisible());
        QTest::keySequence(m_window, QKeySequence(QStringLiteral("Ctrl+M")));
        QTRY_VERIFY(menuBar->isVisible());
        QTest::keySequence(m_window, QKeySequence(QStringLiteral("Ctrl+M")));
        QTRY_VERIFY(!menuBar->isVisible());
    }

    void f6CyclesFocus()
    {
        type(QStringLiteral("dictionary"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_VERIFY(!view()->entryId().isEmpty() && !controller()->isLoading());
        QTest::qWait(300); // the page row settles on the entry column
        searchField()->forceActiveFocus();
        QTest::keyClick(m_window, Qt::Key_F6);
        QTRY_VERIFY(find("resultList")->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_F6);
        QTRY_VERIFY(view()->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_F6);
        QTRY_VERIFY(searchField()->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_F6, Qt::ShiftModifier);
        QTRY_VERIFY(view()->hasActiveFocus());
    }

    void lookUpSelectionAndClipboard()
    {
        type(QStringLiteral("run"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_VERIFY(controller()->title() == u"run" && !controller()->isLoading());
        // Select "walking" in the first sense's definition.
        const auto document = controller()->document();
        int paragraph = -1;
        qsizetype offset = -1;
        for (int i = 0; i < document->laidOut && paragraph < 0; ++i) {
            offset = document->paragraphs[size_t(i)].text.indexOf(u"walking");
            if (offset >= 0) {
                paragraph = i;
            }
        }
        QVERIFY(paragraph >= 0);
        view()->select({paragraph, int(offset)}, {paragraph, int(offset) + 7});
        QTest::keySequence(m_window, QKeySequence(QStringLiteral("Ctrl+L")));
        QTRY_COMPARE(searchField()->property("text").toString(), QStringLiteral("walking"));
        QTRY_VERIFY(controller()->title() == u"walk" || controller()->title().startsWith(u"walk"));

        QGuiApplication::clipboard()->setText(QStringLiteral("  dictionary \n"));
        QTest::keySequence(m_window, QKeySequence(QStringLiteral("Ctrl+Shift+V")));
        QTRY_COMPARE(searchField()->property("text").toString(), QStringLiteral("dictionary"));
        QTRY_VERIFY(controller()->title() == u"dictionary" && !controller()->isLoading());
    }

    void textSizeKeys()
    {
        QCOMPARE(controller()->property("textScale").toReal(), 1.0);
        QTest::keySequence(m_window, QKeySequence::ZoomIn);
        QCOMPARE(controller()->property("textScale").toReal(), 1.25);
        QTest::keySequence(m_window, QKeySequence::ZoomIn);
        QCOMPARE(controller()->property("textScale").toReal(), 1.25); // three sizes, as the original
        QTest::keySequence(m_window, QKeySequence::ZoomOut);
        QTest::keySequence(m_window, QKeySequence::ZoomOut);
        QCOMPARE(controller()->property("textScale").toReal(), 0.9);
        QTest::keySequence(m_window, QKeySequence(QStringLiteral("Ctrl+0")));
        QCOMPARE(controller()->property("textScale").toReal(), 1.0);
    }

    void queryErrorsAreInline()
    {
        type(QStringLiteral("cat && dog"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QQuickItem *error = find("queryError");
        QTRY_VERIFY(error->isVisible());
        QCOMPARE(error->property("text").toString(), QStringLiteral("A search operator needs a word on each side."));
        QVERIFY(noModalDialogs(m_window));
        // Correcting the query clears it.
        type(QStringLiteral("cat"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_VERIFY(!error->isVisible());
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    QTemporaryDir data;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    MainWindowTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_mainwindow.moc"
