#include "oed2commands.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTextStream>

#include <QElapsedTimer>
#include <QFont>
#include <QRegularExpression>

#include <atomic>
#include <csignal>

#include "corpuserror.h"
#include "indexmanager.h"
#include "oed2data.h"
#include "oed2entities.h"
#include "oed2index.h"
#include "searchindex.h"
#include "oed2source.h"
#include "lexicon.h"
#include "oed2render.h"
#include "queryengine.h"
#include "oed2validation.h"

namespace oed2tool {

namespace {

QTextStream &err()
{
    static QTextStream stream(stderr);
    return stream;
}

// A non-negative number, or -1 when `text` is not one.
qint64 number(const QString &text)
{
    bool ok = false;
    const qint64 value = text.toLongLong(&ok);
    return ok && value >= 0 ? value : -1;
}

// Writes `bytes` to stdout unchanged (SGML is 7-bit, the mapped text UTF-8).
void out(const QByteArray &bytes)
{
    static QFile stdoutFile;
    if (!stdoutFile.isOpen()) {
        stdoutFile.open(stdout, QIODevice::WriteOnly);
    }
    stdoutFile.write(bytes);
}

// Maps entities in text printed piece by piece: an entity cut at the end of
// one piece is held back and completed by the next.
class UnicodeWriter
{
public:
    void write(const QByteArray &piece)
    {
        QByteArray text = m_pending + piece;
        m_pending.clear();
        const qsizetype amp = text.lastIndexOf('&');
        if (amp >= 0 && text.indexOf('.', amp) < 0 && text.size() - amp < 32) {
            m_pending = text.mid(amp);
            text.truncate(amp);
        }
        out(cald::mapOed2Entities(text).text.toUtf8());
    }
    void finish()
    {
        out(cald::mapOed2Entities(m_pending).text.toUtf8());
        m_pending.clear();
    }

private:
    QByteArray m_pending;
};

std::unique_ptr<cald::Oed2Data> openSource(const Options &options, int &status, cald::Oed2Location *located = nullptr)
{
    const cald::Oed2Discovery discovery = cald::discoverOed2(options.oed, QString());
    if (discovery.source == cald::Oed2Discovery::Source::None || !discovery.problem.isEmpty()) {
        err() << (discovery.problem.isEmpty() ? QStringLiteral("No OED2 source: use --oed PATH or set CALD_OED to the disc image, "
                                                               "the mounted disc or OED2.DAT.")
                                              : discovery.problem)
              << '\n';
        status = 66;
        return {};
    }
    if (located) {
        *located = discovery.location;
    }
    auto data = std::make_unique<cald::Oed2Data>(cald::mapOed2(discovery.location));
    if (data->truncation()) {
        err() << data->truncationMessage() << '\n';
    }
    return data;
}

int decode(const Options &options)
{
    const bool byWords = !options.words.isEmpty();
    if (byWords == !options.block.isEmpty() || (!options.record.isEmpty() && options.block.isEmpty())) {
        err() << "Usage: cald-tool oed-decode (--block N [--record R] | --words A:B) [--unicode] [--oed PATH]\n";
        return 64;
    }
    int status = 0;
    const auto data = openSource(options, status);
    if (!data) {
        return status;
    }
    if (byWords) {
        const QStringList range = options.words.split(u':');
        const qint64 first = range.size() == 2 ? number(range.at(0)) : -1;
        const qint64 end = range.size() == 2 ? number(range.at(1)) : -1;
        if (first < 0 || end < first || end > data->wordCount()) {
            err() << "Invalid word range " << options.words << ": use A:B with 0 <= A <= B <= " << data->wordCount() << ".\n";
            return 64;
        }
        // One block at a time, so the whole text can be printed in bounded memory.
        UnicodeWriter unicode;
        qint64 at = first;
        while (at < end) {
            const cald::Oed2Data::BlockInfo info = data->blockInfo(data->blockOfWord(quint32(at)));
            const qint64 next = qMin<qint64>(end, qint64(info.firstWord) + info.words);
            const QByteArray text = data->text(quint32(at), quint32(next));
            options.unicode ? unicode.write(text) : out(text);
            at = next;
        }
        if (options.unicode) {
            unicode.finish();
        }
        return 0;
    }
    const qint64 block = number(options.block);
    if (block < 0 || block >= data->blockCount()) {
        err() << "Invalid block " << options.block << ": blocks are 0 to " << data->blockCount() - 1 << ".\n";
        return 64;
    }
    if (!options.record.isEmpty()) {
        const qint64 record = number(options.record);
        if (record < 0 || record >= data->header().recordsPerBlock) {
            err() << "Invalid record " << options.record << ": records are 0 to " << data->header().recordsPerBlock - 1 << ".\n";
            return 64;
        }
        const QByteArray text = data->record(block, record);
        out(options.unicode ? cald::mapOed2Entities(text).text.toUtf8() : text);
        return 0;
    }
    const QByteArray text = data->block(block).text;
    out(options.unicode ? cald::mapOed2Entities(text).text.toUtf8() : text);
    return 0;
}

int validateRendering(const Options &options);

int validate(const Options &options)
{
    if (!options.block.isEmpty() || !options.record.isEmpty() || !options.words.isEmpty() || options.unicode) {
        err() << "Usage: cald-tool oed-validate [--render [--index FILE]] [--report FILE] [--oed PATH]\n";
        return 64;
    }
    if (options.render) {
        return validateRendering(options);
    }
    int status = 0;
    cald::Oed2Location location;
    const auto data = openSource(options, status, &location);
    if (!data) {
        return status;
    }
    QString target;
    if (!options.report.isEmpty()) {
        target = QFileInfo(options.report).absoluteFilePath();
        const QString canonicalTarget = QFileInfo(QFileInfo(target).absolutePath()).canonicalFilePath() + u'/' + QFileInfo(target).fileName();
        const QString folder = QFileInfo(location.path).absolutePath();
        if (canonicalTarget == location.path || (location.form == cald::Oed2Location::Form::Folder && canonicalTarget.startsWith(folder + u'/'))) {
            err() << "Write the report outside the OED2 source.\n";
            return 64;
        }
    }
    const QJsonObject report = cald::validateOed2(*data, [](qsizetype done, qsizetype total) {
        if (done % 256 == 0 || done == total) {
            err() << "\rblocks: " << done << " / " << total << (done == total ? "\n" : "") << Qt::flush;
        }
    });
    const QByteArray json = QJsonDocument(report).toJson();
    if (!target.isEmpty()) {
        QSaveFile file(target);
        if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) {
            err() << "Cannot write report: " << target << '\n';
            return 73;
        }
    }
    out(json);
    const qsizetype errors = report.value(u"errors").toArray().size();
    const qint64 tagErrors = report.value(u"tag_error_count").toInteger();
    if (errors || tagErrors) {
        err() << errors << " blocks have errors and " << tagErrors << " tag errors were found; see \"errors\" and \"tag_errors\" in the report.\n";
    }
    return report.value(u"ok").toBool() ? 0 : 1;
}

std::atomic<bool> s_cancel(false);
volatile std::sig_atomic_t s_signal = 0;

void cancelBuild(int signal)
{
    s_signal = signal;
    s_cancel.store(true);
}

int buildIndex(const Options &options)
{
    if (!options.block.isEmpty() || !options.record.isEmpty() || !options.words.isEmpty() || options.unicode || !options.report.isEmpty()) {
        err() << "Usage: cald-tool oed-build-index [--force] [--output FILE] [--oed PATH]\n";
        return 64;
    }
    int status = 0;
    cald::Oed2Location location;
    if (!openSource(options, status, &location)) {
        return status;
    }
    // Default: the application's index in its cache folder, built only when
    // missing, damaged or stale unless --force.
    const QByteArray identity = cald::oed2MetadataIdentity(location);
    const bool defaultOutput = options.output.isEmpty();
    const QString output = defaultOutput ? cald::oed2IndexPath(cald::cacheFolder(), identity) : QFileInfo(options.output).absoluteFilePath();
    if (cald::oed2OutputInsideSource(location, output)) {
        err() << "Write the search index outside the OED2 source.\n";
        return 64;
    }
    if (defaultOutput && !options.force && QFile::exists(output)) {
        try {
            cald::SearchIndex::open(output, identity, true, cald::index::IndexKind::Oed2);
            err() << "The OED2 search index is current: " << output << '\n';
            return 0;
        } catch (const cald::IndexError &) {
            // damaged or stale: rebuilt below
        }
    }
    QElapsedTimer timer;
    timer.start();
    QString stage;
    qint64 shown = -1;
    cald::IndexBuildOptions build;
    build.progress = [&](const QString &name, qint64 done, qint64 total) {
        const qint64 percent = total > 0 ? done * 100 / total : 100;
        if (name != stage || percent != shown) {
            err() << "\r" << name << ": " << done << " / " << total << (done == total ? "\n" : "") << Qt::flush;
            stage = name;
            shown = percent;
        }
    };
    // Interrupting stops the build as Cancel does in the application: the
    // previous index stays, and no temporary or run file is left.
    struct sigaction action {};
    action.sa_handler = cancelBuild;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
    build.cancel = &s_cancel;
    QJsonObject counts;
    try {
        counts = cald::buildOed2Index(location.path, output, build);
    } catch (const cald::IndexCancelled &) {
        err() << "\nThe build was cancelled; the previous index is unchanged.\n";
        return 128 + int(s_signal);
    }
    if (defaultOutput) {
        cald::removeObsoleteIndexes(cald::cacheFolder(), output);
    }
    out(QJsonDocument(counts).toJson());
    err() << "Built " << output << " in " << timer.elapsed() << " ms\n";
    return 0;
}

// The OED2 index of the source: --index FILE, or the application's index in
// its cache folder, which must be current.
std::shared_ptr<const cald::SearchIndex> openIndex(const Options &options, const cald::Oed2Location &location, int &status)
{
    const QByteArray identity = cald::oed2MetadataIdentity(location);
    const QString path = options.index.isEmpty() ? cald::oed2IndexPath(cald::cacheFolder(), identity) : options.index;
    try {
        return cald::SearchIndex::open(path, options.index.isEmpty() ? identity : QByteArray(), false, cald::index::IndexKind::Oed2);
    } catch (const cald::IndexError &error) {
        err() << error.message() << "\nBuild it with: cald-tool oed-build-index\n";
        status = 66;
        return {};
    }
}

int search(const QStringList &arguments, const Options &options)
{
    if (arguments.size() != 2 || !options.block.isEmpty() || !options.words.isEmpty() || options.unicode) {
        err() << "Usage: cald-tool oed-search QUERY [--full-text] [--index FILE] [--oed PATH]\n";
        return 64;
    }
    int status = 0;
    cald::Oed2Location location;
    if (!openSource(options, status, &location)) {
        return status;
    }
    const auto index = openIndex(options, location, status);
    if (!index) {
        return status;
    }
    const auto collection = options.fullText ? cald::index::OedText : cald::index::OedForms;
    std::vector<cald::SearchResult> results;
    try {
        results = cald::QueryEngine(*index).search(arguments.at(1), collection);
    } catch (const cald::QueryError &error) {
        err() << error.message() << '\n';
        return 65;
    }
    const auto records = index->records(collection);
    QByteArray lines;
    for (const cald::SearchResult &result : results) {
        lines += index->bytes(index->anchors()[result.anchor].id).toByteArray() + '\t' + index->bytes(records[result.record].display).toByteArray() + '\n';
    }
    out(lines);
    err() << results.size() << " results\n";
    return 0;
}

// oed-validate --render: every entry rendered and compared with its source text.
int validateRendering(const Options &options)
{
    int status = 0;
    cald::Oed2Location location;
    const auto data = openSource(options, status, &location);
    if (!data) {
        return status;
    }
    const auto index = openIndex(options, location, status);
    if (!index) {
        return status;
    }
    const QJsonObject report = cald::checkOed2Rendering(*data, *index, [](qint64 done, qint64 total) {
        err() << "\rentries: " << done << " / " << total << (done == total ? "\n" : "") << Qt::flush;
    });
    const QByteArray json = QJsonDocument(report).toJson();
    if (!options.report.isEmpty()) {
        QSaveFile file(QFileInfo(options.report).absoluteFilePath());
        if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) {
            err() << "Cannot write report: " << options.report << '\n';
            return 73;
        }
    }
    out(json);
    return report.value(u"ok").toBool() ? 0 : 1;
}

