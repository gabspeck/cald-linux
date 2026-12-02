#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QJSValue>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>

#include "application.h"
#include "cald3settings.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "fixtures.h"
#include "nomodal.h"
#include "oed2fixtures.h"
#include "oed2index.h"
#include "personaldata.h"
#include "personallibrary.h"
#include "searchmodel.h"

// The window with both dictionaries: the switch command, what each
// dictionary shows on return, and the commands only CALD3 has.
class DictionarySwitchTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QTemporaryDir m_dir;
    QString m_disc;

    PersonalLibrary *library() const
    {
        PersonalLibrary *found = PersonalLibrary::instance();
        return found && QTest::qWaitFor([found] { return found->available() && !found->busy(); }, 10000) ? found : nullptr;
    }
    void activate(Dictionary::Kind kind)
    {
        if (m_dictionary->activeKind() != kind) {
            QVERIFY(trigger("switchDictionary"));
        }
        QTRY_COMPARE(m_dictionary->activeKind(), kind);
    }

    EntryController *controller() const
    {
        return m_window->findChild<EntryController *>(QStringLiteral("entryController"));
    }
    QQuickItem *lookup() const
    {
        return m_window->findChild<QQuickItem *>(QStringLiteral("lookupPage"));
    }
    QObject *action(const char *name) const
    {
        return m_window->findChild<QObject *>(QString::fromLatin1(name));
    }
    bool trigger(const char *name) const
    {
        QObject *found = action(name);
        return found && QMetaObject::invokeMethod(found, "trigger");
    }
    bool lookUp(const QString &word, const QString &title)
    {
        return QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, word))
            && QTest::qWaitFor([&] { return !controller()->isLoading() && controller()->title() == title; }, 10000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX to run the dictionary switch tests");
        }
        QByteArray sgml = "<e><hg><hw>run</hw>, <ps>v.</ps></hg> <s4 num=1>To move fast.</s4><qp><q><qd>1600</qd> <qt>Momus ran away.</qt></q></qp>";
        for (int i = 2; i < 80; ++i) {
            sgml += "<s4 num=" + QByteArray::number(i) + ">Sense " + QByteArray::number(i) + " of run, long enough to scroll.</s4>";
        }
        sgml += "</e><e><hg><hw>momus</hw>, <ps>n.</ps></hg> <s4>A critic.</s4></e>";
        // e2: longer than the entry cache's character bound.
        sgml += "<e><hg><hw>lengthy</hw>, <a>a.</a></hg>";
        for (int i = 1; i <= 5000; ++i) {
            sgml += "<s4 num=" + QByteArray::number(i) + ">Sense " + QByteArray::number(i) + " of lengthy, with enough words to fill a line.</s4>";
        }
        sgml += "</e>";
        const QString disc = m_dir.filePath(QStringLiteral("OED2.DAT"));
        m_disc = disc;
        fixtures::write(disc, oed2fixtures::dataFile(oed2fixtures::sgmlText(sgml, 512)));
        const QString oedIndex = m_dir.filePath(QStringLiteral("oed2.cidx"));
        cald::buildOed2Index(disc, oedIndex);
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        QVERIFY(m_dictionary->openOedWithIndex(disc, oedIndex));
        QCOMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    void switchAndReturnRestoresEachDictionary()
    {
        QVERIFY(lookUp(QStringLiteral("run"), QStringLiteral("run")));
        const QString caldEntry = controller()->entryId();
        QQuickItem *flickable = controller()->flickable();
        QTRY_VERIFY(flickable->property("contentHeight").toReal() > flickable->height() + 200);
        flickable->setProperty("contentY", 200);
        QVERIFY(m_window->title().contains(u"Cambridge"));

        QVERIFY(trigger("switchDictionary"));
        QCOMPARE(m_dictionary->activeKind(), Dictionary::Kind::Oed2);
        QVERIFY(m_window->title().contains(u"Oxford"));
        QQuickItem *field = lookup()->property("field").value<QQuickItem *>();
        QVERIFY(field->property("placeholderText").toString().contains(u"OED2"));
        QTRY_COMPARE(lookup()->property("searchText").toString(), QString());
        QVERIFY(lookUp(QStringLiteral("momus"), QStringLiteral("momus n.")));
        QCOMPARE(controller()->entryId(), QStringLiteral("e1"));
        // The dictionary is remembered for the next launch.
        QCOMPARE(Settings::activeDictionary(), int(Settings::EnumActiveDictionary::Oed2));

        QVERIFY(trigger("switchDictionary"));
        QCOMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == caldEntry);
        QTRY_COMPARE(lookup()->property("searchText").toString(), QStringLiteral("run"));
        QTRY_COMPARE(flickable->property("contentY").toReal(), 200.0);
        QCOMPARE(Settings::activeDictionary(), int(Settings::EnumActiveDictionary::Cald3));

        // And OED2 shows its entry again.
        QVERIFY(trigger("switchDictionary"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        QTRY_COMPARE(lookup()->property("searchText").toString(), QStringLiteral("momus"));
        QVERIFY(trigger("switchDictionary"));
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
    }

    // A very long entry does not stay cached once another entry opens;
    // ordinary entries do.
    void longEntriesLeaveTheCache()
    {
        activate(Dictionary::Kind::Oed2);
        auto complete = [this](const QString &id) {
            return QTest::qWaitFor([&] {
                const auto document = controller()->document();
                return !controller()->isLoading() && controller()->entryId() == id && document && !document->partial
                    && document->laidOut == int(document->paragraphs.size());
            }, 20000);
        };
        controller()->open(QStringLiteral("e2"));
        QVERIFY(complete(QStringLiteral("e2")));
        QVERIFY(controller()->cachedEntries().contains(u"e2"));
        controller()->open(QStringLiteral("e0"));
        QVERIFY(complete(QStringLiteral("e0")));
        controller()->open(QStringLiteral("e1"));
        QVERIFY(complete(QStringLiteral("e1")));
        QCOMPARE(controller()->cachedEntries().mid(0, 2), (QStringList{QStringLiteral("e1"), QStringLiteral("e0")}));
        QVERIFY(!controller()->cachedEntries().contains(u"e2"));
        activate(Dictionary::Kind::Cald3);
    }

    // A page shown again by a switch is the one Back returns to: CALD3 "run",
    // OED2 "run v.", back to CALD3 (showing "run" again), then the OED2 item
    // "momus" opened from there; Back shows CALD3 "run", not OED2 "run v.".
    void backReturnsToThePageASwitchShowed()
    {
        activate(Dictionary::Kind::Cald3);
        QVERIFY(lookUp(QStringLiteral("run"), QStringLiteral("run")));
        const QString caldEntry = controller()->entryId();
        activate(Dictionary::Kind::Oed2);
        controller()->open(QStringLiteral("e1"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        QVERIFY(lookUp(QStringLiteral("run"), QStringLiteral("run v.")));
        activate(Dictionary::Kind::Cald3);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == caldEntry);
        QVERIFY(controller()->openIn(int(Dictionary::Kind::Oed2), QStringLiteral("e1")));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        controller()->back();
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == caldEntry);
        // And before it, the OED2 page that the switch left.
        controller()->back();
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Oed2);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e0"));
        activate(Dictionary::Kind::Cald3);
    }

    // A long entry opened at its last sense stays there when the whole entry
    // replaces the first part.
    void longEntryStaysAtItsSenseWhenComplete()
    {
        activate(Dictionary::Kind::Oed2);
        controller()->open(QStringLiteral("e1"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        const QString last = QStringLiteral("e2.5000");
        controller()->open(QStringLiteral("e2"), last, last, last);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e2"));
        QQuickItem *flickable = controller()->flickable();
        auto inView = [&] {
            const QRectF rect = controller()->view()->elementRect(last);
            const qreal top = flickable->property("contentY").toReal();
            return !rect.isNull() && rect.bottom() > top && rect.top() < top + flickable->height();
        };
        QVERIFY2(inView(), "first part");
        QTRY_VERIFY_WITH_TIMEOUT(controller()->document() && !controller()->document()->partial, 20000);
        QTest::qWait(300);
        QVERIFY2(inView(), qPrintable(QStringLiteral("whole entry: y %1, sense at %2").arg(flickable->property("contentY").toReal())
                                          .arg(controller()->view()->elementRect(last).top())));
        activate(Dictionary::Kind::Cald3);
    }

    void cald3PagesCloseOnSwitch()
    {
        QVERIFY(QMetaObject::invokeMethod(m_window, "showThesaurus", Q_ARG(QString, QString()), Q_ARG(QStringList, QStringList())));
        QQuickItem *thesaurus = nullptr;
        QTRY_VERIFY((thesaurus = m_window->findChild<QQuickItem *>(QStringLiteral("thesaurusPage"))) && thesaurus->isVisible());
        QVERIFY(trigger("switchDictionary"));
        QTRY_VERIFY(!thesaurus->isVisible());
        QObject *stack = m_window->property("pageStack").value<QObject *>();
        QTRY_COMPARE(stack->property("currentIndex").toInt(), 0);
        QVERIFY(noModalDialogs(m_window));
    }

    // OED2 offers a Full text scope; a full-text result opens with the
    // query's words highlighted. CALD3 has no such control.
    void fullTextScopeHighlightsTheWords()
    {
        QQuickItem *scope = m_window->findChild<QQuickItem *>(QStringLiteral("searchScope"));
        QVERIFY(scope);
        if (m_dictionary->activeKind() != Dictionary::Kind::Cald3) {
            QVERIFY(trigger("switchDictionary"));
        }
        QTRY_VERIFY(!scope->isVisible());
        QVERIFY(trigger("switchDictionary"));
        QTRY_VERIFY(scope->isVisible());
        lookup()->setProperty("fullText", true);
        QVERIFY(QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("Momus"))));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e0"));
        QTRY_VERIFY(controller()->document() && !controller()->document()->highlights.empty());
        const auto &highlight = controller()->document()->highlights.front();
        QCOMPARE(controller()->document()->paragraphs[size_t(highlight.paragraph)].text.mid(highlight.start, highlight.end - highlight.start),
                 QStringLiteral("Momus"));
        QCOMPARE(controller()->focusId(), QStringLiteral("e0.1"));
        // The scope is kept for the session.
        QObject *session = m_window->findChild<QObject *>(QStringLiteral("sessionState"));
        QVERIFY(session->property("fullText").toBool());
        // A lookup by headword highlights nothing.
        lookup()->setProperty("fullText", false);
        QVERIFY(lookUp(QStringLiteral("momus"), QStringLiteral("momus n.")));
        QVERIFY(controller()->document()->highlights.empty());
    }

    // Clipboard lookup and double-click lookup search the active dictionary.
    void lookupCommandsUseTheActiveDictionary()
    {
        if (m_dictionary->activeKind() != Dictionary::Kind::Oed2) {
            QVERIFY(trigger("switchDictionary"));
        }
        lookup()->setProperty("fullText", false);
        // A double-clicked word, then the clipboard: each opens its OED2 entry.
        QObject *view = controller()->view(); // the main entry view, not a discovery page's
        QVERIFY(QMetaObject::invokeMethod(view, "lookupRequested", Q_ARG(QString, QStringLiteral("run"))));
        QTRY_VERIFY(!controller()->isLoading() && controller()->title() == QStringLiteral("run v."));
        QGuiApplication::clipboard()->setText(QStringLiteral("momus"));
        QVERIFY(trigger("lookupClipboard"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->title() == QStringLiteral("momus n."));
        QCOMPARE(m_dictionary->activeKind(), Dictionary::Kind::Oed2);
        QVERIFY(controller()->entryId().startsWith(u'e'));
    }

    void launchNoticeIsShownPassively()
    {
        QSignalSpy shown(m_dictionary.get(), &Dictionary::noticeChanged);
        m_dictionary->setNotice(QStringLiteral("The OED2 source /media/oed could not be reached, so CALD3 is open."));
        QCOMPARE(shown.count(), 1);
        QVERIFY(noModalDialogs(m_window));
        m_dictionary->setNotice(QString());
    }

    // The About page acknowledges OED2, next to CALD3, once it is configured.
    void aboutPageAcknowledgesOed2()
    {
        QVERIFY(QMetaObject::invokeMethod(m_window, "openSettings", Q_ARG(QString, QStringLiteral("about"))));
        QObject *configuration = m_window->findChild<QObject *>(QStringLiteral("configuration"));
        QQuickWindow *window = nullptr;
        QTRY_VERIFY((window = qobject_cast<QQuickWindow *>(configuration->property("configViewItem").value<QObject *>())));
        QObject *stack = window->property("pageStack").value<QObject *>();
        QObject *page = nullptr;
        QTRY_VERIFY((page = stack->property("currentItem").value<QObject *>()) && page->objectName() == QStringLiteral("aboutPage"));
        QQuickItem *oed = nullptr;
        QTRY_VERIFY((oed = page->findChild<QQuickItem *>(QStringLiteral("oedAcknowledgment"))) && oed->isVisible());
        QVERIFY(oed->property("text").toString().contains(u"Oxford English Dictionary, Second Edition"));
        // A synthetic disc is not one the application recognizes.
        QCOMPARE(m_dictionary->oedDiscVersion(), QStringLiteral("unrecognized"));
        QVERIFY(oed->property("description").toString().contains(u"does not recognize"));
        const QJSValue about = page->property("aboutData").value<QJSValue>();
        QVERIFY(about.property(QStringLiteral("otherText")).toString().contains(u"Cambridge"));
        window->close();
    }

    // A list item, a note and a history page of the inactive dictionary
    // switch to it and open at their sense; Back crosses back.
    void itemsOfTheOtherDictionarySwitchToIt()
    {
        PersonalLibrary *personal = library();
        QVERIFY(personal);
        // A list with an OED2 sense and a CALD3 entry.
        personal->createList(QStringLiteral("Mixed"));
        QVERIFY(library());
        activate(Dictionary::Kind::Oed2);
        personal->addEntry(QStringLiteral("e0"), QStringLiteral("e0.3"));
        QVERIFY(library());
        activate(Dictionary::Kind::Cald3);
        QVERIFY(lookUp(QStringLiteral("run"), QStringLiteral("run")));
        const QString caldEntry = controller()->entryId();
        personal->addEntry(caldEntry, QString());
        QVERIFY(library());
        QCOMPARE(personal->entries()->rowCount(), 2);
        QCOMPARE(personal->entries()->row(0).value(QStringLiteral("dictionaryLabel")).toString(), QStringLiteral("OED2"));
        QCOMPARE(personal->entries()->row(1).value(QStringLiteral("dictionaryLabel")).toString(), QStringLiteral("CALD3"));
        QQuickItem *flickable = controller()->flickable();
        QTRY_VERIFY(flickable->property("contentHeight").toReal() > flickable->height() + 150);
        flickable->setProperty("contentY", 150);

        // The OED2 list item from CALD3: switches, opens at its sense.
        personal->setSelectedRow(0);
        personal->openEntry();
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Oed2);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e0"));
        QCOMPARE(controller()->focusId(), QStringLiteral("e0.3"));
        // Back returns to CALD3 at its reading position.
        controller()->back();
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == caldEntry);
        QTRY_COMPARE(flickable->property("contentY").toReal(), 150.0);
        controller()->forward();
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Oed2);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e0"));

        // A note on the OED2 entry "momus", opened while CALD3 is active.
        QVERIFY(lookUp(QStringLiteral("momus"), QStringLiteral("momus n.")));
        personal->beginNote(QStringLiteral("e1"), QString());
        personal->setNoteBody(QStringLiteral("A critic."));
        personal->saveNote();
        QVERIFY(library());
        activate(Dictionary::Kind::Cald3);
        int row = -1;
        for (int i = 0; i < personal->notes()->rowCount(); ++i) {
            if (personal->notes()->row(i).value(QStringLiteral("entryId")).toString() == QStringLiteral("e1")) {
                row = i;
            }
        }
        QVERIFY(row >= 0);
        QCOMPARE(personal->notes()->row(row).value(QStringLiteral("dictionaryLabel")).toString(), QStringLiteral("OED2"));
        // Not marked on CALD3 entries, even with the same id.
        QVERIFY(!personal->notedEntries().contains(QStringLiteral("e1")));
        personal->selectNote(row);
        personal->openNoteEntry();
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Oed2);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        QVERIFY(personal->notedEntries().contains(QStringLiteral("e1")));

        // A history page of the other dictionary from the history menu.
        const QStringList titles = controller()->historyTitles();
        QVERIFY(titles.constLast().endsWith(u"· OED2"));
        int cald = -1;
        for (int i = 0; i < titles.size(); ++i) {
            if (titles.at(i).endsWith(u"· CALD3")) {
                cald = i;
            }
        }
        QVERIFY(cald >= 0);
        controller()->goTo(cald);
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == caldEntry);
    }

    // When the item's source cannot be reached, a message says so in place
    // and offers the settings; nothing switches and the item stays.
    void unreachableSourceIsReportedInPlace()
    {
        PersonalLibrary *personal = library();
        QVERIFY(personal);
        activate(Dictionary::Kind::Cald3);
        const QString caldEntry = controller()->entryId();
        const QString moved = m_disc + QStringLiteral(".moved");
        QVERIFY(QFile::rename(m_disc, moved));
        int row = -1;
        for (int i = 0; i < personal->entries()->rowCount(); ++i) {
            if (personal->entries()->row(i).value(QStringLiteral("dictionaryLabel")).toString() == QStringLiteral("OED2")) {
                row = i;
            }
        }
        QVERIFY(row >= 0);
        const int items = personal->entries()->rowCount();
        personal->setSelectedRow(row);
        personal->openEntry();
        QTRY_VERIFY(controller()->sourceMissing());
        QVERIFY(controller()->errorMessage().contains(u"OED2"));
        QVERIFY(controller()->errorMessage().contains(m_dictionary->oedSource()));
        QQuickItem *message = m_window->findChild<QQuickItem *>(QStringLiteral("entryError"));
        QTRY_VERIFY(message && message->isVisible());
        QObject *settings = m_window->findChild<QObject *>(QStringLiteral("openDictionarySettings"));
        QVERIFY(settings && settings->property("visible").toBool());
        QCOMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        QCOMPARE(controller()->entryId(), caldEntry);
        QCOMPARE(personal->entries()->rowCount(), items);
        QVERIFY(noModalDialogs(m_window));
        // A relayout of the page shown, as when the window changes width,
        // keeps the message.
        m_window->resize(m_window->width() - 40, m_window->height());
        QTest::qWait(600);
        QVERIFY(message->isVisible());
        QVERIFY(controller()->sourceMissing());
        m_window->resize(m_window->width() + 40, m_window->height());
        // The settings page opens from the message.
        QVERIFY(QMetaObject::invokeMethod(settings, "trigger"));
        QObject *configuration = m_window->findChild<QObject *>(QStringLiteral("configuration"));
        QTRY_VERIFY(configuration->property("configViewItem").value<QObject *>());
        qobject_cast<QQuickWindow *>(configuration->property("configViewItem").value<QObject *>())->close();
        QVERIFY(QFile::rename(moved, m_disc));
    }

    // With OED2 active the menus list no CALD3-only command, and those
    // commands cannot run; the shared ones stay.
    void cald3CommandsAreHiddenWithOed2()
    {
        if (m_dictionary->activeKind() != Dictionary::Kind::Oed2) {
            QVERIFY(trigger("switchDictionary"));
        }
        for (const char *name : {"smart", "advancedSearch", "pictures", "study", "exercises", "superWrite"}) {
            QObject *found = action(name);
            QVERIFY2(found, name);
            QVERIFY2(!found->property("visible").toBool(), name);
            QVERIFY2(!found->property("enabled").toBool(), name);
            QVERIFY(!QMetaObject::invokeMethod(found, "trigger") || !m_window->findChild<QQuickItem *>(QStringLiteral("advancedSearchPage")));
        }
        for (const char *name : {"switchDictionary", "find", "print", "menuPersonal", "quit"}) {
            QObject *found = action(name);
            QVERIFY2(found && found->property("visible").toBool(), name);
        }
        QVERIFY(action("switchDictionary")->property("enabled").toBool());
        QVERIFY(action("switchDictionary")->property("text").toString().contains(u"CALD3"));
        QVERIFY(trigger("switchDictionary"));
        QVERIFY(action("smart")->property("visible").toBool());
        QVERIFY(action("smart")->property("enabled").toBool());
    }

    // Back into the other dictionary keeps what the dictionary being left
    // showed: a switch from the menu afterwards returns to it.
    void backAcrossDictionariesKeepsTheLeftPage()
    {
        activate(Dictionary::Kind::Oed2);
        controller()->open(QStringLiteral("e0"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e0"));
        activate(Dictionary::Kind::Cald3);
        QVERIFY(lookUp(QStringLiteral("run"), QStringLiteral("run")));
        const QString caldEntry = controller()->entryId();
        QVERIFY(controller()->openIn(int(Dictionary::Kind::Oed2), QStringLiteral("e1")));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        controller()->back();
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == caldEntry);
        QVERIFY(trigger("switchDictionary"));
        QTRY_COMPARE(m_dictionary->activeKind(), Dictionary::Kind::Oed2);
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        activate(Dictionary::Kind::Cald3);
    }

    // Back to a page of an unreachable dictionary reports it and leaves the
    // history position and the page as they are, so the next page does not
    // drop a history entry.
    void unreachableBackKeepsTheHistoryPosition()
    {
        activate(Dictionary::Kind::Oed2);
        controller()->open(QStringLiteral("e1"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        activate(Dictionary::Kind::Cald3);
        QTRY_VERIFY(!controller()->isLoading() && !controller()->entryId().isEmpty());
        const QString caldEntry = controller()->entryId();
        const int position = controller()->historyIndex();
        const QStringList before = controller()->historyTitles();
        QVERIFY(before.at(position - 1).contains(u"OED2"));
        const QString moved = m_disc + QStringLiteral(".moved");
        QVERIFY(QFile::rename(m_disc, moved));
        controller()->back();
        QTRY_VERIFY(controller()->sourceMissing());
        QCOMPARE(controller()->historyIndex(), position);
        QCOMPARE(controller()->entryId(), caldEntry);
        QVERIFY(QFile::rename(moved, m_disc));
        controller()->open(QStringLiteral("000213007"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("000213007"));
        // The OED2 page and the CALD3 page before the new one are still
        // there (the history keeps the last 20 pages).
        const QStringList after = controller()->historyTitles();
        QCOMPARE(controller()->historyIndex(), int(after.size()) - 1);
        QCOMPARE(after.mid(after.size() - 3, 2), before.mid(position - 1, 2));
    }

    // A search still running when the user switches dictionaries is dropped:
    // its results never reach the other dictionary's result list, even when
    // nothing searches again after the switch.
    void aSearchRunningAtASwitchIsDropped()
    {
        activate(Dictionary::Kind::Oed2);
        SearchModel results;
        // Hold the lookup thread so the search is still queued at the switch.
        auto release = std::make_shared<std::atomic<bool>>(false);
        m_dictionary->lookup().submit(cald::LookupThread::Warmup, [release](const cald::LookupThread::Cancelled &) {
            while (!release->load()) {
                QThread::msleep(5);
            }
            return std::any();
        }, [](std::any, std::exception_ptr) {});
        results.search(QStringLiteral("momus"));
        QVERIFY(trigger("switchDictionary"));
        QCOMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        release->store(true);
        QTest::qWait(500);
        QVERIFY(results.query().isEmpty());
        QCOMPARE(results.rowCount(), 0);
        QVERIFY(!results.isSearching());
    }

    // A saved history whose current page belongs to a dictionary that is not
    // open is kept whole and reports nothing; the next page keeps it.
    void restoredHistoryKeepsAPageOfAClosedDictionary()
    {
        activate(Dictionary::Kind::Cald3);
        QVERIFY(lookUp(QStringLiteral("run"), QStringLiteral("run")));
        const QString caldEntry = controller()->entryId();
        m_dictionary->removeSource(Dictionary::Kind::Oed2);
        QVERIFY(!m_dictionary->backend(Dictionary::Kind::Oed2));
        controller()->restoreHistoryState({{QStringLiteral("entries"),
                                            QVariantList{QVariantMap{{QStringLiteral("entryId"), caldEntry}, {QStringLiteral("dictionary"), 0},
                                                                     {QStringLiteral("query"), QStringLiteral("run")}},
                                                         QVariantMap{{QStringLiteral("entryId"), QStringLiteral("e1")}, {QStringLiteral("dictionary"), 1},
                                                                     {QStringLiteral("title"), QStringLiteral("momus n.")},
                                                                     {QStringLiteral("query"), QStringLiteral("momus")}}}},
                                           {QStringLiteral("position"), 1}});
        QCOMPARE(controller()->historyIndex(), 1);
        QCOMPARE(controller()->historyTitles().size(), 2);
        QVERIFY(controller()->errorMessage().isEmpty());
        controller()->open(QStringLiteral("000213007"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("000213007"));
        QCOMPARE(controller()->historyTitles().size(), 3);
        QVERIFY(controller()->historyTitles().at(1).startsWith(u"momus"));
        QVERIFY(m_dictionary->openOedWithIndex(m_disc, m_dir.filePath(QStringLiteral("oed2.cidx"))));
        QTRY_VERIFY(m_dictionary->backend(Dictionary::Kind::Oed2));
    }

    // Replacing the active OED2 source while one of its long entries is
    // being built drops that work: the new source has no index yet, and no
    // page of the old one appears.
    void replacingTheSourceWhileAnEntryBuilds()
    {
        activate(Dictionary::Kind::Oed2);
        const QString copy = m_dir.filePath(QStringLiteral("other/OED2.DAT"));
        QVERIFY(QDir().mkpath(QFileInfo(copy).absolutePath()));
        QVERIFY(QFile::exists(copy) || QFile::copy(m_disc, copy));
        const QString sense = QStringLiteral("e2.4000");
        controller()->open(QStringLiteral("e2"), sense, sense, sense);
        m_dictionary->openOed(copy, true);
        QTest::qWait(1500);
        QVERIFY(!controller()->isLoading());
        QVERIFY(controller()->entryId() != QStringLiteral("e2"));
        QVERIFY(m_dictionary->openOedWithIndex(m_disc, m_dir.filePath(QStringLiteral("oed2.cidx"))));
        QTRY_VERIFY(m_dictionary->backend(Dictionary::Kind::Oed2));
        activate(Dictionary::Kind::Cald3);
    }

    // Removing the inactive OED2 source keeps the history of both
    // dictionaries, in the window and in the saved personal data, and the
    // CALD3 page stays.
    void removingASourceKeepsTheHistory()
    {
        PersonalLibrary *personal = library();
        QVERIFY(personal);
        activate(Dictionary::Kind::Oed2);
        controller()->open(QStringLiteral("e1"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == QStringLiteral("e1"));
        activate(Dictionary::Kind::Cald3);
        QVERIFY(lookUp(QStringLiteral("run"), QStringLiteral("run")));
        const QString caldEntry = controller()->entryId();
        const QStringList before = controller()->historyTitles();
        auto savedKinds = [personal] {
            auto out = std::make_shared<QString>();
            auto done = std::make_shared<bool>(false);
            personal->storage().transact([](QSqlDatabase &db) -> QVariant {
                auto query = cald::PersonalData::execute(db, QStringLiteral("SELECT group_concat(kind) FROM (SELECT DISTINCT c.kind FROM history h "
                                                                            "JOIN corpus c ON c.id = h.corpus_id ORDER BY c.kind)"));
                return query.next() ? query.value(0) : QVariant();
            }, [out, done](QVariant value, QString) { *out = value.toString(); *done = true; });
            QTest::qWaitFor([done] { return *done; }, 5000);
            return *out;
        };
        QTRY_COMPARE_WITH_TIMEOUT(savedKinds(), QStringLiteral("cald3,oed2"), 10000);
        m_dictionary->removeSource(Dictionary::Kind::Oed2);
        QCOMPARE(m_dictionary->activeKind(), Dictionary::Kind::Cald3);
        QCOMPARE(controller()->entryId(), caldEntry);
        QCOMPARE(controller()->historyTitles().size(), before.size());
        QTest::qWait(2500); // past the session's save delay
        QCOMPARE(savedKinds(), QStringLiteral("cald3,oed2"));
        QVERIFY(m_dictionary->openOedWithIndex(m_disc, m_dir.filePath(QStringLiteral("oed2.cidx"))));
        QTRY_VERIFY(m_dictionary->backend(Dictionary::Kind::Oed2));
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", (config.path() + QStringLiteral("/data")).toLocal8Bit());
    qputenv("XDG_CACHE_HOME", (config.path() + QStringLiteral("/cache")).toLocal8Bit());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    DictionarySwitchTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_dictionaryswitch.moc"
