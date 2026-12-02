#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QQmlComponent>
#include <QKeyEvent>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>

#include <QAudioDevice>
#include <QAudioOutput>
#include <QMediaDevices>

#include "application.h"
#include "audioplayer.h"
#include "compressedcolumn.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "corpus.h"
#include "entrydocument.h"
#include "entrylinks.h"
#include "entryview.h"
#include "lookupthread.h"
#include "memory.h"
#include "oed.h"
#include "command.h"
#include "interactions.h"
#include "validation.h"
#include "corpuserror.h"
#include "corpuslocation.h"
#include "indexmanager.h"
#include "queryengine.h"
#include "searchindex.h"
#include "searchmodel.h"
#include "framemeter.h"
#include "report.h"
#include "system.h"
#include "tier.h"
#include "workload.h"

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

// Launch the real asynchronous startup path, then inject the first query
// immediately after a frame has presented the focused, usable search field.
int runLaunchChild(const QString &corpusRoot, const QString &indexFile, const QString &query)
{
    QTemporaryDir cache;
    QString root;
    QStringList originals;
    try {
        root = cald::corpusRoot(corpusRoot);
        const auto files = cald::originalFiles(root);
        const auto identity = cald::metadataIdentity(files);
        const QString source = indexFile.isEmpty() ? cald::indexPath(cald::cacheFolder(), identity) : QFileInfo(indexFile).absoluteFilePath();
        cald::SearchIndex::open(source, identity); // never benchmark an index build
        // --index uses the normal asynchronous cache-opening path too. The
        // private cache references the reviewed index without replacing it.
        if (!cache.isValid() || !QDir().mkpath(cache.path() + QStringLiteral("/cald3"))
            || !QFile::link(source, cald::indexPath(cache.path() + QStringLiteral("/cald3"), identity))) return 5;
        qputenv("XDG_CACHE_HOME", cache.path().toLocal8Bit());
        for (const auto &file : files) originals.append(QDir(root).filePath(file.relativePath));
    } catch (const std::exception &failure) {
        err() << failure.what() << '\n';
        return 5;
    }
    bench::OriginalFileMonitor monitor(originals);
    const qint64 bytesBefore = bench::storageReadBytes();
    const qint64 callsBefore = bench::readCallBytes();
    Dictionary dictionary(nullptr);
    dictionary.openCorpus(root);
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
    if (!field || !controller || !view || !results) return 6;
    bench::FrameMeter meter(window);
    QJsonObject io;
    const qint64 shown = meter.waitForFrameShowing([&] {
        return window->isExposed() && dictionary.isReady() && field->isVisible() && field->isEnabled() && field->hasActiveFocus();
    }, 5000, [&] {
        // Capture on the actual presentation boundary, before processing
        // history restoration or injecting any lookup input.
        const qint64 bytes = bench::storageReadBytes();
        const qint64 calls = bench::readCallBytes();
        const QStringList opened = monitor.openedFiles();
        io = {{QStringLiteral("storage_read_bytes"), bytes - bytesBefore}, {QStringLiteral("read_call_bytes"), calls - callsBefore},
              {QStringLiteral("original_files_opened"), QJsonArray::fromStringList(opened)},
              {QStringLiteral("original_io_verified"), monitor.error().isEmpty() && bytesBefore >= 0 && callsBefore >= 0 && bytes >= 0 && calls >= 0},
              {QStringLiteral("io_error"), monitor.error()}};
    });
    if (shown < 0) {
        return 4;
    }
    const qint64 input = bench::bootTimeNs();
    QJsonArray phases;
    QObject observations;
    const auto phase = [&](const QString &name) {
        phases.append(QJsonObject{{QStringLiteral("phase"), name}, {QStringLiteral("ms"), double(bench::bootTimeNs() - input) / 1e6}});
    };
    QObject::connect(results, &SearchModel::finished, &observations, [&] { phase(QStringLiteral("results")); });
    QObject::connect(controller, &EntryController::opened, &observations, [&] { phase(QStringLiteral("entry")); });
    QObject::connect(controller, &EntryController::historyChanged, &observations, [&] { phase(QStringLiteral("history")); });
    QObject::connect(controller, &EntryController::loadingChanged, &observations, [&] { phase(QStringLiteral("loading")); });
    QObject::connect(controller, &EntryController::styleChanged, &observations, [&] { phase(QStringLiteral("style")); });
    for (const QChar character : query) {
        QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(character));
        QKeyEvent release(QEvent::KeyRelease, 0, Qt::NoModifier, QString(character));
        QCoreApplication::sendEvent(window, &press);
        QCoreApplication::sendEvent(window, &release);
    }
    if (field->property("text").toString() != query) return 7;
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &enter);
    QCoreApplication::sendEvent(window, &release);
    const qint64 opened = meter.waitForFrameShowing([&] {
        const auto first = results->result(0);
        return !results->isSearching() && results->query() == query && results->rowCount() > 0 && !controller->isLoading()
            && view->entryId() == first.value(QStringLiteral("entryId")).toString()
            && controller->focusId() == first.value(QStringLiteral("focus")).toString();
    });
    if (opened < 0) return 8;
    io.insert(QStringLiteral("launch_ms"), double(shown - bench::processStartNs()) / 1e6);
    io.insert(QStringLiteral("first_lookup_ms"), double(opened - input) / 1e6);
    io.insert(QStringLiteral("query"), query);
    io.insert(QStringLiteral("entry_id"), view->entryId());
    io.insert(QStringLiteral("lookup_phases"), phases);
    io.insert(QStringLiteral("result_count"), results->rowCount());
    if (auto *list = window->findChild<QQuickItem *>(QStringLiteral("resultList"))) {
        io.insert(QStringLiteral("result_list_height"), list->height());
        if (auto *content = list->property("contentItem").value<QQuickItem *>())
            io.insert(QStringLiteral("result_delegate_count"), content->childItems().size());
    }
    printLine(io);
    return 0;
}

