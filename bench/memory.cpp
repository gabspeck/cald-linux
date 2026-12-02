#include "memory.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPdfDocument>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <functional>

#include "application.h"
#include "corpuslocation.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "framemeter.h"
#include "indexmanager.h"
#include "lexicon.h"
#include "searchindex.h"
#include "system.h"

namespace bench {
namespace {
QJsonObject memoryBreakdown()
{
    QFile maps(QStringLiteral("/proc/self/smaps"));
    if (!maps.open(QIODevice::ReadOnly)) return {};
    QMap<QString, qint64> totals;
    QString group;
    for (QByteArray line = maps.readLine(); !line.isEmpty(); line = maps.readLine()) {
        const qsizetype dash = line.indexOf('-');
        if (dash > 0 && dash < 20) {
            group = line.contains(".cidx") ? QStringLiteral("index")
                : line.contains("/cald3.data/") ? QStringLiteral("corpus")
                : line.contains(".iso") || line.contains(".ISO") || line.toUpper().contains("OED2.DAT") ? QStringLiteral("oed2_disc")
                : line.contains("/nix/store/") ? QStringLiteral("libraries") : QStringLiteral("heap_and_anonymous");
        } else if (line.startsWith("Private_Clean:") || line.startsWith("Private_Dirty:") || line.startsWith("Private_Hugetlb:")) {
            const auto value = line.mid(line.indexOf(':') + 1).simplified().split(' ');
            totals[group] += value.value(0).toLongLong();
        }
    }
    QJsonObject result;
    for (auto it = totals.cbegin(); it != totals.cend(); ++it) result.insert(it.key(), it.value());
    return result;
}

// Diagnostic aid: copies the full mapping table at each measurement point
// when CALD_BENCH_SMAPS_DIR names a writable folder.
void dumpMappings(const QString &label)
{
    const QString folder = qEnvironmentVariable("CALD_BENCH_SMAPS_DIR");
    if (folder.isEmpty()) return;
    QFile in(QStringLiteral("/proc/self/smaps"));
    QFile out(folder + u'/' + label + QStringLiteral(".smaps"));
    // /proc files report size 0, so read them sequentially rather than copy.
    if (in.open(QIODevice::ReadOnly) && out.open(QIODevice::WriteOnly | QIODevice::Truncate)) out.write(in.readAll());
}

bool waitFor(const std::function<bool()> &condition, int timeout = 15000)
{
    if (condition()) return true;
    QEventLoop loop;
    QTimer poll, deadline;
    poll.setInterval(5);
    deadline.setSingleShot(true);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (condition()) loop.quit(); });
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start();
    deadline.start(timeout);
    loop.exec();
    return condition();
}

void settle()
{
    QElapsedTimer timer;
    timer.start();
    waitFor([&] { return timer.elapsed() >= 3000; }, 4000);
}
}

