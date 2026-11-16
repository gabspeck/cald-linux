#include <QClipboard>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QPrintPreviewDialog>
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
#include "librarycontrol.h"
#include "nomodal.h"
#include "personallibrary.h"
#include "preferences.h"
#include "sessionstate.h"

class ListsTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    PersonalLibrary *m_library = nullptr;

    QObject *find(const char *name) const { return m_window->findChild<QObject *>(QString::fromLatin1(name)); }
    EntryController *controller() const { return m_window->findChild<EntryController *>(QStringLiteral("entryController")); }
    bool idle() const
    {
        return QTest::qWaitFor([this] { return m_library->available() && !m_library->busy(); }, 10000);
    }
    bool trigger(const char *name)
    {
        QObject *action = find(name);
        return action && action->property("enabled").toBool() && QMetaObject::invokeMethod(action, "trigger");
    }
    bool saveName(const QString &name)
    {
        QObject *field = find("personalListName");
        QObject *button = find("saveListName");
        return field && button && field->setProperty("text", name) && QMetaObject::invokeMethod(button, "clicked") && idle();
    }
    bool lookUp(const QString &word)
    {
        if (!QMetaObject::invokeMethod(m_window, "hideLists")
            || !QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, word))) {
            return false;
        }
        return QTest::qWaitFor([this, word] { return !controller()->isLoading() && controller()->title() == word; }, 10000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for personal list tests");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_library = PersonalLibrary::instance();
        QVERIFY(m_library);
        QVERIFY2(idle(), qPrintable(m_library->errorMessage()));
    }

    void maintainAListAcrossSessions()
    {
        QVERIFY(trigger("newList"));
        QTRY_VERIFY(find("listsPage")->property("visible").toBool());
        QVERIFY(saveName(QStringLiteral("Trip")));
        QCOMPARE(m_library->selectedName(), QStringLiteral("Trip"));
        QCOMPARE(m_library->lists()->rowCount(), 1);
        QVERIFY(lookUp(QStringLiteral("run")));
        QVERIFY(trigger("addListEntry"));
        QVERIFY(idle());
        QCOMPARE(m_library->entries()->rowCount(), 1);
        QVERIFY(lookUp(QStringLiteral("dictionary")));
        QVERIFY(trigger("addListEntry"));
        QVERIFY(idle());
        QCOMPARE(m_library->entries()->rowCount(), 2);
        const QString kept = controller()->entryId();
        QVERIFY(trigger("renameList"));
        QVERIFY(saveName(QStringLiteral("Travel")));
        QCOMPARE(m_library->selectedName(), QStringLiteral("Travel"));
        m_library->setSelectedRow(0);
        QVERIFY(trigger("removeListEntry"));
        QVERIFY(idle());
        QCOMPARE(m_library->entries()->rowCount(), 1);
        QCOMPARE(m_library->entries()->row(0).value(QStringLiteral("entryId")).toString(), kept);

        // A fresh process opens the real window over the same data directory.
        QProcess restart;
        restart.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--probe-lists")});
        QVERIFY(restart.waitForFinished(15000));
        QCOMPARE(restart.exitStatus(), QProcess::NormalExit);
        QCOMPARE(restart.exitCode(), 0);
        const auto state = QJsonDocument::fromJson(restart.readAllStandardOutput()).object();
        QCOMPARE(state.value(QStringLiteral("lists")).toArray().size(), 1);
        QCOMPARE(state.value(QStringLiteral("lists")).toArray().first().toObject().value(QStringLiteral("name")).toString(), QStringLiteral("Travel"));
        const QJsonArray entries = state.value(QStringLiteral("entries")).toArray();
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.first().toObject().value(QStringLiteral("entryId")).toString(), kept);
        QVERIFY(noModalDialogs(m_window));
    }

    void namesAreValidatedWithoutModalErrors()
    {
        m_library->createList(QStringLiteral(" travel "));
        QVERIFY(!m_library->errorMessage().isEmpty());
        QCOMPARE(m_library->lists()->rowCount(), 1);
        m_library->createList(QString(101, u'x'));
        QVERIFY(!m_library->errorMessage().isEmpty());
        m_library->createList(QStringLiteral("  "));
        QVERIFY(!m_library->errorMessage().isEmpty());
        QCOMPARE(m_library->lists()->rowCount(), 1);
        QVERIFY(noModalDialogs(m_window));
    }

    void savedMeaningsAreDistinctAndSettingsApplyWhenOpening()
    {
        QVERIFY(lookUp(QStringLiteral("run")));
        QTRY_COMPARE(controller()->document()->laidOut, int(controller()->document()->paragraphs.size()));
        QStringList senses;
        for (const auto &anchor : controller()->document()->anchors) {
            if (anchor.tag == u"sense") {
                senses.append(anchor.id);
            }
        }
        QVERIFY(senses.size() > 1);
        const QString run = controller()->entryId();
        m_library->addEntry(run, senses.at(0));
        QVERIFY(idle());
        m_library->addEntry(run, senses.at(1));
        QVERIFY(idle());
        const int count = m_library->entries()->rowCount();
        m_library->addEntry(run, senses.at(1));
        QVERIFY(idle());
        QCOMPARE(m_library->entries()->rowCount(), count);
        QCOMPARE(count, 3);
        m_library->setSelectedRow(2);
        const auto saved = m_library->entries()->row(2);
        QCOMPARE(saved.value(QStringLiteral("senseId")).toString(), senses.at(1));
        QVERIFY(QMetaObject::invokeMethod(m_window, "showLists", Q_ARG(int, 0)));
        QTRY_VERIFY(find("listsPage")->property("visible").toBool());
        Preferences preferences;
        preferences.setTextSize(2);
        preferences.setShowPhonetics(false);
        QVERIFY(trigger("openListEntry"));
        QTRY_VERIFY(!controller()->isLoading() && controller()->entryId() == run && controller()->focusId() == senses.at(1));
        QCOMPARE(controller()->property("textScale").toReal(), 1.25);
        QVERIFY(!controller()->options().phonetics);
        QTRY_VERIFY(!find("listsPage")->property("visible").toBool());
        preferences.restoreDefaults();
    }

    void lastSelectedListIsRestored()
    {
        const qint64 travel = m_library->selectedList();
        m_library->createList(QStringLiteral("Earlier Alphabetically"));
        QVERIFY(idle());
        const qint64 other = m_library->selectedList();
        QCOMPARE(m_library->lists()->rowCount(), 2);
        QObject *chooser = find("personalListChooser");
        QVERIFY(chooser);
        const int selected = m_library->lists()->indexOfId(travel);
        QVERIFY(chooser->setProperty("currentIndex", selected));
        QVERIFY(QMetaObject::invokeMethod(chooser, "activated", Q_ARG(int, selected)));
        QVERIFY(idle());
        QCOMPARE(m_library->selectedList(), travel);
        auto *session = m_window->findChild<SessionState *>(QStringLiteral("sessionState"));
        QVERIFY(session);
        QTRY_VERIFY(session->restored());
        session->flush();
        auto done = std::make_shared<bool>(false);
        m_library->storage().transact([](QSqlDatabase &) { return QVariant(); }, [done](QVariant, QString) { *done = true; });
        QTRY_VERIFY(*done);
        QProcess restart;
        restart.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--probe-lists")});
        QVERIFY(restart.waitForFinished(15000));
        QCOMPARE(restart.exitCode(), 0);
        const auto state = QJsonDocument::fromJson(restart.readAllStandardOutput()).object();
        QCOMPARE(state.value(QStringLiteral("selected")).toString(), QStringLiteral("Travel"));
        m_library->selectList(other);
        QVERIFY(idle());
        m_library->deleteList();
        QVERIFY(idle());
        QCOMPARE(m_library->lists()->rowCount(), 1);
        QCOMPARE(m_library->selectedList(), travel);
    }

    void copyAndPrintScopesKeepSourceAttribution()
    {
        QVERIFY(QMetaObject::invokeMethod(m_window, "showLists", Q_ARG(int, 0)));
        QTRY_VERIFY(find("listsPage")->property("visible").toBool());
        m_library->setSelectedRow(0);
        QVERIFY(trigger("copyListSelection"));
        const QString selected = QGuiApplication::clipboard()->text();
        QVERIFY(selected.contains(u"dictionary"));
        QVERIFY(selected.contains(u"Cambridge University Press 2008"));
        QVERIFY(!selected.contains(u"GO QUICKLY"));
        QVERIFY(trigger("copyList"));
        const QString all = QGuiApplication::clipboard()->text();
        QVERIFY(all.size() > selected.size());
        QVERIFY(all.contains(u"Travel"));
        QTemporaryDir output;
        for (bool selection : {true, false}) {
            const QString path = output.filePath(selection ? QStringLiteral("selection.pdf") : QStringLiteral("list.pdf"));
            QVERIFY(LibraryControl::writePdf(m_library->listText(selection), m_library->selectedName(), path));
            QPdfDocument pdf;
            QCOMPARE(pdf.load(path), QPdfDocument::Error::None);
            QVERIFY(pdf.pageCount() > 0);
            const QString text = pdf.getAllText(0).text();
            QVERIFY(text.contains(u"Travel"));
            QVERIFY(text.contains(u"Cambridge"));
        }
        const auto entries = m_library->entries()->rows();
        const QString entry = controller()->entryId();
        const QStringList history = controller()->historyTitles();
        QVERIFY(trigger("printList"));
        QPrintPreviewDialog *preview = nullptr;
        QTRY_VERIFY(([&] {
            for (QWidget *widget : QApplication::topLevelWidgets()) {
                if (widget->objectName() == u"listPrintPreview") {
                    preview = qobject_cast<QPrintPreviewDialog *>(widget);
                }
            }
            return preview && preview->isVisible();
        })());
        preview->reject();
        QCOMPARE(m_library->entries()->rows(), entries);
        QCOMPARE(controller()->entryId(), entry);
        QCOMPARE(controller()->historyTitles(), history);
    }

    void failedWritesRestoreTheOptimisticModel()
    {
        auto done = std::make_shared<bool>(false);
        m_library->storage().transact([](QSqlDatabase &db) -> QVariant {
            cald::PersonalData::execute(db, QStringLiteral("CREATE TRIGGER reject_list BEFORE INSERT ON list BEGIN SELECT RAISE(ABORT, 'simulated write failure'); END"));
            return {};
        }, [done](QVariant, QString) { *done = true; });
        QTRY_VERIFY(*done);
        const QVariantList previous = m_library->lists()->rows();
        const qint64 selected = m_library->selectedList();
        m_library->createList(QStringLiteral("Will Fail"));
        QCOMPARE(m_library->lists()->rowCount(), int(previous.size()) + 1);
        QVERIFY(idle());
        QCOMPARE(m_library->lists()->rows(), previous);
        QCOMPARE(m_library->selectedList(), selected);
        QVERIFY(m_library->errorMessage().contains(u"simulated write failure"));
        QVERIFY(noModalDialogs(m_window));
        done = std::make_shared<bool>(false);
        m_library->storage().transact([](QSqlDatabase &db) -> QVariant {
            cald::PersonalData::execute(db, QStringLiteral("DROP TRIGGER reject_list"));
            return {};
        }, [done](QVariant, QString) { *done = true; });
        QTRY_VERIFY(*done);
    }

    void deletingAListRequiresConfirmation()
    {
        QVERIFY(trigger("deleteList"));
        QObject *dialog = find("deletePersonalList");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(m_library->lists()->rowCount(), 1);
        QVERIFY(QMetaObject::invokeMethod(find("cancelDeletePersonalList"), "trigger"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QCOMPARE(m_library->lists()->rowCount(), 1);
        QVERIFY(trigger("deleteList"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(find("confirmDeletePersonalList"), "trigger"));
        QVERIFY(idle());
        QCOMPARE(m_library->lists()->rowCount(), 0);
        QCOMPARE(m_library->entries()->rowCount(), 0);
    }
};

int main(int argc, char *argv[])
{
    const bool probe = argc == 2 && qstrcmp(argv[1], "--probe-lists") == 0;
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
        if (!cald::app::loadMainWindow(engine)) {
            return 3;
        }
        PersonalLibrary *library = PersonalLibrary::instance();
        auto *session = engine.rootObjects().constFirst()->findChild<SessionState *>(QStringLiteral("sessionState"));
        if (!library || !QTest::qWaitFor([library, session] { return library->available() && !library->busy() && session && session->restored(); }, 10000)) {
            return 4;
        }
        const QJsonObject state{{QStringLiteral("selected"), library->selectedName()}, {QStringLiteral("lists"), QJsonArray::fromVariantList(library->lists()->rows())},
                                {QStringLiteral("entries"), QJsonArray::fromVariantList(library->entries()->rows())}};
        QTextStream(stdout) << QJsonDocument(state).toJson(QJsonDocument::Compact);
        return 0;
    }
    ListsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_lists.moc"
