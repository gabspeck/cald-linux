#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

#include "application.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entrylinks.h"
#include "nomodal.h"
#include "personallibrary.h"
#include "sessionstate.h"

class NotesTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    PersonalLibrary *m_library = nullptr;

    QObject *find(const char *name) const { return m_window->findChild<QObject *>(QString::fromLatin1(name)); }
    EntryController *controller() const { return m_window->findChild<EntryController *>(QStringLiteral("entryController")); }
    bool idle() const { return QTest::qWaitFor([this] { return m_library->available() && !m_library->busy(); }, 10000); }
    bool trigger(const char *name)
    {
        QObject *action = find(name);
        return action && action->property("enabled").toBool() && QMetaObject::invokeMethod(action, "trigger");
    }
    bool lookUp(const QString &word)
    {
        if (!QMetaObject::invokeMethod(m_window, "hideLists")
            || !QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, word))) {
            return false;
        }
        return QTest::qWaitFor([this, word] { return controller()->title() == word && !controller()->isLoading(); }, 10000);
    }
    bool save(const QString &title, const QString &body)
    {
        QObject *titleField = find("noteTitleField");
        QObject *bodyField = find("noteBodyField");
        return titleField && bodyField && titleField->setProperty("text", title)
            && QMetaObject::invokeMethod(titleField, "textEdited") && bodyField->setProperty("text", body)
            && trigger("saveNote") && idle();
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for note scenarios");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_library = PersonalLibrary::instance();
        QVERIFY(m_library);
        QVERIFY(idle());
    }

    void notesSurviveNavigationAndRestart()
    {
        QVERIFY(lookUp(QStringLiteral("run")));
        const QString run = controller()->entryId();
        QVERIFY(trigger("note"));
        QTRY_VERIFY(find("notesPage")->property("visible").toBool());
        const QString title = QStringLiteral("Running practice");
        const QString body = QStringLiteral("First line: café and 日本語\n<b>This stays plain text.</b>");
        QVERIFY(save(title, body));
        QCOMPARE(m_library->notes()->rowCount(), 1);
        QVERIFY(m_library->noteExists());
        QVERIFY(m_library->notedEntries().contains(run));
        QVERIFY(lookUp(QStringLiteral("dictionary")));
        QTRY_VERIFY(!find("entryNoteIndicator")->property("visible").toBool());
        QVERIFY(lookUp(QStringLiteral("run")));
        QTRY_VERIFY(find("entryNoteIndicator")->property("visible").toBool());
        QVERIFY(trigger("note"));
        QCOMPARE(find("noteTitleField")->property("text").toString(), title);
        QCOMPARE(find("noteBodyField")->property("text").toString(), body);

        QProcess restart;
        restart.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--probe-notes")});
        QVERIFY(restart.waitForFinished(15000));
        QCOMPARE(restart.exitStatus(), QProcess::NormalExit);
        QCOMPARE(restart.exitCode(), 0);
        const auto state = QJsonDocument::fromJson(restart.readAllStandardOutput()).object();
        const QJsonArray notes = state.value(QStringLiteral("notes")).toArray();
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes.first().toObject().value(QStringLiteral("title")).toString(), title);
        QCOMPARE(notes.first().toObject().value(QStringLiteral("body")).toString(), body);
        QVERIFY(state.value(QStringLiteral("indicator")).toBool());
        QCOMPARE(state.value(QStringLiteral("entryId")).toString(), run);
        QVERIFY(save(QStringLiteral("Edited title"), QStringLiteral("Edited note body")));
        QCOMPARE(m_library->notes()->rowCount(), 1);
        QCOMPARE(m_library->notes()->row(0).value(QStringLiteral("title")).toString(), QStringLiteral("Edited title"));
    }

    void sourceNoteLinksKeepTheirMeaningAndDeletionIsScoped()
    {
        QVERIFY(lookUp(QStringLiteral("run")));
        QTRY_COMPARE(controller()->document()->laidOut, int(controller()->document()->paragraphs.size()));
        QString other;
        const QString original = m_library->notes()->row(0).value(QStringLiteral("senseId")).toString();
        for (const auto &anchor : controller()->document()->anchors) {
            if (anchor.tag == u"sense" && anchor.id != original) {
                other = anchor.id;
                break;
            }
        }
        QVERIFY(!other.isEmpty());
        const QString run = controller()->entryId();
        controller()->activateLink(cald::actionLink(QStringLiteral("note"), {{QStringLiteral("id"), run}, {QStringLiteral("sense"), other}}));
        QTRY_VERIFY(find("notesPage")->property("visible").toBool());
        QCOMPARE(m_library->noteEntry(), run);
        QCOMPARE(m_library->noteSense(), other);
        QVERIFY(save(QStringLiteral("Another meaning"), QStringLiteral("Keep the senses separate.")));
        QCOMPARE(m_library->notes()->rowCount(), 2);
        QVERIFY(trigger("deleteNote"));
        QVERIFY(idle());
        QCOMPARE(m_library->notes()->rowCount(), 1);
        QCOMPARE(m_library->notes()->row(0).value(QStringLiteral("senseId")).toString(), original);
        QVERIFY(m_library->notedEntries().contains(run));
    }

    void allNotesCanBeEditedAndOpened()
    {
        QVERIFY(trigger("notes"));
        QVERIFY(find("notesPage")->property("showingAll").toBool());
        QObject *all = find("allNotes");
        QVERIFY(all);
        all->setProperty("currentIndex", 0);
        QVERIFY(trigger("editSavedNote"));
        QVERIFY(!find("notesPage")->property("showingAll").toBool());
        QCOMPARE(find("noteTitleField")->property("text").toString(), QStringLiteral("Edited title"));
        const QString entry = m_library->noteEntry();
        const QString sense = m_library->noteSense();
        QVERIFY(trigger("openNoteEntry"));
        QTRY_VERIFY(controller()->entryId() == entry && controller()->focusId() == sense && !controller()->isLoading());
        QTRY_VERIFY(!find("notesPage")->property("visible").toBool());
        QTRY_VERIFY(find("entryNoteIndicator")->property("visible").toBool());
    }

    void failedNoteWritesKeepTheCommittedNoteAndTheDraft()
    {
        QVERIFY(trigger("note"));
        const QVariantList committed = m_library->notes()->rows();
        auto done = std::make_shared<bool>(false);
        m_library->storage().transact([](QSqlDatabase &db) -> QVariant {
            cald::PersonalData::execute(db, QStringLiteral("CREATE TRIGGER reject_note BEFORE INSERT ON note BEGIN SELECT RAISE(ABORT, 'simulated note failure'); END"));
            return {};
        }, [done](QVariant, QString) { *done = true; });
        QTRY_VERIFY(*done);
        QVERIFY(save(QStringLiteral("Draft title"), QStringLiteral("Draft body")));
        QCOMPARE(m_library->notes()->rows(), committed);
        QCOMPARE(m_library->noteTitle(), QStringLiteral("Draft title"));
        QCOMPARE(m_library->noteBody(), QStringLiteral("Draft body"));
        QVERIFY(!m_library->errorMessage().isEmpty());
        QVERIFY(noModalDialogs(m_window));
        done = std::make_shared<bool>(false);
        m_library->storage().transact([](QSqlDatabase &db) -> QVariant {
            cald::PersonalData::execute(db, QStringLiteral("DROP TRIGGER reject_note"));
            return {};
        }, [done](QVariant, QString) { *done = true; });
        QTRY_VERIFY(*done);
        QVERIFY(trigger("saveNote"));
        QVERIFY(idle());
        QCOMPARE(m_library->notes()->row(0).value(QStringLiteral("body")).toString(), QStringLiteral("Draft body"));
    }

    void deletingAllNotesRequiresConfirmationAndKeepsLists()
    {
        QVERIFY(lookUp(QStringLiteral("dictionary")));
        QVERIFY(trigger("note"));
        QVERIFY(save(QStringLiteral("Dictionary note"), QStringLiteral("Another entry.")));
        m_library->createList(QStringLiteral("Keep this list"));
        QVERIFY(idle());
        QCOMPARE(m_library->notes()->rowCount(), 2);
        QVERIFY(trigger("deleteAllNotes"));
        QObject *dialog = find("deleteAllNotesDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(m_library->notes()->rowCount(), 2);
        QVERIFY(QMetaObject::invokeMethod(find("cancelDeleteAllNotes"), "trigger"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QCOMPARE(m_library->notes()->rowCount(), 2);
        QVERIFY(trigger("deleteAllNotes"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(find("confirmDeleteAllNotes"), "trigger"));
        QVERIFY(idle());
        QCOMPARE(m_library->notes()->rowCount(), 0);
        QCOMPARE(m_library->lists()->rowCount(), 1);
        QVERIFY(m_library->notedEntries().isEmpty());
    }
};

int main(int argc, char *argv[])
{
    const bool probe = argc == 2 && qstrcmp(argv[1], "--probe-notes") == 0;
    QTemporaryDir config;
    QTemporaryDir data;
    if (!probe) {
        qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
        qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
        qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    }
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    if (probe) {
        Dictionary dictionary(nullptr);
        if (!dictionary.openCorpusWithIndex(qEnvironmentVariable("CALD_TEST_CORPUS"), qEnvironmentVariable("CALD_TEST_INDEX"))) {
            return 2;
        }
        QQmlApplicationEngine engine;
        QQuickWindow *window = cald::app::loadMainWindow(engine);
        if (!window) {
            return 3;
        }
        PersonalLibrary *library = PersonalLibrary::instance();
        auto *session = window->findChild<SessionState *>(QStringLiteral("sessionState"));
        if (!library || !QTest::qWaitFor([library, session] { return library->available() && !library->busy() && session && session->restored(); }, 10000) || library->notes()->rowCount() == 0) {
            return 4;
        }
        library->selectNote(0);
        library->openNoteEntry();
        auto *controller = window->findChild<EntryController *>(QStringLiteral("entryController"));
        QObject *indicator = window->findChild<QObject *>(QStringLiteral("entryNoteIndicator"));
        if (!controller || !indicator || !QTest::qWaitFor([&] { return !controller->isLoading() && controller->entryId() == library->noteEntry(); }, 10000)) {
            return 5;
        }
        const QJsonObject state{{QStringLiteral("notes"), QJsonArray::fromVariantList(library->notes()->rows())},
                                {QStringLiteral("indicator"), indicator->property("visible").toBool()},
                                {QStringLiteral("entryId"), controller->entryId()}};
        QTextStream(stdout) << QJsonDocument(state).toJson(QJsonDocument::Compact);
        return 0;
    }
    NotesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_notes.moc"
