#include "oed.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

#include <atomic>
#include <mutex>
#include <vector>

#include "application.h"
#include "corpuserror.h"
#include "corpuslocation.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entrylinks.h"
#include "entryview.h"
#include "framemeter.h"
#include "indexmanager.h"
#include "lexicon.h"
#include "oed2index.h"
#include "oed2source.h"
#include "queryengine.h"
#include "searchindex.h"
#include "searchmodel.h"
#include "system.h"
#include "wordlistmodel.h"

namespace bench {

namespace {

QTextStream &err()
{
    static QTextStream stream(stderr);
    return stream;
}

void printLine(const QJsonObject &object)
{
    QTextStream(stdout) << QJsonDocument(object).toJson(QJsonDocument::Compact) << '\n';
}

void settle(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
}

double since(qint64 start, qint64 end)
{
    return double(end - start) / 1e6;
}

}

int runOedChild(const QString &source, const QString &indexFile, const QString &corpus, int samples)
{
    Dictionary dictionary(nullptr);
    if (!corpus.isEmpty()) {
        const QString caldIndex = cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(cald::corpusRoot(corpus)));
        if (!dictionary.openCorpusWithIndex(corpus, caldIndex)) {
            err() << dictionary.errorMessage() << '\n';
            return 5;
        }
    }
    if (!dictionary.openOedWithIndex(source, indexFile)) {
        err() << dictionary.errorMessage() << '\n';
        return 5;
    }
    dictionary.switchTo(Dictionary::Kind::Oed2);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import io.gabriels.cald3.services
        Window {
            width: 1000; height: 700; visible: true; color: "white"
            Flickable {
                id: flick
                objectName: "flick"
                anchors.fill: parent
                contentWidth: width
                EntryView { id: view; objectName: "entry"; width: flick.width; height: implicitHeight
                            viewportTop: flick.contentY; viewportHeight: flick.height }
            }
            EntryController { objectName: "controller"; view: view; flickable: flick }
        })", QUrl());
    std::unique_ptr<QObject> root(component.create());
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    auto *view = window ? window->findChild<EntryView *>(QStringLiteral("entry")) : nullptr;
    auto *controller = root ? root->findChild<EntryController *>(QStringLiteral("controller")) : nullptr;
    auto *flick = root ? root->findChild<QQuickItem *>(QStringLiteral("flick")) : nullptr;
    if (!view || !controller || !flick) {
        err() << component.errorString() << '\n';
        return 6;
    }
    FrameMeter meter(window);
    meter.waitForFrameShowing([window] { return window->isExposed(); });
    settle(300);
    const auto backend = dictionary.backend(Dictionary::Kind::Oed2);
    const auto index = backend->index();
    const auto lexicon = backend->lexicon();
    const cald::QueryEngine queries(*index);

    // Lookup: the largest words and a fixed sample of headwords, each opened
    // at its first result's sense.
    QStringList words{QStringLiteral("set"), QStringLiteral("run"), QStringLiteral("take"), QStringLiteral("go"), QStringLiteral("stand")};
    const qint64 rows = lexicon->count();
    for (int i = 0; i < 40; ++i) {
        const QString label = index->string(index->oedEntries()[lexicon->entryOf(lexicon->rowAt(rows * i / 40 + 17))].label);
        words.append(label.section(QStringLiteral(", "), 0, 0));
    }
    QJsonArray lookups;
    QJsonArray lookupWords;
    for (const QString &word : words) {
        const qint64 start = bootTimeNs();
        QString entryId;
        QString focus;
        dictionary.lookup().submit(cald::LookupThread::Search, [index, word](const cald::LookupThread::Cancelled &cancelled) {
            return std::any(cald::QueryEngine(*index).search(word, cald::index::OedForms, 1, cancelled));
        }, [&](std::any result, std::exception_ptr error) {
            const auto found = error ? std::vector<cald::SearchResult>() : std::any_cast<std::vector<cald::SearchResult>>(result);
            if (found.empty()) {
                entryId = QStringLiteral("-");
                return;
            }
            entryId = index->string(index->entries()[found.front().entry].id);
            focus = index->string(index->records(cald::index::OedForms)[found.front().record].sourceId);
            controller->open(entryId, focus, focus, focus);
        });
        const qint64 shown = meter.waitForFrameShowing([&] {
            return !entryId.isEmpty() && entryId != u"-" && view->entryId() == entryId && !controller->isLoading();
        }, 10000);
        if (entryId == u"-") {
            continue;
        }
        if (shown < 0) {
            err() << "oed lookup " << word << " did not show " << entryId << '\n';
            return 7;
        }
        lookups.append(since(start, shown));
        lookupWords.append(word);
    }

    // The largest entries at their last sense, then their head.
    QJsonArray largest;
    for (const QString &word : {QStringLiteral("set"), QStringLiteral("run"), QStringLiteral("take"), QStringLiteral("go"), QStringLiteral("stand")}) {
        quint32 biggest = cald::index::NoEntry;
        for (const auto &result : lexicon->headwordResults(word)) {
            if (biggest == cald::index::NoEntry || index->oedEntries()[result.entry].length > index->oedEntries()[biggest].length) {
                biggest = result.entry;
            }
        }
        if (biggest == cald::index::NoEntry) {
            continue;
        }
        const auto &record = index->oedEntries()[biggest];
        for (int repeat = 0; repeat < qMax(1, samples / 5); ++repeat) {
            for (const QString &focus : {cald::oed2SenseId(biggest, record.senseCount), QString()}) {
                controller->clear();
                settle(50);
                const qint64 start = bootTimeNs();
                controller->open(cald::oed2EntryId(biggest), focus, focus, focus);
                const qint64 shown = meter.waitForFrameShowing([&] {
                    return view->entryId() == cald::oed2EntryId(biggest) && !controller->isLoading();
                }, 10000);
                if (shown < 0) {
                    return 8;
                }
                largest.append(since(start, shown));
            }
        }
    }

    // A lookup after a pause in typing: the word list's prefetch of what Enter
    // would open starts after 120 ms on the same lookup thread, so the query
    // may arrive while it is still building.
    QJsonArray paused;
    QJsonArray pausedDetail;
    for (const QString &word : {QStringLiteral("set"), QStringLiteral("run"), QStringLiteral("take"), QStringLiteral("go"), QStringLiteral("stand")}) {
        for (const int pause : {130, 200, 300}) {
            controller->clear();
            QMetaObject::invokeMethod(controller, "styleChanged"); // drops the documents held ready
            settle(100);
            controller->prefetchLookup(word);
            settle(pause);
            const qint64 start = bootTimeNs();
            QString entryId;
            dictionary.lookup().submit(cald::LookupThread::Search, [index, word](const cald::LookupThread::Cancelled &cancelled) {
                return std::any(cald::QueryEngine(*index).search(word, cald::index::OedForms, 1, cancelled));
            }, [&](std::any result, std::exception_ptr error) {
                const auto found = error ? std::vector<cald::SearchResult>() : std::any_cast<std::vector<cald::SearchResult>>(result);
                if (found.empty()) {
                    entryId = QStringLiteral("-");
                    return;
                }
                entryId = index->string(index->entries()[found.front().entry].id);
                const QString focus = index->string(index->records(cald::index::OedForms)[found.front().record].sourceId);
                controller->open(entryId, focus, focus, focus);
            });
            const qint64 shown = meter.waitForFrameShowing([&] {
                return !entryId.isEmpty() && entryId != u"-" && view->entryId() == entryId && !controller->isLoading();
            }, 10000);
            if (shown < 0) {
                err() << "oed paused lookup " << word << " did not show\n";
                return 7;
            }
            paused.append(since(start, shown));
            pausedDetail.append(QJsonObject{{QStringLiteral("word"), word}, {QStringLiteral("pause_ms"), pause}, {QStringLiteral("ms"), since(start, shown)}});
        }
    }

    // Scroll the whole of "set v.¹" (once its rest is laid out).
    QJsonArray scroll;
    {
        const auto results = lexicon->headwordResults(QStringLiteral("set"));
        quint32 set = results.empty() ? 0 : results.front().entry;
        for (const auto &result : results) {
            if (index->oedEntries()[result.entry].length > index->oedEntries()[set].length) {
                set = result.entry;
            }
        }
        controller->open(cald::oed2EntryId(set));
        meter.waitForFrameShowing([&] { return view->entryId() == cald::oed2EntryId(set) && !controller->isLoading(); }, 10000);
        QElapsedTimer rest;
        rest.start();
        while (rest.elapsed() < 10000 && (!controller->document() || controller->document()->partial
                                          || controller->document()->laidOut < int(controller->document()->paragraphs.size()))) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        // Wheel steps every 16 ms through the whole entry, as for CALD3's
        // longest entry; each presented frame is timed.
        view->forceActiveFocus();
        const qreal range = flick->property("contentHeight").toReal() - flick->height();
        const int distance = qMax(32, int(range / 600));
        auto previous = std::make_shared<std::atomic<qint64>>(0);
        auto frames = std::make_shared<std::vector<double>>();
        auto lock = std::make_shared<std::mutex>();
        QObject observations;
        QObject::connect(window, &QQuickWindow::frameSwapped, &observations, [previous, frames, lock] {
            const qint64 now = bootTimeNs();
            std::lock_guard guard(*lock);
            if (previous->load() > 0) {
                frames->push_back(double(now - previous->load()) / 1e6);
            }
            previous->store(now);
        }, Qt::DirectConnection);
        // Each presented frame moves the content one step further (as a
        // continuous scroll would), so an interval is the cost of a frame,
        // not of a timer. This bare Flickable does not take wheel events as
        // the window's does.
        QEventLoop scrolling;
        int ticks = 0;
        QTimer limit;
        limit.setSingleShot(true);
        QObject::connect(&limit, &QTimer::timeout, &scrolling, &QEventLoop::quit);
        QObject::connect(window, &QQuickWindow::frameSwapped, &scrolling, [&] {
            if (flick->property("contentY").toReal() >= range - 2 || ++ticks >= 1200) {
                scrolling.quit();
                return;
            }
            flick->setProperty("contentY", qMin(range, flick->property("contentY").toReal() + distance));
        }, Qt::QueuedConnection);
        flick->setProperty("contentY", distance);
        limit.start(60000);
        scrolling.exec();
        QObject::disconnect(window, &QQuickWindow::frameSwapped, &scrolling, nullptr);
        QObject::disconnect(window, &QQuickWindow::frameSwapped, &observations, nullptr);
        std::lock_guard guard(*lock);
        for (double frame : *frames) {
            scroll.append(frame);
        }
    }

    // Navigation: the first resolved cross-reference of some entries, then
    // Back and Forward.
    QJsonArray navigation;
    for (const QString &word : {QStringLiteral("acceptably"), QStringLiteral("amphibia"), QStringLiteral("momus"), QStringLiteral("ampere"),
                                QStringLiteral("anchor"), QStringLiteral("dragon")}) {
        const auto results = lexicon->headwordResults(word);
        if (results.empty()) {
            continue;
        }
        const QString entryId = cald::oed2EntryId(results.front().entry);
        controller->open(entryId);
        meter.waitForFrameShowing([&] { return view->entryId() == entryId && !controller->isLoading(); }, 10000);
        const auto document = controller->document();
        if (!document || document->links.empty()) {
            continue;
        }
        const cald::EntryLink link = cald::parseEntryLink(document->links.front().href);
        qint64 start = bootTimeNs();
        controller->activateLink(document->links.front().href);
        qint64 shown = meter.waitForFrameShowing([&] { return view->entryId() == link.target && !controller->isLoading(); }, 10000);
        if (shown > 0) navigation.append(since(start, shown));
        start = bootTimeNs();
        controller->back();
        shown = meter.waitForFrameShowing([&] { return view->entryId() == entryId && !controller->isLoading(); }, 10000);
        if (shown > 0) navigation.append(since(start, shown));
        start = bootTimeNs();
        controller->forward();
        shown = meter.waitForFrameShowing([&] { return view->entryId() == link.target && !controller->isLoading(); }, 10000);
        if (shown > 0) navigation.append(since(start, shown));
    }

    // Back across dictionaries: a CALD3 entry, then an OED2 one, then Back.
    QJsonArray crossBack;
    if (dictionary.backend(Dictionary::Kind::Cald3)) {
        for (const auto &[cald, oed] : {std::pair{QStringLiteral("000645710"), QStringLiteral("set")}, std::pair{QStringLiteral("000319186"), QStringLiteral("run")}}) {
            dictionary.switchTo(Dictionary::Kind::Cald3);
            controller->open(cald);
            meter.waitForFrameShowing([&] { return view->entryId() == cald && !controller->isLoading(); }, 10000);
            const auto results = lexicon->headwordResults(oed);
            if (results.empty()) {
                continue;
            }
            const QString target = cald::oed2EntryId(results.front().entry);
            controller->openIn(int(Dictionary::Kind::Oed2), target);
            meter.waitForFrameShowing([&] { return view->entryId() == target && !controller->isLoading(); }, 10000);
            const qint64 start = bootTimeNs();
            controller->back();
            const qint64 shown = meter.waitForFrameShowing([&] {
                return dictionary.activeKind() == Dictionary::Kind::Cald3 && view->entryId() == cald && !controller->isLoading();
            }, 10000);
            if (shown > 0) crossBack.append(since(start, shown));
        }
        dictionary.switchTo(Dictionary::Kind::Oed2);
    }

    // Typing: each keystroke of a headword to its word-list position.
    QJsonArray typing;
    WordListModel words2;
    for (const QString &word : {QStringLiteral("encyclopaedia"), QStringLiteral("amphitheatre"), QStringLiteral("quizzical"), QStringLiteral("zymurgy"),
                                QStringLiteral("aeon"), QStringLiteral("set piece")}) {
        for (qsizetype n = 1; n <= word.size(); ++n) {
            const qint64 start = bootTimeNs();
            words2.positionFor(word.left(n));
            typing.append(since(start, bootTimeNs()));
        }
    }

    // Engine times.
    auto timed = [&](const QString &query, cald::index::SearchCollection collection, size_t limit) {
        const qint64 start = bootTimeNs();
        try {
            queries.search(query, collection, limit);
        } catch (const cald::QueryError &) {
        }
        return since(start, bootTimeNs());
    };
    QJsonArray plain;
    QJsonArray wildcard;
    QJsonArray wildcardComplete;
    QJsonArray fullText;
    for (int repeat = 0; repeat < qMax(1, samples / 5); ++repeat) {
        for (const QString &word : words) {
            plain.append(timed(word, cald::index::OedForms, 0));
        }
        for (const QString &query : {QStringLiteral("*ometer"), QStringLiteral("un*ness"), QStringLiteral("encyclop*"), QStringLiteral("?ristocrat"),
                                     QStringLiteral("set | run")}) {
            wildcard.append(timed(query, cald::index::OedForms, 50));
            wildcardComplete.append(timed(query, cald::index::OedForms, 0));
        }
        for (const QString &query : {QStringLiteral("Momus"), QStringLiteral("\"land speculations\""), QStringLiteral("acceptably"),
                                     QStringLiteral("phlogiston"), QStringLiteral("the")}) {
            fullText.append(timed(query, cald::index::OedText, 50));
        }
    }
    printLine({{QStringLiteral("oed_lookup_ms"), lookups},
               {QStringLiteral("oed_lookup_words"), lookupWords},
               {QStringLiteral("oed_entry_largest_ms"), largest},
               {QStringLiteral("oed_lookup_paused_ms"), paused},
               {QStringLiteral("oed_lookup_paused_detail"), pausedDetail},
               {QStringLiteral("oed_scroll_frame_ms"), scroll},
               {QStringLiteral("oed_navigation_ms"), navigation},
               {QStringLiteral("oed_cross_back_ms"), crossBack},
               {QStringLiteral("oed_typing_ms"), typing},
               {QStringLiteral("oed_query_ms"), plain},
               {QStringLiteral("oed_query_wildcard_ms"), wildcard},
               {QStringLiteral("oed_wildcard_complete_ms"), wildcardComplete},
               {QStringLiteral("oed_full_text_ms"), fullText}});
    return 0;
}