// Child: evaluate every benchmark query once against the index, timing each.
int runQueriesChild(const QString &indexPath)
{
    std::unique_ptr<cald::SearchIndex> index;
    try {
        index = cald::SearchIndex::open(indexPath);
    } catch (const cald::IndexError &error) {
        err() << error.message() << '\n';
        return 5;
    }
    QFile file(QStringLiteral(CALD3_SOURCE_DIR "/tests/data/search-golden.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return 6;
    }
    const QJsonArray queries = QJsonDocument::fromJson(file.readAll()).object().value(u"queries").toArray();
    const cald::QueryEngine engine(*index);
    QJsonArray plain;
    QJsonArray wildcard;
    for (const QJsonValue &value : queries) {
        const QString query = value[u"query"].toString();
        const QString collection = value[u"collection"].toString();
        const auto search = collection == u"as" ? cald::index::Advanced : collection == u"st" ? cald::index::Smart : cald::index::Dictionary;
        QElapsedTimer timer;
        timer.start();
        try {
            engine.search(query, search);
        } catch (const cald::QueryError &) {
            // malformed queries are timed too: the error is the result
        }
        const double ms = double(timer.nsecsElapsed()) / 1e6;
        (query.contains(u'*') || query.contains(u'?') ? wildcard : plain).append(ms);
    }
    printLine({{QStringLiteral("plain_ms"), plain}, {QStringLiteral("wildcard_ms"), wildcard}});
    return 0;
}

// Child: open the five largest entries in an EntryView, each from a cold
// block cache, timing request to the first frame that shows it.
int runEntriesChild(const QString &corpusRoot, int repeats)
{
    std::unique_ptr<cald::Corpus> corpus;
    try {
        corpus = std::make_unique<cald::Corpus>(corpusRoot);
        // As in the application: paths resolve through the index.
        corpus->setIndex(std::shared_ptr<const cald::SearchIndex>(
            cald::SearchIndex::open(cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(corpus->root())))));
    } catch (const cald::CorpusError &error) {
        err() << error.message() << '\n';
        return 5;
    } catch (const cald::IndexError &error) {
        err() << error.message() << '\n';
        return 5;
    }
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import io.gabriels.cald3.services
        Window {
            width: 1000; height: 700; visible: true; color: "white"
            Flickable {
                id: flick
                anchors.fill: parent
                contentWidth: width
                contentHeight: view.implicitHeight
                EntryView {
                    id: view
                    objectName: "entry"
                    width: flick.width
                    height: implicitHeight
                    viewportTop: flick.contentY
                    viewportHeight: flick.height
                }
            }
        })", QUrl());
    std::unique_ptr<QObject> root(component.create());
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    auto *view = window ? window->findChild<EntryView *>(QStringLiteral("entry")) : nullptr;
    if (!view) {
        err() << component.errorString() << '\n';
        return 6;
    }
    bench::FrameMeter meter(window);
    meter.waitForFrameShowing([window] { return window->isExposed(); });
    EntryView::preloadIcons(QGuiApplication::font(), window->effectiveDevicePixelRatio()); // as after the first frame

    cald::EntryStyle style;
    style.font = QGuiApplication::font();
    style.text = Qt::black;
    style.muted = QColor(0x55, 0x55, 0x55);
    style.accent = QColor(0xac, 0x6b, 0x24);
    style.link = QColor(0x00, 0x6d, 0x62);
    style.width = window->width();
    cald::LookupThread lookup;
    QThread *gui = QThread::currentThread();
    // As at application startup: warm fonts and shaping on the lookup thread.
    std::atomic<bool> warmed = false;
    lookup.submit(1, [style](const cald::LookupThread::Cancelled &) {
        cald::warmTextLayout(style);
        return std::any();
    }, [&warmed](std::any, std::exception_ptr) { warmed = true; });
    while (!warmed) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    QElapsedTimer settle;
    settle.start();
    while (settle.elapsed() < 300) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QJsonArray samples;
    for (int repeat = 0; repeat < repeats; ++repeat) {
        for (const char *id : {"000319186", "000311998", "000140895", "000598707", "000645710"}) {
            const QString entry = QString::fromLatin1(id);
            const QString path = cald::idPath(entry);
            std::shared_ptr<cald::EntryDocument> built;
            const qint64 start = bench::bootTimeNs();
            const qreal firstPart = window->height() * 2;
            lookup.submit(0, [&corpus, path, style, firstPart](const cald::LookupThread::Cancelled &) {
                cald::BlockCache::clearThread(); // each open starts from compressed data
                std::shared_ptr<cald::EntryDocument> document = cald::buildEntryDocument(*corpus, path, style);
                cald::layoutParagraphs(*document, firstPart); // what the first screens need
                return std::any(document);
            }, [&built, view](std::any result, std::exception_ptr error) {
                if (error) {
                    try {
                        std::rethrow_exception(error);
                    } catch (const cald::CorpusError &e) {
                        err() << e.message() << '\n';
                    } catch (const std::exception &e) {
                        err() << e.what() << '\n';
                    }
                    return;
                }
                built = std::any_cast<std::shared_ptr<cald::EntryDocument>>(result);
                view->setDocument(built);
            });
            const qint64 shown = meter.waitForFrameShowing([&] { return view->entryId() == entry; }, 10000);
            if (shown < 0 || !built) {
                err() << "entry " << entry << (built ? " was built but no frame showed it" : " was not built") << "; view shows \""
                      << view->entryId() << "\", rendered \"" << view->renderedEntryId() << "\", exposed " << window->isExposed()
                      << ", frames rendered " << meter.framesRendered() << '\n';
                return 7;
            }
            // The rest of the entry, laid out after it is shown.
            const int firstLaidOut = built->laidOut;
            bool complete = false;
            const std::shared_ptr<const cald::EntryDocument> readOnly = built;
            lookup.submit(0, [readOnly](const cald::LookupThread::Cancelled &) {
                return std::any(std::make_shared<cald::ParagraphLayouts>(
                    cald::layoutRange(*readOnly, readOnly->laidOut, int(readOnly->paragraphs.size()))));
            }, [&complete, &built, view](std::any result, std::exception_ptr) {
                cald::attachLayouts(*built, std::move(*std::any_cast<std::shared_ptr<cald::ParagraphLayouts>>(result)));
                view->documentGrew();
                complete = true;
            });
            while (!complete) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            }
            const qint64 finished = bench::bootTimeNs();
            samples.append(QJsonObject{{QStringLiteral("entry"), entry},
                                       {QStringLiteral("total_ms"), double(shown - start) / 1e6},
                                       {QStringLiteral("build_ms"), double(built->buildNs) / 1e6},
                                       {QStringLiteral("layout_ms"), double(built->layoutNs) / 1e6},
                                       {QStringLiteral("first_paragraphs"), firstLaidOut},
                                       {QStringLiteral("paragraphs"), qint64(built->paragraphs.size())},
                                       {QStringLiteral("complete_ms"), double(finished - start) / 1e6}});
        }
    }
    printLine({{QStringLiteral("entries"), samples}});
    return 0;
}