int runMemoryChild(const QString &corpusRoot, const QString &indexFile)
{
    Dictionary dictionary(nullptr);
    const QString path = indexFile.isEmpty()
        ? cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(cald::corpusRoot(corpusRoot))) : indexFile;
    if (!dictionary.openCorpusWithIndex(corpusRoot, path)) {
        QTextStream(stderr) << dictionary.errorMessage() << '\n';
        return 5;
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = cald::app::loadMainWindow(engine);
    auto *entry = window ? window->findChild<EntryController *>(QStringLiteral("entryController")) : nullptr;
    if (!entry) return 6;
    FrameMeter meter(window);
    if (meter.waitForFrameShowing([&] { return window->isExposed(); }) < 0) return 6;

    QFile golden(QStringLiteral(CALD3_SOURCE_DIR "/tests/data/search-golden.json"));
    if (!golden.open(QIODevice::ReadOnly)) return 5;
    QStringList queries;
    for (const auto &query : QJsonDocument::fromJson(golden.readAll()).object().value(QStringLiteral("queries")).toArray()) {
        if (query[u"class"].toString() == u"word" && query[u"collection"].toString() == u"fs" && !query[u"row_deltas"].toArray().isEmpty())
            queries.append(query[u"query"].toString());
    }
    if (queries.size() != 500) return 5;

    dumpMappings(QStringLiteral("start"));
    qint64 peak = privateMemoryKiB();
    QTimer sampler;
    sampler.setInterval(10);
    QObject::connect(&sampler, &QTimer::timeout, &sampler, [&] { peak = std::max(peak, privateMemoryKiB()); });
    sampler.start();
    int opened = 0;
    QObject::connect(entry, &EntryController::opened, &sampler, [&] { ++opened; });
    int count = 0;
    for (const QString &query : queries) {
        const int before = opened;
        QMetaObject::invokeMethod(window, "lookUp", Q_ARG(QString, query));
        if (meter.waitForFrameShowing([&] { return opened > before && !entry->isLoading(); }, 15000) < 0) {
            QTextStream(stderr) << "Memory lookup did not finish: " << query << " (opened " << opened - before
                                << ", loading " << entry->isLoading() << ", showing " << entry->title() << ")\n";
            return 7;
        }
        peak = std::max(peak, privateMemoryKiB());
        ++count;
    }
    sampler.stop();
    const qint64 afterLookups = privateMemoryKiB();
    const QJsonObject lookupBreakdown = memoryBreakdown();
    dumpMappings(QStringLiteral("lookups"));
    constexpr qint64 lookupLimit = 200000000;
    constexpr qint64 closeLimit = 220000000;
    bool passed = peak >= 0 && peak * 1024 <= lookupLimit;
    QJsonArray closedViews;

    for (const QString &kind : {QStringLiteral("help"), QStringLiteral("exercises"), QStringLiteral("study")}) {
        QObject *action = window->findChild<QObject *>(kind);
        if (!action || !QMetaObject::invokeMethod(action, "trigger")) return 8;
        bool ready = waitFor([&] {
            if (kind == u"help") {
                auto *page = window->findChild<QQuickItem *>(QStringLiteral("helpPage"));
                return page && !page->property("loadedUrl").toUrl().isEmpty() && !page->property("loading").toBool();
            }
            if (kind == u"exercises") {
                auto *page = window->findChild<QQuickItem *>(QStringLiteral("exercisePage"));
                return page && page->property("contentReady").toBool();
            }
            auto *page = window->findChild<QQuickItem *>(QStringLiteral("studyPage"));
            auto *pdf = page ? page->property("pdf").value<QObject *>() : nullptr;
            return pdf && pdf->property("status").toInt() == int(QPdfDocument::Status::Ready);
        });
        if (!ready) {
            QTextStream(stderr) << "Memory measurement could not open " << kind << '\n';
            return 8;
        }
        // Include a rendered frame, not just an opened PDF or URL.
        if (meter.waitForFrameShowing([&] { return ready; }) < 0) return 8;
        QMetaObject::invokeMethod(window, "closePages");
        settle();
        const qint64 memory = privateMemoryKiB();
        dumpMappings(kind);
        const bool closed = !window->findChild<QObject *>(QStringLiteral("helpView"))
            && !window->findChild<QObject *>(QStringLiteral("exerciseView"));
        const bool returned = memory >= 0 && memory * 1024 <= closeLimit && closed;
        closedViews.append(QJsonObject{{QStringLiteral("view"), kind}, {QStringLiteral("private_kib"), memory},
            {QStringLiteral("web_views_destroyed"), closed}, {QStringLiteral("breakdown_kib"), memoryBreakdown()},
            {QStringLiteral("passed"), returned}});
        passed = passed && returned;
    }
    const QJsonObject measurement{{QStringLiteral("lookups"), count}, {QStringLiteral("lookup_peak_private_kib"), peak},
        {QStringLiteral("after_lookups_private_kib"), afterLookups}, {QStringLiteral("lookup_limit_bytes"), lookupLimit},
        {QStringLiteral("lookup_breakdown_kib"), lookupBreakdown},
        {QStringLiteral("close_limit_bytes"), closeLimit}, {QStringLiteral("sample_interval_ms"), 10},
        {QStringLiteral("settle_after_close_ms"), 3000}, {QStringLiteral("closed_views"), closedViews}, {QStringLiteral("passed"), passed}};
    QTextStream(stdout) << QJsonDocument(QJsonObject{{QStringLiteral("memory"), measurement}}).toJson(QJsonDocument::Compact) << '\n';
    return 0; // measurement succeeded; the parent enforces the reported budget
}