// oed-links: the cross-reference report as JSON.
int linkReport(const QStringList &arguments, const Options &options)
{
    if (arguments.size() != 1 || !options.block.isEmpty() || !options.words.isEmpty() || options.unicode || options.fullText) {
        err() << "Usage: cald-tool oed-links [--report FILE] [--index FILE] [--oed PATH]\n";
        return 64;
    }
    int status = 0;
    cald::Oed2Location location;
    const auto data = openSource(options, status, &location);
    if (!data) {
        return status;
    }
    const auto index = openIndex(options, location, status);
    if (!index) {
        return status;
    }
    const QJsonObject report = cald::oed2LinkReport(*data, *index, [](qint64 done, qint64 total) {
        if (done % 65536 == 0 || done == total) {
            err() << "\rentries: " << done << " / " << total << (done == total ? "\n" : "") << Qt::flush;
        }
    });
    const QByteArray json = QJsonDocument(report).toJson();
    if (!options.report.isEmpty()) {
        QSaveFile file(QFileInfo(options.report).absoluteFilePath());
        if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) {
            err() << "Cannot write report: " << options.report << '\n';
            return 73;
        }
    }
    out(json);
    err() << report.value(u"resolved").toInteger() << " of " << report.value(u"links").toInteger() << " cross-references resolve ("
          << report.value(u"resolved_percent").toDouble() << " %)\n";
    return 0;
}