// Child: look up each benchmark query as the application does (search on
// the lookup thread, open the first result at its sense) and time query to
// the first frame showing that entry.
int runLookupsChild(const QString &corpusRoot)
{
    Dictionary dictionary(nullptr);
    if (!dictionary.openCorpusWithIndex(corpusRoot, cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(cald::corpusRoot(corpusRoot))))) {
        err() << dictionary.errorMessage() << '\n';
        return 5;
    }
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import io.gabriels.cald3.services
        Window {
            width: 1000; height: 700; visible: true; color: "white"
            Flickable {
                id: flick
                anchors.fill: parent
                contentWidth: width
                EntryView {
                    id: view
                    objectName: "entry"
                    width: flick.width
                    height: implicitHeight
                    viewportTop: flick.contentY
                    viewportHeight: flick.height
                }
            }
            EntryController { objectName: "controller"; view: view; flickable: flick }
        })", QUrl());
    std::unique_ptr<QObject> root(component.create());
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    auto *view = window ? window->findChild<EntryView *>(QStringLiteral("entry")) : nullptr;
    auto *controller = root ? root->findChild<EntryController *>(QStringLiteral("controller")) : nullptr;
    if (!view || !controller) {
        err() << component.errorString() << '\n';
        return 6;
    }
    bench::FrameMeter meter(window);
    meter.waitForFrameShowing([window] { return window->isExposed(); });
    EntryView::preloadIcons(QGuiApplication::font(), window->effectiveDevicePixelRatio()); // as after the first frame
    // Let the startup warm-up finish, as it would before a user types.
    QElapsedTimer settle;
    settle.start();
    while (settle.elapsed() < 300) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }

    // The largest entries and words sampled from the golden query set.
    QStringList queries{QStringLiteral("get"), QStringLiteral("set"), QStringLiteral("run"), QStringLiteral("go"), QStringLiteral("take"),
                        QStringLiteral("put"), QStringLiteral("come"), QStringLiteral("turn"), QStringLiteral("do"), QStringLiteral("make")};
    QFile golden(QStringLiteral(CALD3_SOURCE_DIR "/tests/data/search-golden.json"));
    if (golden.open(QIODevice::ReadOnly)) {
        int taken = 0;
        for (const QJsonValue &value : QJsonDocument::fromJson(golden.readAll()).object().value(u"queries").toArray()) {
            if (value[u"class"].toString() == u"word" && value[u"collection"].toString() == u"fs" && !value[u"row_deltas"].toArray().isEmpty()
                && taken++ % 10 == 0) {
                queries.append(value[u"query"].toString());
            }
        }
    }
    const std::shared_ptr<const cald::SearchIndex> index = dictionary.index();
    QJsonArray samples;
    for (const QString &query : queries) {
        QString entryId;
        const qint64 start = bench::bootTimeNs();
        dictionary.lookup().submit(cald::LookupThread::Search, [index, query](const cald::LookupThread::Cancelled &cancelled) {
            return std::any(cald::QueryEngine(*index).search(query, cald::index::Dictionary, 1, cancelled));
        }, [&](std::any result, std::exception_ptr error) {
            const auto results = error ? std::vector<cald::SearchResult>() : std::any_cast<std::vector<cald::SearchResult>>(result);
            if (results.empty()) {
                entryId = QStringLiteral("-");
                return;
            }
            const cald::index::ArlRecord &record = index->records(cald::index::Dictionary)[results.front().record];
            entryId = index->string(index->entries()[results.front().entry].id);
            controller->open(entryId, index->string(record.sourceId), index->string(record.context), index->string(record.highlight));
        });
        const qint64 shown = meter.waitForFrameShowing([&] { return !entryId.isEmpty() && entryId != u"-" && view->entryId() == entryId && !controller->isLoading(); }, 10000);
        if (entryId == u"-") {
            continue; // no results: nothing to show
        }
        if (shown < 0) {
            err() << "lookup " << query << " did not show " << entryId << '\n';
            return 7;
        }
        samples.append(QJsonObject{{QStringLiteral("query"), query}, {QStringLiteral("total_ms"), double(shown - start) / 1e6}});
    }
    printLine({{QStringLiteral("lookups"), samples}});
    return 0;
}

// Child: activate pronunciations as the entry's buttons do and time each
// activation to the first decoded audio delivered to the output. Every
// second activation follows another within 30 ms, as in quick UK-then-US
// clicks, and is timed from the second one.
int runAudioChild(const QString &corpusRoot)
{
    Dictionary dictionary(nullptr);
    if (!dictionary.openCorpusWithIndex(corpusRoot, cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(cald::corpusRoot(corpusRoot))))) {
        err() << dictionary.errorMessage() << '\n';
        return 5;
    }
    if (QMediaDevices::audioOutputs().isEmpty()) {
        err() << "no audio output device\n";
        return 6;
    }
    AudioPlayer player(nullptr);
    player.warmUp(); // as after the application's first frame
    player.output()->setMuted(true);
    QList<std::pair<QString, QString>> clips; // variant, path
    cald::EntryStyle style;
    style.font = QGuiApplication::font();
    for (const char *id : {"000645710", "000319186", "000311998", "000000900", "000049512"}) {
        const auto document = cald::buildEntryDocument(*dictionary.corpus(), cald::idPath(QString::fromLatin1(id)), style);
        int taken = 0;
        for (const auto &recording : document->recordings) {
            if (taken++ < 4) clips.append({recording.variant, recording.path});
        }
    }
    QElapsedTimer settle;
    settle.start();
    while (settle.elapsed() < 300) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QJsonArray samples;
    for (qsizetype i = 0; i < clips.size(); ++i) {
        const bool quick = i % 2 == 1;
        if (quick) {
            player.play(clips[i - 1].second, clips[i - 1].first);
            QElapsedTimer gap;
            gap.start();
            while (gap.elapsed() < 30) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
        bool heard = false;
        QObject receiver;
        QObject::connect(&player, &AudioPlayer::audible, &receiver, [&] { heard = true; });
        const qint64 start = bench::bootTimeNs();
        player.play(clips[i].second, clips[i].first);
        QElapsedTimer limit;
        limit.start();
        while (!heard && limit.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 5);
        }
        const qint64 end = bench::bootTimeNs();
        if (!heard || player.path() != clips[i].second) {
            err() << "clip " << clips[i].second << " was not heard: " << player.errorMessage() << '\n';
            return 7;
        }
        samples.append(QJsonObject{{QStringLiteral("clip"), clips[i].second}, {QStringLiteral("after_other"), quick},
                                   {QStringLiteral("total_ms"), double(end - start) / 1e6}});
        player.stop();
    }
    printLine({{QStringLiteral("clips"), samples}});
    return 0;
}

