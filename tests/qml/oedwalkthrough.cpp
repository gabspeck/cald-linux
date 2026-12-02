// The spec scenarios with both dictionaries in the running window, on the
// supplied CALD3 folder and OED2 disc. Writes a screenshot per step and a JSON
// summary for docs/acceptance.md; not part of the default test run.
//
//   oedwalkthrough CALD3_FOLDER OED2_SOURCE OUTPUT_FOLDER
//
// The walkthrough moves OED2_SOURCE away (to OED2_SOURCE.away) to make the
// source unreachable, and moves it back: give it a copy of the disc image,
// not the original. The dictionary keeps the canonical path, so moving a
// symbolic link to the disc would leave the disc reachable.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

#include "application.h"
#include "corpuslocation.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "indexmanager.h"
#include "lexicon.h"
#include "oed2index.h"
#include "oed2source.h"
#include "personallibrary.h"
#include "searchindex.h"

namespace {

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

}

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", (config.path() + QStringLiteral("/data")).toLocal8Bit());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    const QStringList args = app.arguments();
    if (args.size() != 4) {
        out() << "usage: oedwalkthrough CALD3_FOLDER OED2_SOURCE OUTPUT_FOLDER\n";
        return 64;
    }
    const QString corpus = args.at(1);
    const QString oed = args.at(2);
    const QString folder = args.at(3);
    QDir().mkpath(folder);

    Dictionary dictionary(nullptr);
    const QString caldIndex = cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(cald::corpusRoot(corpus)));
    const QString oedIndex = cald::oed2IndexPath(cald::cacheFolder(), cald::oed2MetadataIdentity(cald::locateOed2(oed)));
    if (!dictionary.openCorpusWithIndex(corpus, caldIndex) || !dictionary.openOedWithIndex(oed, oedIndex)) {
        out() << "cannot open: " << dictionary.errorMessage() << '\n';
        return 66;
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = cald::app::loadMainWindow(engine);
    if (!window) {
        return 1;
    }
    window->resize(1300, 850);
    QTest::qWaitForWindowExposed(window);
    auto *controller = window->findChild<EntryController *>(QStringLiteral("entryController"));
    auto *lookup = window->findChild<QQuickItem *>(QStringLiteral("lookupPage"));
    QJsonArray steps;
    int failures = 0;
    auto shot = [&](const QString &name) {
        QTest::qWait(200);
        window->grabWindow().save(folder + u'/' + name + QStringLiteral(".png"));
    };
    auto step = [&](const QString &name, bool ok, const QJsonObject &details = {}) {
        QJsonObject row = details;
        row.insert(QStringLiteral("step"), name);
        row.insert(QStringLiteral("ok"), ok);
        steps.append(row);
        failures += ok ? 0 : 1;
        shot(name);
    };
    auto trigger = [&](const char *name) {
        QObject *action = window->findChild<QObject *>(QString::fromLatin1(name));
        return action && QMetaObject::invokeMethod(action, "trigger");
    };
    auto waitShown = [&](const std::function<bool()> &condition, int ms = 15000) {
        return QTest::qWaitFor([&] { return condition() && !controller->isLoading(); }, ms);
    };
    auto lookUp = [&](const QString &text) {
        QMetaObject::invokeMethod(window, "lookUp", Q_ARG(QString, text));
    };
    QElapsedTimer timer;
    auto flick = [&] { return controller->flickable(); };

    // 1. Switch and return.
    lookUp(QStringLiteral("run"));
    bool ok = waitShown([&] { return controller->title() == QStringLiteral("run"); });
    const QString caldRun = controller->entryId();
    QTest::qWaitFor([&] { return flick()->property("contentHeight").toReal() > 2000; }, 5000);
    flick()->setProperty("contentY", 900);
    step(QStringLiteral("01-cald3-run"), ok, {{QStringLiteral("entry"), caldRun}});
    timer.start();
    trigger("switchDictionary");
    ok = dictionary.activeKind() == Dictionary::Kind::Oed2 && window->title().contains(u"Oxford");
    step(QStringLiteral("02-switched-to-oed2"), ok, {{QStringLiteral("title"), window->title()}, {QStringLiteral("ms"), double(timer.elapsed())}});
    lookUp(QStringLiteral("acceptably"));
    ok = waitShown([&] { return controller->title().startsWith(u"acceptably"); });
    step(QStringLiteral("03-oed2-acceptably"), ok && controller->document()->plainText().contains(u"ækˈsɛptəblɪ"),
         {{QStringLiteral("title"), controller->title()}});
    timer.start();
    trigger("switchDictionary");
    ok = waitShown([&] { return dictionary.activeKind() == Dictionary::Kind::Cald3 && controller->entryId() == caldRun; })
        && QTest::qWaitFor([&] { return qAbs(flick()->property("contentY").toReal() - 900) < 1; }, 5000)
        && lookup->property("searchText").toString() == u"run";
    step(QStringLiteral("04-back-to-cald3-run"), ok, {{QStringLiteral("ms"), double(timer.elapsed())},
                                                      {QStringLiteral("scroll"), flick()->property("contentY").toReal()}});

    // 2. A mixed list.
    PersonalLibrary *library = PersonalLibrary::instance();
    auto settled = [&] { return QTest::qWaitFor([&] { return library->available() && !library->busy(); }, 10000); };
    settled();
    library->createList(QStringLiteral("Walkthrough"));
    settled();
    library->addEntry(caldRun, QString());
    settled();
    trigger("switchDictionary");
    lookUp(QStringLiteral("set"));
    waitShown([&] { return controller->title().startsWith(u"set"); });
    const auto oedIndexFile = dictionary.backend(Dictionary::Kind::Oed2)->index();
    const auto set = dictionary.backend(Dictionary::Kind::Oed2)->lexicon()->headwordResults(QStringLiteral("set"));
    quint32 setVerb = set.front().entry;
    for (const auto &result : set) {
        if (oedIndexFile->oedEntries()[result.entry].length > oedIndexFile->oedEntries()[setVerb].length) setVerb = result.entry;
    }
    library->addEntry(cald::oed2EntryId(setVerb), cald::oed2SenseId(setVerb, 3));
    settled();
    QMetaObject::invokeMethod(window, "showLists", Q_ARG(int, 0));
    ok = library->entries()->rowCount() == 2 && library->entries()->row(0).value(QStringLiteral("dictionaryLabel")) == QStringLiteral("CALD3")
        && library->entries()->row(1).value(QStringLiteral("dictionaryLabel")) == QStringLiteral("OED2");
    step(QStringLiteral("05-mixed-list"), ok, {{QStringLiteral("rows"), library->entries()->rowCount()}});

    // 3. Back across dictionaries: an OED2 list item from CALD3, then Back.
    QMetaObject::invokeMethod(window, "hideLists");
    trigger("switchDictionary");
    waitShown([&] { return controller->entryId() == caldRun; });
    library->setSelectedRow(1);
    timer.start();
    library->openEntry();
    ok = waitShown([&] { return dictionary.activeKind() == Dictionary::Kind::Oed2 && controller->entryId() == cald::oed2EntryId(setVerb); });
    step(QStringLiteral("06-open-oed2-item-from-cald3"), ok && controller->focusId() == cald::oed2SenseId(setVerb, 3),
         {{QStringLiteral("ms"), double(timer.elapsed())}, {QStringLiteral("focus"), controller->focusId()}});
    timer.start();
    controller->back();
    ok = waitShown([&] { return dictionary.activeKind() == Dictionary::Kind::Cald3 && controller->entryId() == caldRun; });
    step(QStringLiteral("07-back-to-cald3"), ok, {{QStringLiteral("ms"), double(timer.elapsed())}});

    // 4. The largest entry, at its head and at its last sense.
    trigger("switchDictionary");
    const auto &record = oedIndexFile->oedEntries()[setVerb];
    timer.start();
    // As a list item or search result opens it: focus, context and target.
    const QString lastSenseId = cald::oed2SenseId(setVerb, record.senseCount);
    controller->open(cald::oed2EntryId(setVerb), lastSenseId, lastSenseId, lastSenseId);
    ok = waitShown([&] { return controller->entryId() == cald::oed2EntryId(setVerb) && controller->focusId() == lastSenseId; })
        && controller->view()->elementRect(lastSenseId).intersects(QRectF(0, flick()->property("contentY").toReal(), 1e9, flick()->height()));
    const qint64 lastSense = timer.elapsed();
    step(QStringLiteral("08-set-last-sense"), ok, {{QStringLiteral("ms"), double(lastSense)}, {QStringLiteral("senses"), qint64(record.senseCount)}});
    QTest::qWaitFor([&] { return controller->document() && !controller->document()->partial; }, 15000);
    step(QStringLiteral("09-set-whole"), controller->document() && !controller->document()->partial,
         {{QStringLiteral("paragraphs"), qint64(controller->document()->paragraphs.size())}});

    // 5. Full text.
    lookup->setProperty("fullText", true);
    lookUp(QStringLiteral("Momus"));
    ok = waitShown([&] { return controller->document() && !controller->document()->highlights.empty(); });
    step(QStringLiteral("10-full-text-momus"), ok, {{QStringLiteral("entry"), controller->title()},
                                                    {QStringLiteral("highlights"), qint64(controller->document()->highlights.size())}});
    lookup->setProperty("fullText", false);

    // 6. An unreachable source.
    trigger("switchDictionary");
    waitShown([&] { return dictionary.activeKind() == Dictionary::Kind::Cald3; });
    QMetaObject::invokeMethod(window, "showLists", Q_ARG(int, 0));
    const QString away = oed + QStringLiteral(".away");
    QFile::rename(oed, away);
    library->setSelectedRow(1);
    library->openEntry();
    QMetaObject::invokeMethod(window, "hideLists");
    auto *message = window->findChild<QQuickItem *>(QStringLiteral("entryError"));
    ok = QTest::qWaitFor([&] { return controller->sourceMissing() && message && message->isVisible(); }, 5000)
        && dictionary.activeKind() == Dictionary::Kind::Cald3 && library->entries()->rowCount() == 2;
    step(QStringLiteral("11-unreachable-oed2"), ok, {{QStringLiteral("message"), controller->errorMessage()}});
    QFile::rename(away, oed);

    // The About page.
    QMetaObject::invokeMethod(window, "openSettings", Q_ARG(QString, QStringLiteral("about")));
    QTest::qWait(800);
    QObject *configuration = window->findChild<QObject *>(QStringLiteral("configuration"));
    if (auto *settings = qobject_cast<QQuickWindow *>(configuration->property("configViewItem").value<QObject *>())) {
        settings->resize(900, 1400); // the whole page, down to the OED2 acknowledgment
        QTest::qWait(500);
        settings->grabWindow().save(folder + QStringLiteral("/12-about.png"));
        settings->close();
    }
    steps.append(QJsonObject{{QStringLiteral("step"), QStringLiteral("12-about")}, {QStringLiteral("ok"), dictionary.oedDiscVersion() == u"1.13"},
                             {QStringLiteral("version"), dictionary.oedDiscVersion()}});

    out() << QJsonDocument(QJsonObject{{QStringLiteral("steps"), steps}, {QStringLiteral("failures"), failures}}).toJson();
    return failures == 0 ? 0 : 1;
}