int runOedLaunchChild(const QString &source, const QString &indexFile, const QString &query)
{
    QTemporaryDir cache;
    try {
        const cald::Oed2Location location = cald::locateOed2(source);
        const QByteArray identity = cald::oed2MetadataIdentity(location);
        const QString index = indexFile.isEmpty() ? cald::oed2IndexPath(cald::cacheFolder(), identity) : QFileInfo(indexFile).absoluteFilePath();
        cald::SearchIndex::open(index, indexFile.isEmpty() ? identity : QByteArray(), false, cald::index::IndexKind::Oed2);
        // The private cache refers to the reviewed index; nothing is built.
        if (!cache.isValid() || !QDir().mkpath(cache.path() + QStringLiteral("/cald3"))
            || !QFile::link(index, cald::oed2IndexPath(cache.path() + QStringLiteral("/cald3"), identity))) {
            return 5;
        }
        qputenv("XDG_CACHE_HOME", cache.path().toLocal8Bit());
    } catch (const std::exception &failure) {
        err() << failure.what() << '\n';
        return 5;
    }
    Dictionary dictionary(nullptr);
    cald::app::openDictionaries(dictionary, QString(), source);
    QQmlApplicationEngine engine;
    QQuickWindow *window = cald::app::loadMainWindow(engine);
    if (!window) {
        return 3;
    }
    auto *lookup = window->findChild<QQuickItem *>(QStringLiteral("lookupPage"));
    auto *field = lookup ? lookup->property("field").value<QQuickItem *>() : nullptr;
    auto *controller = window->findChild<EntryController *>(QStringLiteral("entryController"));
    auto *view = window->findChild<EntryView *>(QStringLiteral("entryView"));
    auto *results = lookup ? qobject_cast<SearchModel *>(lookup->property("results").value<QObject *>()) : nullptr;
    if (!field || !controller || !view || !results) {
        return 6;
    }
    FrameMeter meter(window);
    const qint64 shown = meter.waitForFrameShowing([&] {
        return window->isExposed() && dictionary.isReady() && dictionary.activeKind() == Dictionary::Kind::Oed2 && field->isVisible()
            && field->hasActiveFocus();
    }, 10000);
    if (shown < 0) {
        return 4;
    }
    const qint64 input = bootTimeNs();
    // As in the CALD3 launch child: when each stage of the lookup arrives.
    QJsonArray phases;
    QObject observations;
    const auto phase = [&](const QString &name) {
        phases.append(QJsonObject{{QStringLiteral("phase"), name}, {QStringLiteral("ms"), since(input, bootTimeNs())}});
    };
    QObject::connect(results, &SearchModel::finished, &observations, [&] { phase(QStringLiteral("results")); });
    QObject::connect(controller, &EntryController::opened, &observations, [&] { phase(QStringLiteral("entry")); });
    for (const QChar character : query) {
        QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(character));
        QKeyEvent release(QEvent::KeyRelease, 0, Qt::NoModifier, QString(character));
        QCoreApplication::sendEvent(window, &press);
        QCoreApplication::sendEvent(window, &release);
    }
    phase(QStringLiteral("typed"));
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &enter);
    QCoreApplication::sendEvent(window, &release);
    phase(QStringLiteral("submitted"));
    const qint64 opened = meter.waitForFrameShowing([&] {
        const auto first = results->result(0);
        return !results->isSearching() && results->query() == query && results->rowCount() > 0 && !controller->isLoading()
            && view->entryId() == first.value(QStringLiteral("entryId")).toString();
    }, 10000);
    if (opened < 0) {
        return 8;
    }
    printLine({{QStringLiteral("oed_launch_ms"), since(processStartNs(), shown)},
               {QStringLiteral("oed_first_lookup_ms"), since(input, opened)},
               {QStringLiteral("query"), query}, {QStringLiteral("lookup_phases"), phases}});
    return 0;
}

}