// The entry ordinals an `oed-entry` argument names: "e123" or "123", or
// every entry with that headword.
std::vector<quint32> entriesNamed(const cald::SearchIndex &index, const QString &name)
{
    static const QRegularExpression ordinal(QStringLiteral("^e?(\\d+)$"));
    const QRegularExpressionMatch match = ordinal.match(name);
    if (match.hasMatch()) {
        const quint32 entry = match.captured(1).toUInt();
        return entry < index.oedEntries().size() ? std::vector<quint32>{entry} : std::vector<quint32>{};
    }
    std::vector<quint32> entries;
    for (const cald::SearchResult &result : cald::Lexicon(index).headwordResults(name)) {
        entries.push_back(result.entry);
    }
    return entries;
}

int entry(const QStringList &arguments, const Options &options)
{
    if (arguments.size() != 2 || !options.block.isEmpty() || !options.words.isEmpty() || options.unicode || options.fullText) {
        err() << "Usage: cald-tool oed-entry HEADWORD|ORDINAL [--index FILE] [--oed PATH]\n";
        return 64;
    }
    int status = 0;
    cald::Oed2Location location;
    const auto data = openSource(options, status, &location);
    if (!data) {
        return status;
    }
    const auto index = openIndex(options, location, status);
    if (!index) {
        return status;
    }
    const std::vector<quint32> entries = entriesNamed(*index, arguments.at(1));
    if (entries.empty()) {
        err() << "No OED2 entry " << arguments.at(1) << '\n';
        return 65;
    }
    cald::EntryStyle style;
    style.font = QFont(QStringLiteral("serif"), 10);
    style.width = 700;
    const qreal unit = 10 * 1.4;
    QByteArray text;
    for (const quint32 e : entries) {
        const QByteArray sgml = cald::oed2EntrySgml(*data, index->oedEntries()[e]);
        const auto document = cald::buildOed2EntryDocument(sgml, *index, e, style);
        text += "== " + document->entryId.toUtf8() + ' ' + document->title.toUtf8() + '\n';
        for (const cald::EntryParagraph &paragraph : document->paragraphs) {
            QString line = paragraph.text;
            while (line.endsWith(u' ')) {
                line.chop(1);
            }
            text += QByteArray(2 * qRound(paragraph.indent / unit), ' ') + line.toUtf8() + '\n';
        }
    }
    out(text);
    return 0;
}

}

bool handles(const QString &command)
{
    return command == u"oed-decode" || command == u"oed-validate" || command == u"oed-build-index" || command == u"oed-search"
        || command == u"oed-entry" || command == u"oed-links";
}

int run(const QStringList &arguments, const Options &options)
{
    if (arguments.value(0) == u"oed-search") {
        return search(arguments, options);
    }
    if (arguments.value(0) == u"oed-entry") {
        return entry(arguments, options);
    }
    if (arguments.value(0) == u"oed-links") {
        return linkReport(arguments, options);
    }
    if (arguments.size() != 1) {
        err() << "Usage: cald-tool " << arguments.value(0) << " takes no positional arguments.\n";
        return 64;
    }
    if (arguments.at(0) == u"oed-decode") {
        return decode(options);
    }
    if (arguments.at(0) == u"oed-build-index") {
        return buildIndex(options);
    }
    return validate(options);
}

}