// Child: follow entry links in the largest entries, then go Back and
// Forward, timing each to the frame showing the destination.
int runNavigationChild(const QString &corpusRoot)
{
    Dictionary dictionary(nullptr);
    if (!dictionary.openCorpusWithIndex(corpusRoot, cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(cald::corpusRoot(corpusRoot))))) {
        err() << dictionary.errorMessage() << '\n';
        return 5;
    }
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import io.gabriels.cald3.services
        Window {
            width: 1000; height: 700; visible: true; color: "white"
            Flickable {
                id: flick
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
    if (!view || !controller) {
        return 6;
    }
    bench::FrameMeter meter(window);
    meter.waitForFrameShowing([window] { return window->isExposed(); });
    EntryView::preloadIcons(QGuiApplication::font(), window->effectiveDevicePixelRatio()); // as after the first frame
    QElapsedTimer settle;
    settle.start();
    while (settle.elapsed() < 300) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QJsonArray samples;
    auto timed = [&](const std::function<void()> &action, const QString &expected) {
        const qint64 start = bench::bootTimeNs();
        action();
        const qint64 shown = meter.waitForFrameShowing([&] { return view->entryId() == expected && !controller->isLoading(); }, 10000);
        if (shown >= 0) {
            samples.append(double(shown - start) / 1e6);
        }
        return shown >= 0;
    };
    for (const char *id : {"000319186", "000311998", "000140895", "000598707", "000645710", "000763064"}) {
        const QString entry = QString::fromLatin1(id);
        if (!timed([&] { controller->open(entry); }, entry)) {
            return 7;
        }
        QElapsedTimer wait;
        wait.start();
        while (controller->document()->laidOut < int(controller->document()->paragraphs.size()) && wait.elapsed() < 10000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
        // The last entry link of the entry: usually far down, never cached.
        QString target;
        QString href;
        for (const auto &link : controller->document()->links) {
            if (link.href.startsWith(u"cald:entry/")) {
                href = link.href;
                target = cald::parseEntryLink(link.href).target;
            }
        }
        if (href.isEmpty() || target == entry) {
            continue;
        }
        if (!timed([&] { controller->activateLink(href); }, target) || !timed([&] { controller->back(); }, entry)
            || !timed([&] { controller->forward(); }, target)) {
            return 7;
        }
    }
    printLine({{QStringLiteral("navigation_ms"), samples}});
    return 0;
}

// Child: type ten-letter words into the real main window at 15 characters
// per second; time each keystroke to the frame with the word list on it.
int runTypingChild(const QString &corpusRoot)
{
    Dictionary dictionary(nullptr);
    if (!dictionary.openCorpusWithIndex(corpusRoot, cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(cald::corpusRoot(corpusRoot))))) {
        err() << dictionary.errorMessage() << '\n';
        return 5;
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = cald::app::loadMainWindow(engine);
    if (!window) {
        return 6;
    }
    QObject *lookup = window->findChild<QObject *>(QStringLiteral("lookupPage"));
    auto *field = lookup ? lookup->property("field").value<QQuickItem *>() : nullptr;
    auto *list = window->findChild<QQuickItem *>(QStringLiteral("wordList"));
    if (!field || !list) {
        return 6;
    }
    QObject *words = list->property("model").value<QObject *>();
    bench::FrameMeter meter(window);
    meter.waitForFrameShowing([window] { return window->isExposed(); });
    QElapsedTimer settle;
    settle.start();
    while (settle.elapsed() < 300) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QJsonArray samples;
    QStringList dropped;
    for (const QString &word : {QStringLiteral("abominable"), QStringLiteral("dictionary"), QStringLiteral("background"), QStringLiteral("experience")}) {
        field->forceActiveFocus();
        field->setProperty("text", QString());
        for (qsizetype i = 0; i < word.size(); ++i) {
            const QString prefix = word.left(i + 1);
            int expected = -1;
            QMetaObject::invokeMethod(words, "positionFor", Q_RETURN_ARG(int, expected), Q_ARG(QString, prefix));
            const qint64 start = bench::bootTimeNs();
            const auto key = Qt::Key(Qt::Key_A + (word.at(i).toUpper().unicode() - 'A'));
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, QString(word.at(i)));
            QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, QString(word.at(i)));
            QCoreApplication::sendEvent(window, &press);
            QCoreApplication::sendEvent(window, &release);
            const qint64 shown = meter.waitForFrameShowing([&] { return list->property("currentIndex").toInt() == expected; }, 2000);
            if (shown < 0) {
                err() << "typing " << prefix << " did not position the word list\n";
                return 7;
            }
            samples.append(double(shown - start) / 1e6);
            // 15 characters per second: the next key 66.7 ms after this one.
            while (bench::bootTimeNs() - start < 66'700'000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
            }
        }
        if (field->property("text").toString() != word) {
            dropped.append(word + QStringLiteral(" typed as ") + field->property("text").toString());
        }
    }
    printLine({{QStringLiteral("typing_ms"), samples}, {QStringLiteral("dropped"), QJsonArray::fromStringList(dropped)}});
    return 0;
}

int runCalibrateChild()
{
    printLine({{QStringLiteral("workload_ms"), double(bench::runCalibrationWorkload()) / 1e6}});
    return 0;
}

// Runs one measurement child and returns its JSON line, or an empty object.
QJsonObject runChild(const QString &kind, const QList<int> &cpus, const bench::Throttle &throttle, const QStringList &extra = {})
{
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.remove(QString::fromLatin1(bench::ThrottleEnv));
    if (throttle.enabled()) {
        environment.insert(QString::fromLatin1(bench::ThrottleEnv), QStringLiteral("%1 %2").arg(throttle.quotaUs).arg(throttle.periodUs));
    }
    child.setProcessEnvironment(environment);
    // Affinity is set between fork and exec, so the child's first thread
    // already runs on the tier's cores.
    child.setChildProcessModifier([cpus] { bench::setAffinity(cpus); });
    const QStringList args = QStringList{QStringLiteral("--child"), kind} + extra;
    if (kind == u"command") child.start(QStringLiteral("dbus-run-session"), QStringList{
        QStringLiteral("--config-file=" CALD3_SOURCE_DIR "/tests/data/session-bus.conf"), QStringLiteral("--"), QCoreApplication::applicationFilePath()} + args);
    else child.start(QCoreApplication::applicationFilePath(), args);
    const int limit = kind == u"memory" ? 180000 : kind == u"oed" || kind == u"oed-memory" ? 900000 : 60000;
    if (!child.waitForFinished(limit) || child.exitCode() != 0) {
        err() << kind << " child failed with exit code " << child.exitCode() << '\n';
        return {};
    }
    return QJsonDocument::fromJson(child.readAllStandardOutput().trimmed()).object();
}