int runOedMemoryChild(const QString &corpusRoot, const QString &source, const QString &oedIndex)
{
    Dictionary dictionary(nullptr);
    if (!corpusRoot.isEmpty()) {
        const QString path = cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(cald::corpusRoot(corpusRoot)));
        if (!dictionary.openCorpusWithIndex(corpusRoot, path)) {
            QTextStream(stderr) << dictionary.errorMessage() << '\n';
            return 5;
        }
    }
    if (!dictionary.openOedWithIndex(source, oedIndex)) {
        QTextStream(stderr) << dictionary.errorMessage() << '\n';
        return 5;
    }
    dictionary.switchTo(Dictionary::Kind::Oed2);
    QQmlApplicationEngine engine;
    QQuickWindow *window = cald::app::loadMainWindow(engine);
    auto *entry = window ? window->findChild<EntryController *>(QStringLiteral("entryController")) : nullptr;
    if (!entry) return 6;
    FrameMeter meter(window);
    if (meter.waitForFrameShowing([&] { return window->isExposed(); }) < 0) return 6;

    // 400 lookups of headwords spread over the alphabet, the largest entries
    // among them, and 100 navigations (50 cross-references, each followed by
    // Back): 500 in all.
    const auto backend = dictionary.backend(Dictionary::Kind::Oed2);
    const auto lexicon = backend->lexicon();
    const auto index = backend->index();
    QStringList queries{QStringLiteral("set"), QStringLiteral("run"), QStringLiteral("take"), QStringLiteral("go"), QStringLiteral("stand")};
    const qint64 rows = lexicon->count();
    // Spare queries for those that open nothing: the run stops at 500.
    for (qint64 i = 0; queries.size() < 440; ++i) {
        const quint32 e = lexicon->entryOf(lexicon->rowAt((rows * i / 435 + 11) % rows));
        queries.append(index->string(index->oedEntries()[e].label).section(QStringLiteral(", "), 0, 0));
    }
    qint64 peak = privateMemoryKiB();
    QTimer sampler;
    sampler.setInterval(10);
    QObject::connect(&sampler, &QTimer::timeout, &sampler, [&] { peak = std::max(peak, privateMemoryKiB()); });
    sampler.start();
    int opened = 0;
    QObject::connect(entry, &EntryController::opened, &sampler, [&] { ++opened; });
    int lookups = 0;
    int navigations = 0;
    for (const QString &query : queries) {
        if (lookups + navigations >= 500) {
            break;
        }
        const int before = opened;
        QMetaObject::invokeMethod(window, "lookUp", Q_ARG(QString, query));
        if (meter.waitForFrameShowing([&] { return opened > before && !entry->isLoading(); }, 15000) < 0) {
            continue; // a query with no results opens nothing
        }
        ++lookups;
        // Every fourth entry: follow its first cross-reference, then Back.
        if (lookups % 4 == 0 && navigations < 100 && lookups + navigations <= 498 && entry->document() && !entry->document()->links.empty()) {
            const int start = opened;
            entry->activateLink(entry->document()->links.front().href);
            meter.waitForFrameShowing([&] { return opened > start && !entry->isLoading(); }, 15000);
            const int back = opened;
            entry->back();
            meter.waitForFrameShowing([&] { return opened > back && !entry->isLoading(); }, 15000);
            navigations += 2;
        }
        peak = std::max(peak, privateMemoryKiB());
        if (lookups == 5) {
            dumpMappings(QStringLiteral("oed-after-largest")); // "set" to "stand"
        }
    }
    sampler.stop();
    settle();
    dumpMappings(QStringLiteral("oed-after-lookups"));
    const qint64 after = privateMemoryKiB();
    constexpr qint64 limit = 200000000;
    const QJsonObject measurement{{QStringLiteral("lookups"), lookups}, {QStringLiteral("navigations"), navigations},
        {QStringLiteral("both_dictionaries_open"), dictionary.backend(Dictionary::Kind::Cald3) != nullptr},
        {QStringLiteral("peak_private_kib"), peak}, {QStringLiteral("after_private_kib"), after},
        {QStringLiteral("limit_bytes"), limit}, {QStringLiteral("breakdown_kib"), memoryBreakdown()},
        {QStringLiteral("sample_interval_ms"), 10}, {QStringLiteral("passed"), peak >= 0 && peak * 1024 <= limit}};
    QTextStream(stdout) << QJsonDocument(QJsonObject{{QStringLiteral("oed_memory"), measurement}}).toJson(QJsonDocument::Compact) << '\n';
    return 0;
}
}
