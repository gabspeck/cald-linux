#include <QJsonDocument>
#include <QJsonObject>
#include <QJSValue>
#include <QDir>
#include <QFile>
#include <QMetaProperty>
#include <QProcess>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "application.h"
#include "cald3settings.h"
#include "corpuslocation.h"
#include "dictionary.h"
#include "dictionarycontrol.h"
#include "entrycontroller.h"
#include "indexmanager.h"
#include "nomodal.h"
#include "preferences.h"

namespace {
QJsonObject snapshot(const Preferences &preferences)
{
    QVariantMap values;
    const QMetaObject *meta = preferences.metaObject();
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        const QMetaProperty property = meta->property(i);
        values.insert(QString::fromLatin1(property.name()), property.read(&preferences));
    }
    return QJsonObject::fromVariantMap(values);
}
}

class PreferencesTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;

    QObject *configuration() const
    {
        return m_window->findChild<QObject *>(QStringLiteral("configuration"));
    }
    QQuickWindow *settingsWindow() const
    {
        return qobject_cast<QQuickWindow *>(configuration()->property("configViewItem").value<QObject *>());
    }
    EntryController *controller() const
    {
        return m_window->findChild<EntryController *>(QStringLiteral("entryController"));
    }
    bool open(const QString &entry)
    {
        QSignalSpy opened(controller(), &EntryController::opened);
        controller()->open(entry);
        return opened.count() > 0 || opened.wait(10000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (!corpus.isEmpty() && !index.isEmpty()) {
            QVERIFY2(m_dictionary->openCorpusWithIndex(corpus, index), qPrintable(m_dictionary->errorMessage()));
        }
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    void cleanup()
    {
        if (QQuickWindow *window = settingsWindow()) {
            window->close();
            QTRY_VERIFY(!settingsWindow());
        }
        Preferences preferences;
        preferences.restoreDefaults();
    }

    void settingsPages_data()
    {
        QTest::addColumn<QString>("module");
        QTest::addColumn<QString>("pageName");
        QTest::newRow("appearance") << QStringLiteral("appearance") << QStringLiteral("appearanceSettings");
        QTest::newRow("audio") << QStringLiteral("audio") << QStringLiteral("audioSettings");
        QTest::newRow("entries") << QStringLiteral("entries") << QStringLiteral("entrySettings");
        QTest::newRow("dictionary") << QStringLiteral("dictionary") << QStringLiteral("dictionarySettings");
        QTest::newRow("index") << QStringLiteral("index") << QStringLiteral("indexSettings");
        QTest::newRow("about") << QStringLiteral("about") << QStringLiteral("aboutPage");
    }

    void settingsPages()
    {
        QFETCH(QString, module);
        QFETCH(QString, pageName);
        QSignalSpy warnings(m_engine.get(), &QQmlEngine::warnings);
        QVERIFY(QMetaObject::invokeMethod(m_window, "openSettings", Q_ARG(QString, module)));
        QTRY_VERIFY(settingsWindow());
        QQuickWindow *window = settingsWindow();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QCOMPARE(window->modality(), Qt::NonModal);
        QVERIFY(noModalDialogs(m_window));
        QObject *stack = window->property("pageStack").value<QObject *>();
        QVERIFY(stack);
        QTRY_VERIFY(stack->property("currentItem").value<QObject *>());
        QTRY_COMPARE(stack->property("currentItem").value<QObject *>()->objectName(), pageName);
        if (module == u"about") {
            const QJSValue about = stack->property("currentItem").value<QObject *>()->property("aboutData").value<QJSValue>();
            QVERIFY(about.property(QStringLiteral("otherText")).toString().contains(u"Cambridge"));
        }
        QCOMPARE(warnings.count(), 0);
        const QString review = qEnvironmentVariable("CALD_UI_REVIEW_DIR");
        if (!review.isEmpty()) {
            QVERIFY(QDir().mkpath(review));
            QVERIFY(window->grabWindow().save(review + u'/' + module + QStringLiteral(".png")));
        }
    }

    // Every property is saved, and a newly launched process sees it. The
    // probe inherits this test's private config directory, never the user's.
    void persistAcrossRestart()
    {
        Preferences preferences;
        Preferences otherView;
        QSignalSpy updates(&otherView, &Preferences::changed);
        preferences.setTextSize(2);
        preferences.setColorScheme(2);
        preferences.setShowMenuBar(true);
        preferences.setAutoplay(2);
        preferences.setShowPhonetics(false);
        preferences.setShowUkSpeakers(false);
        preferences.setShowUsSpeakers(false);
        preferences.setShowMicrophones(false);
        preferences.setShowGrammar(false);
        preferences.setShowIrregularEndings(false);
        preferences.setShowSmart(false);
        preferences.setShowOtherButtons(false);
        QVERIFY(updates.count() >= 12);
        QCOMPARE(otherView.textSize(), 2);
        QCOMPARE(otherView.textScale(), 1.25);
        QVERIFY(!otherView.showPhonetics());

        QProcess probe;
        probe.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--preferences-probe")});
        QVERIFY(probe.waitForFinished(10000));
        QCOMPARE(probe.exitStatus(), QProcess::NormalExit);
        QCOMPARE(probe.exitCode(), 0);
        const QJsonDocument read = QJsonDocument::fromJson(probe.readAllStandardOutput());
        QVERIFY2(read.isObject(), probe.readAllStandardError().constData());
        QCOMPARE(read.object(), snapshot(preferences));
    }

    void formControlsSaveAndTrackExternalChanges()
    {
        QVERIFY(QMetaObject::invokeMethod(m_window, "openSettings", Q_ARG(QString, QStringLiteral("appearance"))));
        QTRY_VERIFY(settingsWindow());
        QObject *size = settingsWindow()->findChild<QObject *>(QStringLiteral("textSizeSetting"));
        QObject *scheme = settingsWindow()->findChild<QObject *>(QStringLiteral("colorSchemeSetting"));
        QObject *menu = settingsWindow()->findChild<QObject *>(QStringLiteral("menuBarSetting"));
        QVERIFY(size && scheme && menu);
        QVERIFY(QMetaObject::invokeMethod(size, "activated", Q_ARG(int, 2)));
        QVERIFY(QMetaObject::invokeMethod(scheme, "activated", Q_ARG(int, 1)));
        menu->setProperty("checked", true);
        QVERIFY(QMetaObject::invokeMethod(menu, "toggled"));
        Preferences preferences;
        QCOMPARE(preferences.textSize(), 2);
        QCOMPARE(preferences.colorScheme(), 1);
        QVERIFY(preferences.showMenuBar());
        QVERIFY(m_window->property("showMenuBar").toBool());
        preferences.setTextSize(0);
        QTRY_COMPARE(size->property("currentIndex").toInt(), 0);
        preferences.setColorScheme(0);
        QTRY_COMPARE(scheme->property("currentIndex").toInt(), 0);
        preferences.setShowMenuBar(false);
        QTRY_VERIFY(!menu->property("checked").toBool());
    }

    void aboutActionWorksWithSettingsAlreadyOpen()
    {
        QVERIFY(QMetaObject::invokeMethod(m_window, "openSettings", Q_ARG(QString, QStringLiteral("appearance"))));
        QTRY_VERIFY(settingsWindow());
        QObject *about = m_window->findChild<QObject *>(QStringLiteral("about"));
        QVERIFY(about && about->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(about, "trigger"));
        QTRY_VERIFY(settingsWindow());
        QObject *stack = settingsWindow()->property("pageStack").value<QObject *>();
        QVERIFY(stack);
        QTRY_VERIFY(stack->property("currentItem").value<QObject *>());
        QTRY_COMPARE(stack->property("currentItem").value<QObject *>()->objectName(), QStringLiteral("aboutPage"));
    }

    void appliesAcrossSearchHistoryAndSupplements()
    {
        if (!m_dictionary->isReady()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for entry settings tests");
        }
        controller()->clearHistory();
        QVERIFY(QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("run"))));
        QTRY_VERIFY(controller()->title() == u"run" && !controller()->isLoading());
        QTRY_COMPARE(controller()->document()->laidOut, int(controller()->document()->paragraphs.size()));
        const auto before = controller()->document();
        Preferences preferences;
        preferences.setTextSize(2);
        preferences.setShowPhonetics(false);
        preferences.setShowUkSpeakers(false);
        QTRY_VERIFY(controller()->document() != before && !controller()->isLoading());
        QCOMPARE(controller()->property("textScale").toReal(), 1.25);
        QVERIFY(!controller()->options().phonetics && !controller()->options().ukSpeakers);
        const qreal large = controller()->document()->font.pointSizeF();
        QVERIFY(large > before->font.pointSizeF());

        // Direct entry opening is also used by the alphabetical and personal lists.
        QVERIFY(open(QStringLiteral("000000900")));
        QVERIFY(!controller()->options().phonetics);
        QCOMPARE(controller()->document()->font.pointSizeF(), large);
        QSignalSpy opened(controller(), &EntryController::opened);
        controller()->back();
        QVERIFY(!opened.isEmpty() || opened.wait(10000));
        QCOMPARE(controller()->title(), QStringLiteral("run"));
        QVERIFY(!controller()->options().phonetics);
        QCOMPARE(controller()->document()->font.pointSizeF(), large);

        const auto run = controller()->document();
        const auto supplement = std::find_if(run->links.begin(), run->links.end(), [](const auto &link) {
            return link.href.startsWith(u"cald:action/supplement?collection=extra%2Fwordbuild");
        });
        QVERIFY(supplement != run->links.end());
        opened.clear();
        controller()->activateLink(supplement->href);
        QVERIFY(!opened.isEmpty() || opened.wait(10000));
        QVERIFY(controller()->entryId().startsWith(u"extra/wordbuild"));
        QCOMPARE(controller()->document()->font.pointSizeF(), large);
        const auto beforeResize = controller()->document();
        preferences.setTextSize(0);
        QTRY_VERIFY(controller()->document() != beforeResize && !controller()->isLoading());
        QVERIFY(controller()->document()->font.pointSizeF() < large);
    }

    // An unusable OED2 choice is explained in the settings page; the previous
    // configuration stays and no dialog must be dismissed.
    void invalidDictionaryChoiceIsExplainedInPlace()
    {
        QVERIFY(QMetaObject::invokeMethod(m_window, "openSettings", Q_ARG(QString, QStringLiteral("dictionary"))));
        QTRY_VERIFY(settingsWindow());
        QQuickWindow *window = settingsWindow();
        QObject *stack = window->property("pageStack").value<QObject *>();
        QTRY_VERIFY(stack->property("currentItem").value<QObject *>());
        QObject *page = stack->property("currentItem").value<QObject *>();
        QTRY_COMPARE(page->objectName(), QStringLiteral("dictionarySettings"));
        DictionaryControl *control = page->findChild<DictionaryControl *>();
        QVERIFY(control);
        const QString caldBefore = m_dictionary->corpusRoot();
        const QString oedBefore = m_dictionary->oedSource();
        const bool readyBefore = m_dictionary->isReady();
        QTemporaryDir folder;
        const QString notOed = folder.filePath(QStringLiteral("notes.txt"));
        QFile file(notOed);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a dictionary");
        file.close();
        control->openOedUrl(QUrl::fromLocalFile(notOed));
        QVERIFY(!control->oedError().isEmpty());
        QQuickItem *message = page->findChild<QQuickItem *>(QStringLiteral("oedError"));
        QVERIFY(message);
        QTRY_VERIFY(message->isVisible());
        QCOMPARE(m_dictionary->oedSource(), oedBefore);
        QCOMPARE(m_dictionary->corpusRoot(), caldBefore);
        QCOMPARE(m_dictionary->isReady(), readyBefore);
        QVERIFY(noModalDialogs(m_window));
        QVERIFY(noModalDialogs(window));
        // A CALD3 folder that is not one likewise.
        control->openCorpusUrl(QUrl::fromLocalFile(folder.path()));
        QVERIFY(!control->caldError().isEmpty());
        QTRY_VERIFY(page->findChild<QQuickItem *>(QStringLiteral("caldError"))->isVisible());
        QCOMPARE(m_dictionary->corpusRoot(), caldBefore);
        QVERIFY(noModalDialogs(window));
    }

    void corpusChangesClearOldResultsAndDocuments()
    {
        if (!m_dictionary->isReady()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for corpus switching");
        }
        Preferences preferences;
        const QString saved = preferences.corpusFolder();
        QVERIFY(open(QStringLiteral("000645710")));
        const auto old = controller()->document();
        // An invalid choice leaves the current dictionary and preference intact.
        QTemporaryDir invalid;
        m_dictionary->openCorpus(invalid.path());
        QVERIFY(!m_dictionary->errorMessage().isEmpty());
        QVERIFY(m_dictionary->isReady());
        QCOMPARE(preferences.corpusFolder(), saved);
        QCOMPARE(controller()->document(), old);

        // Reopening a valid corpus invalidates pending work, results and
        // documents, even if its entries happen to have the same IDs. The
        // history is kept: each page names its source, and one of a source
        // that is no longer configured does not open.
        const QStringList history = controller()->historyTitles();
        QVERIFY(!history.isEmpty());
        QVERIFY(m_dictionary->openCorpusWithIndex(qEnvironmentVariable("CALD_TEST_CORPUS"), qEnvironmentVariable("CALD_TEST_INDEX")));
        QVERIFY(controller()->entryId().isEmpty());
        QVERIFY(controller()->cachedEntries().isEmpty());
        QCOMPARE(controller()->historyTitles(), history);
        QVERIFY(!controller()->document());
        QQuickItem *lookup = m_window->findChild<QQuickItem *>(QStringLiteral("lookupPage"));
        QVERIFY(lookup);
        QVERIFY(lookup->property("searchText").toString().isEmpty());
        QVERIFY(!lookup->property("showingResults").toBool());
    }

    void appearanceChangesRebuildTheEntryLive()
    {
        if (!m_dictionary->isReady()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for appearance changes");
        }
        Preferences preferences;
        preferences.setColorScheme(1);
        QTRY_VERIFY(QGuiApplication::palette().window().color().lightness() > 128);
        QVERIFY(open(QStringLiteral("000645710")));
        QTRY_COMPARE(controller()->document()->laidOut, int(controller()->document()->paragraphs.size()));
        const auto light = controller()->document();
        const QColor lightText = controller()->property("textColor").value<QColor>();
        preferences.setColorScheme(2);
        QTRY_VERIFY(QGuiApplication::palette().window().color().lightness() < 128);
        QTRY_VERIFY(!controller()->isLoading() && controller()->document() != light);
        QTRY_VERIFY(controller()->property("textColor").value<QColor>() != lightText);
        QCOMPARE(controller()->entryId(), QStringLiteral("000645710"));
        const auto dark = controller()->document();
        preferences.setColorScheme(1);
        QTRY_VERIFY(QGuiApplication::palette().window().color().lightness() > 128);
        QTRY_VERIFY(!controller()->isLoading() && controller()->document() != dark);
        QTRY_COMPARE(controller()->property("textColor").value<QColor>(), lightText);
    }

    void rebuildCanBeCancelledWhileLookupStaysUsable()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for rebuilding");
        }
        const QString cache = cald::cacheFolder();
        QVERIFY(QDir().mkpath(cache));
        QVERIFY(QFile::copy(index, cald::indexPath(cache, cald::metadataIdentity(corpus))));
        m_dictionary->openCorpus(corpus);
        QTRY_VERIFY_WITH_TIMEOUT(m_dictionary->isReady(), 10000);
        const auto previous = m_dictionary->index();
        QVERIFY(QMetaObject::invokeMethod(m_window, "openSettings", Q_ARG(QString, QStringLiteral("index"))));
        QTRY_VERIFY(settingsWindow());
        QObject *rebuild = settingsWindow()->findChild<QObject *>(QStringLiteral("rebuildIndexSetting"));
        QVERIFY(rebuild);
        QTRY_VERIFY(rebuild->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(rebuild, "clicked"));
        QTRY_VERIFY(m_dictionary->isRebuilding());
        QVERIFY(m_dictionary->isReady());
        QVERIFY(open(QStringLiteral("000645710")));
        QCOMPARE(controller()->title(), QStringLiteral("run"));
        QTRY_VERIFY(m_dictionary->progress() > 0);
        m_dictionary->cancel();
        QTRY_VERIFY_WITH_TIMEOUT(!m_dictionary->isRebuilding(), 10000);
        QVERIFY(m_dictionary->isReady());
        QCOMPARE(m_dictionary->index(), previous);
        QCOMPARE(controller()->title(), QStringLiteral("run"));
    }
};

int main(int argc, char *argv[])
{
    const bool probe = argc == 2 && qstrcmp(argv[1], "--preferences-probe") == 0;
    QTemporaryDir config;
    QTemporaryDir cache;
    QTemporaryDir data;
    if (!probe) {
        qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
        qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
        qputenv("XDG_CACHE_HOME", cache.path().toLocal8Bit());
        qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    }
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    if (probe) {
        Preferences preferences;
        const QByteArray json = QJsonDocument(snapshot(preferences)).toJson(QJsonDocument::Compact);
        fwrite(json.constData(), 1, size_t(json.size()), stdout);
        return 0;
    }
    PreferencesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_preferences.moc"