QJsonObject readManifest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object().value(u"files").toObject();
}

// Reasons the corpus does not match the supplied distribution.
QStringList corpusProblems(const QString &corpus, const QJsonObject &files)
{
    if (corpus.isEmpty() || !QFileInfo(corpus).isDir()) {
        return {QStringLiteral("no corpus selected (use --corpus or CALD_CORPUS)")};
    }
    if (files.isEmpty()) {
        return {QStringLiteral("cannot read the corpus manifest")};
    }
    qsizetype missing = 0;
    for (auto it = files.begin(); it != files.end(); ++it) {
        const QFileInfo info(QDir(corpus).filePath(it.key()));
        if (!info.isFile() || info.size() != it.value().toObject().value(u"size").toInteger()) {
            ++missing;
        }
    }
    if (missing > 0) {
        return {QStringLiteral("partial corpus: %1 of %2 original files missing or changed").arg(missing).arg(files.size())};
    }
    return {};
}

QString calibrationPath(const bench::Tier &tier)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/calibration-%1.json").arg(tier.name);
}

// A stored calibration is reused for a week on the same host CPU.
bench::Calibration loadCalibration(const bench::Tier &tier, const bench::HostCpu &host)
{
    QFile file(calibrationPath(tier));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    const QDateTime date = QDateTime::fromString(json.value(u"date").toString(), Qt::ISODate);
    if (json.value(u"host_cpu").toString() != host.model || !date.isValid() || date.daysTo(QDateTime::currentDateTimeUtc()) > 7
        || json.value(u"period_us").toInt() != tier.periodUs) {
        return {};
    }
    bench::Calibration calibration;
    calibration.json = json;
    calibration.throttle = {json.value(u"quota_us").toInt(), json.value(u"period_us").toInt()};
    return calibration;
}

}

int main(int argc, char *argv[])
{
    // Before anything starts threads: a measurement child in a tier throttles
    // each of its threads, starting with this one.
    bench::startThrottler(bench::throttleFromEnvironment());

    // Replayed navigation must never replace the user's reading history or
    // preferences. Keep the index/calibration cache, but isolate personal data.
    QTemporaryDir personal;
    if (!personal.isValid()) {
        return 74;
    }
    qputenv("XDG_DATA_HOME", (personal.path() + QStringLiteral("/data")).toLocal8Bit());
    qputenv("XDG_CONFIG_HOME", (personal.path() + QStringLiteral("/config")).toLocal8Bit());
    qputenv("XDG_STATE_HOME", (personal.path() + QStringLiteral("/state")).toLocal8Bit());

    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("cald-bench"));
    cald::app::applyIconTheme(); // as the application does

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Measures the responsiveness budgets against the full corpus"));
    parser.addHelpOption();
    const QCommandLineOption corpusOption(QStringLiteral("corpus"), QStringLiteral("Original CALD3 folder"), QStringLiteral("dir"),
                                          qEnvironmentVariable("CALD_CORPUS"));
    const QCommandLineOption manifestOption(QStringLiteral("manifest"), QStringLiteral("Manifest of the supplied distribution"),
                                            QStringLiteral("file"), QStringLiteral(CALD3_SOURCE_DIR "/docs/original-manifest.json"));
    const QCommandLineOption tierOption(QStringLiteral("tier"), QStringLiteral("Emulate a hardware tier: reference or minimum"),
                                        QStringLiteral("name"));
    const QCommandLineOption recalibrateOption(QStringLiteral("recalibrate"), QStringLiteral("Calibrate the tier even if a recent calibration exists"));
    const QCommandLineOption calibrateOnlyOption(QStringLiteral("calibrate-only"), QStringLiteral("Calibrate the tier and exit"));
    const QCommandLineOption coldOption(QStringLiteral("cold"), QStringLiteral("Drop the corpus from the page cache before each sample"));
    const QCommandLineOption samplesOption(QStringLiteral("samples"), QStringLiteral("Samples per measurement"), QStringLiteral("n"),
                                           QStringLiteral("10"));
    const QCommandLineOption budgetOption(QStringLiteral("budget"), QStringLiteral("Override a budget, for example launch=500"),
                                          QStringLiteral("name=ms"));
    const QCommandLineOption outputOption(QStringLiteral("output"), QStringLiteral("Write the JSON report here instead of stdout"),
                                          QStringLiteral("file"));
    const QCommandLineOption measureOption(QStringLiteral("measure"), QStringLiteral("Run only this latency measurement (repeatable; not a full acceptance run)"), QStringLiteral("name"));
    const QCommandLineOption indexOption(QStringLiteral("index"), QStringLiteral("Search index to measure (default: the application's cached index)"),
                                         QStringLiteral("file"));
    const QCommandLineOption childOption(QStringLiteral("child"), QStringLiteral("Internal: run one measurement"), QStringLiteral("kind"));
    const QCommandLineOption oedOption(QStringLiteral("oed"), QStringLiteral("OED2 disc image, mounted disc or OED2.DAT, for the oed_ budgets"),
                                       QStringLiteral("path"), qEnvironmentVariable("CALD_OED"));
    const QCommandLineOption oedIndexOption(QStringLiteral("oed-index"), QStringLiteral("OED2 search index (default: the application's cached index)"),
                                            QStringLiteral("file"));
    const QCommandLineOption firstQueryOption(QStringLiteral("first-query"), QStringLiteral("First query for a launch measurement child"),
                                              QStringLiteral("word"), QStringLiteral("get"));
    parser.addOptions({corpusOption, manifestOption, tierOption, recalibrateOption, calibrateOnlyOption, coldOption, samplesOption,
                       budgetOption, outputOption, measureOption, indexOption, childOption, firstQueryOption, oedOption, oedIndexOption});
    parser.process(app);

    if (parser.isSet(childOption)) {
        const QString kind = parser.value(childOption);
        if (kind == u"calibrate") {
            return runCalibrateChild();
        }
        if (kind == u"navigation") {
            return runNavigationChild(parser.value(corpusOption));
        }
        if (kind == u"typing") {
            return runTypingChild(parser.value(corpusOption));
        }
        if (kind == u"lookups") {
            return runLookupsChild(parser.value(corpusOption));
        }
        if (kind == u"memory") {
            cald::app::setupApplication(app);
            return bench::runMemoryChild(parser.value(corpusOption), parser.value(indexOption));
        }
        if (kind == u"command") {
            cald::app::setupApplication(app);
            return bench::runCommandChild(parser.value(corpusOption), parser.value(indexOption), qMax(1, parser.value(samplesOption).toInt()));
        }
        if (kind == u"interactions") {
            cald::app::setupApplication(app);
            return bench::runInteractionsChild(app, parser.value(corpusOption), parser.value(indexOption), qMax(1, parser.value(samplesOption).toInt()));
        }
        if (kind == u"audio") {
            return runAudioChild(parser.value(corpusOption));
        }
        if (kind == u"entries") {
            return runEntriesChild(parser.value(corpusOption), qMax(1, parser.value(samplesOption).toInt()));
        }
        if (kind == u"queries") {
            return runQueriesChild(parser.value(indexOption));
        }
        if (kind == u"oed") {
            cald::app::setupApplication(app);
            return bench::runOedChild(parser.value(oedOption), parser.value(oedIndexOption), parser.value(corpusOption),
                                      qMax(1, parser.value(samplesOption).toInt()));
        }
        if (kind == u"oed-memory") {
            cald::app::setupApplication(app);
            return bench::runOedMemoryChild(parser.value(corpusOption), parser.value(oedOption), parser.value(oedIndexOption));
        }
        if (kind == u"oed-launch") {
            cald::app::setupApplication(app);
            return bench::runOedLaunchChild(parser.value(oedOption), parser.value(oedIndexOption), parser.value(firstQueryOption));
        }
        if (kind == u"launch") {
            cald::app::setupApplication(app);
            return runLaunchChild(parser.value(corpusOption), parser.value(indexOption), parser.value(firstQueryOption));
        }
        return 64;
    }

    bench::Report report;
    report.completeSuite = !parser.isSet(measureOption);
    const bench::Tier *tier = nullptr;
    QList<int> cpus;
    bench::Throttle throttle;
    if (parser.isSet(tierOption)) {
        tier = bench::findTier(parser.value(tierOption));
        if (!tier) {
            err() << "Unknown tier " << parser.value(tierOption) << "; use reference or minimum\n";
            return 64;
        }
        if (qgetenv(bench::ScopeEnv) != tier->name.toUtf8()) {
            err() << bench::execInTierScope(*tier, QCoreApplication::arguments()) << '\n';
            return 69;
        }
        QString error;
        if (!bench::prepareThreadedScope(&error)) {
            err() << error << '\n';
            return 69;
        }
        const bench::HostCpu host = bench::hostCpu();
        bench::Calibration calibration;
        if (!parser.isSet(recalibrateOption) && !parser.isSet(calibrateOnlyOption)) {
            calibration = loadCalibration(*tier, host);
        }
        if (calibration.json.isEmpty()) {
            err() << "Calibrating tier " << tier->name << "…\n";
            calibration = bench::calibrate(*tier, host, [](const QList<int> &on, const bench::Throttle &limit) {
                return runChild(QStringLiteral("calibrate"), on, limit).value(u"workload_ms").toDouble(-1);
            });
            bench::cleanThreadedScope();
            if (!calibration.error.isEmpty()) {
                err() << "Calibration failed: " << calibration.error << '\n';
                return 70;
            }
            QFile out(calibrationPath(*tier));
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                out.write(QJsonDocument(calibration.json).toJson());
            }
        }
        err() << "Tier " << tier->name << ": quota " << calibration.throttle.quotaUs << "/" << calibration.throttle.periodUs
              << " us per thread, workload " << calibration.json.value(u"workload_verified_ms").toDouble() << " ms (target "
              << calibration.json.value(u"workload_target_ms").toDouble() << " ms)\n";
        if (parser.isSet(calibrateOnlyOption)) {
            QTextStream(stdout) << QJsonDocument(calibration.json).toJson();
            return 0;
        }
        report.tier = tier->name;
        report.calibration = calibration.json;
        cpus = tier->cpus;
        throttle = calibration.throttle;
    } else {
        report.notComparable << QStringLiteral("unconstrained: not run inside a calibrated hardware tier");
    }

    const QString corpus = parser.value(corpusOption);
    const QJsonObject manifest = readManifest(parser.value(manifestOption));
    report.notComparable << corpusProblems(corpus, manifest);
    // The index the application would use for this corpus, unless given.
    QString indexFile = parser.value(indexOption);
    QString indexProblem;
    try {
        const QByteArray identity = cald::metadataIdentity(cald::corpusRoot(corpus));
        if (indexFile.isEmpty()) {
            indexFile = cald::indexPath(cald::cacheFolder(), identity);
        }
        cald::SearchIndex::open(indexFile, identity);
    } catch (const cald::CorpusError &error) {
        indexProblem = error.message();
    } catch (const cald::IndexError &error) {
        indexProblem = error.message();
    }
    if (!indexProblem.isEmpty()) {
        report.notComparable << QStringLiteral("no current search index (run cald-tool build-index): %1").arg(indexProblem);
    }
    report.cache = parser.isSet(coldOption) ? QStringLiteral("cold") : QStringLiteral("warm");
    QStringList corpusFiles;
    for (auto it = manifest.begin(); it != manifest.end(); ++it) {
        corpusFiles.append(QDir(corpus).filePath(it.key()));
    }

    QHash<QString, double> overrides;
    for (const QString &value : parser.values(budgetOption)) {
        const auto parts = value.split(u'=');
        bool ok = false;
        const double ms = parts.size() == 2 ? parts.at(1).toDouble(&ok) : 0;
        if (!ok) {
            err() << "Invalid --budget " << value << '\n';
            return 64;
        }
        overrides.insert(parts.at(0), ms);
    }

    const double tierScale = tier && tier->name == u"minimum" ? 2.0 : 1.0;
    const int samples = qMax(1, parser.value(samplesOption).toInt());
    for (const QString &name : parser.values(measureOption)) {
        if (name == u"memory" || name == u"oed_memory") continue; // the memory gates, below
        if (std::none_of(bench::budgets().cbegin(), bench::budgets().cend(), [&name](const bench::Budget &budget) { return budget.name == name; })) {
            err() << "Unknown measurement " << name << '\n';
            return 64;
        }
    }
    // OED2: measured when the disc and its current index are there; otherwise
    // every oed_ budget is reported as not comparable.
    QString oedIndexFile;
    const QString oedProblem = bench::oedProblem(parser.value(oedOption), parser.value(oedIndexOption), &oedIndexFile);
    if (!oedProblem.isEmpty()) {
        report.notComparable << oedProblem;
    }
    QJsonObject oedLine;
    QJsonArray oedLaunches;
    const QStringList interactionNames{QStringLiteral("wildcard_first"), QStringLiteral("wildcard_complete"), QStringLiteral("scroll_frame"), QStringLiteral("interface_task")};
    QJsonObject interactions;
    const auto requested = parser.values(measureOption);
    if (indexProblem.isEmpty() && (!parser.isSet(measureOption) || std::any_of(interactionNames.cbegin(), interactionNames.cend(),
            [&requested](const QString &name) { return requested.contains(name); }))) {
        interactions = runChild(QStringLiteral("interactions"), cpus, throttle, {QStringLiteral("--corpus"), corpus,
            QStringLiteral("--index"), indexFile, QStringLiteral("--samples"), QString::number(samples)});
        report.interactionContext = interactions.value(QStringLiteral("context")).toObject();
    }
    for (const bench::Budget &budget : bench::budgets()) {
        if (parser.isSet(measureOption) && !parser.values(measureOption).contains(budget.name)) continue;
        bench::Result result;
        result.name = budget.name;
        const bool minimumTier = tier && tier->name == u"minimum";
        result.budgetMs = overrides.value(budget.name, minimumTier && budget.minimumMs > 0 ? budget.minimumMs : budget.referenceMs * tierScale);
        if (budget.name.startsWith(u"oed_")) {
            if (!oedProblem.isEmpty()) {
                result.notMeasured = oedProblem;
                report.results.append(result);
                continue;
            }
            const QStringList oedArguments{QStringLiteral("--oed"), parser.value(oedOption), QStringLiteral("--oed-index"), oedIndexFile};
            if (budget.name == u"oed_launch" || budget.name == u"oed_first_lookup") {
                if (oedLaunches.isEmpty()) {
                    const QStringList queries{QStringLiteral("set"), QStringLiteral("run"), QStringLiteral("acceptably"), QStringLiteral("momus"),
                                              QStringLiteral("dictionary")};
                    for (int i = 0; i < samples; ++i) {
                        const QJsonObject line = runChild(QStringLiteral("oed-launch"), cpus, throttle,
                            oedArguments + QStringList{QStringLiteral("--first-query"), queries.at(i % queries.size())});
                        if (!line.isEmpty()) oedLaunches.append(line);
                    }
                    report.oedLaunches = oedLaunches;
                }
                for (const QJsonValue &line : oedLaunches) result.samplesMs.append(line[budget.name + QStringLiteral("_ms")].toDouble());
                if (result.samplesMs.isEmpty()) result.failures.append(QStringLiteral("OED2 launch measurement child did not finish"));
            } else {
                if (oedLine.isEmpty()) {
                    QStringList arguments = oedArguments + QStringList{QStringLiteral("--samples"), QString::number(samples)};
                    if (indexProblem.isEmpty()) arguments << QStringLiteral("--corpus") << corpus;
                    oedLine = runChild(QStringLiteral("oed"), cpus, throttle, arguments);
                    if (oedLine.isEmpty()) oedLine.insert(QStringLiteral("failed"), true);
                }
                for (const QJsonValue &ms : oedLine.value(budget.name + QStringLiteral("_ms")).toArray()) result.samplesMs.append(ms.toDouble());
                if (budget.name == u"oed_scroll_frame") {
                    result.requiredPercentile = 0.99;
                    result.maximumMs = 50.0 * tierScale;
                    result.budgetMs = overrides.value(budget.name, bench::FrameIntervalTargetMs);
                }
                if (budget.name == u"oed_cross_back" && !indexProblem.isEmpty()) {
                    result.notMeasured = QStringLiteral("no CALD3 corpus and index: Back across dictionaries not measured");
                    report.notComparable << result.notMeasured;
                } else if (result.samplesMs.isEmpty()) {
                    result.failures.append(QStringLiteral("OED2 measurement child returned no samples"));
                }
            }
            report.results.append(result);
            continue;
        }
        if (interactionNames.contains(budget.name)) {
            for (const auto &value : interactions.value(budget.name + QStringLiteral("_ms")).toArray()) result.samplesMs.append(value.toDouble());
            if (result.samplesMs.isEmpty()) result.failures.append(QStringLiteral("Interaction measurement returned no samples"));
            if (budget.name == u"scroll_frame") {
                result.requiredPercentile = 0.99;
                result.maximumMs = 50.0 * tierScale;
                result.budgetMs = overrides.value(budget.name, bench::FrameIntervalTargetMs);
            }
        }
        // This desktop budget is fixed at 300 ms on both hardware tiers.
        if (budget.name == u"command") result.budgetMs = overrides.value(budget.name, 300.0);
        if (budget.name == u"command" && indexProblem.isEmpty()) {
            const auto measured = runChild(QStringLiteral("command"), cpus, throttle,
                {QStringLiteral("--corpus"), corpus, QStringLiteral("--index"), indexFile, QStringLiteral("--samples"), QString::number(samples)});
            for (const QJsonValue &value : measured.value(QStringLiteral("command_ms")).toArray()) result.samplesMs.append(value.toDouble());
            if (result.samplesMs.isEmpty()) result.failures.append(QStringLiteral("Command measurement returned no samples"));
        }
        if (budget.name == u"launch" && indexProblem.isEmpty()) {
            const QStringList queries{QStringLiteral("get"), QStringLiteral("set"), QStringLiteral("run"), QStringLiteral("dictionary"), QStringLiteral("abominable")};
            for (int i = 0; i < samples; ++i) {
                if (parser.isSet(coldOption)) {
                    bench::dropPageCache(corpusFiles + QStringList{indexFile});
                }
                const QJsonObject line = runChild(QStringLiteral("launch"), cpus, throttle,
                    {QStringLiteral("--corpus"), corpus, QStringLiteral("--index"), indexFile, QStringLiteral("--first-query"), queries.at(i % queries.size())});
                if (line.contains(u"launch_ms")) {
                    result.samplesMs.append(line.value(u"launch_ms").toDouble());
                    report.launches.append(line);
                    if (!line.value(u"original_io_verified").toBool() || !line.value(u"original_files_opened").toArray().isEmpty())
                        result.failures.append(QStringLiteral("Original-file contents were opened at launch, or monitoring failed"));
                } else {
                    result.failures.append(QStringLiteral("Launch measurement child did not finish"));
                }
            }
        }
        if (budget.name == u"first_lookup") {
            for (const auto &launch : report.launches) result.samplesMs.append(launch[u"first_lookup_ms"].toDouble());
        }
        if (budget.name == u"navigation" && indexProblem.isEmpty()) {
            for (int i = 0; i < qMax(1, samples / 5); ++i) {
                const QJsonObject line = runChild(QStringLiteral("navigation"), cpus, throttle, {QStringLiteral("--corpus"), corpus});
                for (const QJsonValue &ms : line.value(u"navigation_ms").toArray()) {
                    result.samplesMs.append(ms.toDouble());
                }
            }
        }
        if (budget.name == u"typing" && indexProblem.isEmpty()) {
            for (int i = 0; i < qMax(1, samples / 5); ++i) {
                const QJsonObject line = runChild(QStringLiteral("typing"), cpus, throttle, {QStringLiteral("--corpus"), corpus});
                for (const QJsonValue &ms : line.value(u"typing_ms").toArray()) {
                    result.samplesMs.append(ms.toDouble());
                }
                for (const QJsonValue &drop : line.value(u"dropped").toArray()) {
                    err() << "  dropped characters: " << drop.toString() << '\n';
                    result.samplesMs.append(1e9); // a dropped character fails the budget
                }
            }
        }
        if (budget.name == u"lookup" && indexProblem.isEmpty()) {
            for (int i = 0; i < qMax(1, samples / 5); ++i) {
                const QJsonObject line = runChild(QStringLiteral("lookups"), cpus, throttle, {QStringLiteral("--corpus"), corpus});
                double slowest = 0;
                QString slowestQuery;
                for (const QJsonValue &sample : line.value(u"lookups").toArray()) {
                    result.samplesMs.append(sample[u"total_ms"].toDouble());
                    if (sample[u"total_ms"].toDouble() > slowest) {
                        slowest = sample[u"total_ms"].toDouble();
                        slowestQuery = sample[u"query"].toString();
                    }
                }
                err() << "  slowest lookup: " << slowestQuery << " " << slowest << " ms\n";
            }
        }
        if (budget.name == u"audio" && indexProblem.isEmpty()) {
            for (int i = 0; i < qMax(1, samples / 5); ++i) {
                const QJsonObject line = runChild(QStringLiteral("audio"), cpus, throttle, {QStringLiteral("--corpus"), corpus});
                if (!line.contains(u"clips")) {
                    result.failures.append(QStringLiteral("Audio measurement child did not finish (no output device?)"));
                }
                for (const QJsonValue &sample : line.value(u"clips").toArray()) {
                    result.samplesMs.append(sample[u"total_ms"].toDouble());
                }
            }
        }
        if (budget.name == u"entry_largest") {
            const QJsonObject line = runChild(QStringLiteral("entries"), cpus, throttle,
                                              {QStringLiteral("--corpus"), corpus, QStringLiteral("--samples"), QString::number(qMax(1, samples / 2))});
            for (const QJsonValue &sample : line.value(u"entries").toArray()) {
                result.samplesMs.append(sample[u"total_ms"].toDouble());
                err() << "  " << sample[u"entry"].toString() << ": " << sample[u"total_ms"].toDouble() << " ms (build "
                      << sample[u"build_ms"].toDouble() << ", first layout " << sample[u"layout_ms"].toDouble() << " for "
                      << sample[u"first_paragraphs"].toInteger() << " of " << sample[u"paragraphs"].toInteger() << " paragraphs; complete in "
                      << sample[u"complete_ms"].toDouble() << " ms)\n";
            }
        }
        if (budget.name.startsWith(u"query")) {
            if (!indexProblem.isEmpty()) {
                continue; // nothing to measure; the report says why
            }
            for (int i = 0; i < qMax(1, samples / 5); ++i) {
                if (parser.isSet(coldOption)) {
                    bench::dropPageCache(corpusFiles + QStringList{indexFile});
                }
                const QJsonObject line = runChild(QStringLiteral("queries"), cpus, throttle, {QStringLiteral("--index"), indexFile});
                for (const QJsonValue &ms : line.value(budget.name == u"query" ? u"plain_ms" : u"wildcard_ms").toArray()) {
                    result.samplesMs.append(ms.toDouble());
                }
            }
        }
        report.results.append(result);
    }
    if (indexProblem.isEmpty() && (!parser.isSet(measureOption) || requested.contains(QStringLiteral("memory")))) {
        const QJsonObject measured = runChild(QStringLiteral("memory"), cpus, throttle,
            {QStringLiteral("--corpus"), corpus, QStringLiteral("--index"), indexFile});
        report.memory = measured.value(QStringLiteral("memory")).toObject();
        if (report.memory.isEmpty()) report.memory = {{QStringLiteral("passed"), false},
            {QStringLiteral("error"), QStringLiteral("Memory measurement child did not finish")}};
    }
    if (oedProblem.isEmpty() && (!parser.isSet(measureOption) || requested.contains(QStringLiteral("oed_memory")))) {
        QStringList arguments{QStringLiteral("--oed"), parser.value(oedOption), QStringLiteral("--oed-index"), oedIndexFile};
        if (indexProblem.isEmpty()) arguments << QStringLiteral("--corpus") << corpus;
        const QJsonObject measured = runChild(QStringLiteral("oed-memory"), cpus, throttle, arguments);
        report.oedMemory = measured.value(QStringLiteral("oed_memory")).toObject();
        if (report.oedMemory.isEmpty()) report.oedMemory = {{QStringLiteral("passed"), false},
            {QStringLiteral("error"), QStringLiteral("OED2 memory measurement child did not finish")}};
    }
    if (tier) {
        bench::cleanThreadedScope();
    }
    report.privateMemoryKiB = bench::privateMemoryKiB();

    const QByteArray json = QJsonDocument(report.toJson()).toJson();
    if (parser.isSet(outputOption)) {
        QFile out(parser.value(outputOption));
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(json) != json.size()) {
            err() << "Cannot write " << out.fileName() << '\n';
            return 74;
        }
    } else {
        QTextStream(stdout) << json;
    }
    for (const bench::Result &result : report.results) {
        err() << result.name << " (" << report.tier << ", " << report.cache << "): p95 " << result.p95() << " ms, median " << result.median()
              << " ms, budget " << result.budgetMs << " ms: " << (result.passed() ? "pass" : "FAIL") << '\n';
        for (const QString &failure : result.failures) err() << "  " << failure << '\n';
    }
    for (const QString &reason : report.notComparable) {
        err() << "not comparable: " << reason << '\n';
    }
    return bench::exitCode(report);
}
