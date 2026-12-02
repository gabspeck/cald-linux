#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTextStream>
#include <QXmlStreamReader>
#include <QSaveFile>

#include "corpus.h"
#include "corpuserror.h"
#include "corpuslocation.h"
#include "indexmanager.h"
#include "searchindex.h"
#include "thesaurus.h"
#include "validation.h"
#include "version.h"
#include "cald3config.h"
#include "queryengine.h"
#include "fullcheck.h"
#include "inventory.h"
#include "oed2commands.h"

namespace {

QTextStream &err()
{
    static QTextStream stream(stderr);
    return stream;
}

void printJson(const QJsonObject &object)
{
    QTextStream(stdout) << QJsonDocument(object).toJson();
}

// Exit statuses follow sysexits: 64 usage, 65 data error, 66 no input, 73 cannot create.
int run(const QCommandLineParser &parser, const QCommandLineOption &corpusOption, const QCommandLineOption &resourceManifestOption,
        const QCommandLineOption &forceOption, const QCommandLineOption &outputOption, const QCommandLineOption &indexOption,
        const QCommandLineOption &evidenceOption, const oed2tool::Options &oedOptions)
{
    const QStringList arguments = parser.positionalArguments();
    const QString command = arguments.value(0);
    // The OED2 commands read the OED2 disc, not the CALD3 corpus.
    if (oed2tool::handles(command)) {
        return oed2tool::run(arguments, oedOptions);
    }
    const cald::CorpusDiscovery discovery = cald::discoverCorpus(parser.value(corpusOption), QString());
    if (discovery.root.isEmpty()) {
        err() << (discovery.problem.isEmpty() ? QStringLiteral("No CALD3 folder: use --corpus DIR or set CALD_CORPUS.") : discovery.problem) << '\n';
        return 66;
    }
    const QString root = discovery.root;

    if (command == u"inventory") {
        if (arguments.size() != 1) return 64;
        const auto result = cald::inventory(root, parser.value(evidenceOption));
        if (!parser.isSet(outputOption)) { QTextStream(stdout) << result.markdown; return 0; }
        const QString target = QFileInfo(parser.value(outputOption)).absoluteFilePath();
        if (target.startsWith(root + u'/')) { err() << "Write the inventory outside the original corpus.\n"; return 64; }
        QSaveFile file(target);
        const auto bytes = result.markdown.toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) return 73;
        printJson(result.summary);
        return 0;
    }

    if (command == u"full-check") {
        if (arguments.size() != 2) {
            err() << "Usage: cald-tool full-check REPORT.json [--index FILE]\n";
            return 64;
        }
        const QString target = QFileInfo(arguments.at(1)).absoluteFilePath();
        if (target.startsWith(root + u'/')) { err() << "Write the report outside the original corpus.\n"; return 64; }
        const QString index = parser.isSet(indexOption) ? parser.value(indexOption) : cald::indexPath(cald::cacheFolder(), cald::metadataIdentity(root));
        auto report = cald::fullCheck(root, index, [](const QString &stage) { err() << stage << "…\n" << Qt::flush; });
        QSaveFile file(target);
        const auto bytes = QJsonDocument(report).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            err() << "Cannot write report: " << target << '\n'; return 73;
        }
        printJson({{QStringLiteral("ok"), report.value(QStringLiteral("ok"))}, {QStringLiteral("report"), target}});
        return report.value(QStringLiteral("ok")).toBool() ? 0 : 1;
    }

    if (command == u"smoke-test") {
        if (arguments.size() != 1) return 64;
        const auto identity = cald::metadataIdentity(root);
        const QString indexPath = parser.isSet(indexOption) ? parser.value(indexOption) : cald::indexPath(cald::cacheFolder(), identity);
        const auto index = cald::SearchIndex::open(indexPath, identity);
        const cald::QueryEngine engine(*index);
        const auto results = engine.search(QStringLiteral("dictionary"), cald::index::Dictionary);
        bool readable = false;
        if (!results.empty()) {
            const cald::Corpus corpus(root);
            const auto id = index->string(index->entries()[results.front().entry].id);
            const QByteArray xml = corpus.read(QStringLiteral("fs"), cald::idPath(id));
            QXmlStreamReader reader(xml);
            while (!reader.atEnd()) reader.readNext();
            readable = !reader.hasError() && !xml.isEmpty();
        }
        printJson({{QStringLiteral("ok"), readable}, {QStringLiteral("application_id"), QStringLiteral(CALD3_APP_ID)},
                   {QStringLiteral("version"), cald::version()}, {QStringLiteral("corpus"), root},
                   {QStringLiteral("index"), indexPath}, {QStringLiteral("entry_count"), qint64(index->entries().size())},
                   {QStringLiteral("query"), QStringLiteral("dictionary")}, {QStringLiteral("result_count"), qint64(results.size())},
                   {QStringLiteral("entry_xml_readable"), readable}});
        return readable ? 0 : 1;
    }

    if (command == u"manifest") {
        printJson(cald::originalManifest(root));
        return 0;
    }
    if (command == u"verify-manifest") {
        if (arguments.size() != 2) {
            err() << "Usage: cald-tool verify-manifest MANIFEST.json\n";
            return 64;
        }
        QFile file(arguments.at(1));
        if (!file.open(QIODevice::ReadOnly)) {
            err() << "Cannot read " << file.fileName() << ": " << file.errorString() << '\n';
            return 66;
        }
        const QJsonObject difference = cald::compareManifest(root, QJsonDocument::fromJson(file.readAll()).object());
        printJson(difference);
        const bool same = std::all_of(difference.begin(), difference.end(), [](const QJsonValue &v) { return v.toArray().isEmpty(); });
        if (!same) {
            err() << "The CALD3 folder differs from the manifest; restore the listed files from the original distribution.\n";
        }
        return same ? 0 : 1;
    }
    if (command == u"validate") {
        std::unique_ptr<QFile> resources;
        if (parser.isSet(resourceManifestOption)) {
            const QString path = QFileInfo(parser.value(resourceManifestOption)).absoluteFilePath();
            if (path.startsWith(root + u'/')) {
                err() << "Write the resource manifest outside the CALD3 folder.\n";
                return 64;
            }
            resources = std::make_unique<QFile>(path);
            if (!resources->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                err() << "Cannot write " << path << ": " << resources->errorString() << '\n';
                return 73;
            }
        }
        const cald::Corpus corpus(root);
        QString current;
        const QJsonObject report = cald::validateCorpus(corpus, resources.get(), [&](const QString &collection, qint64 done, qint64 total) {
            if (collection != current || done == total) {
                err() << "\r" << collection << ": " << done << " / " << total << (done == total ? "\n" : "") << Qt::flush;
                current = collection;
            }
        });
        printJson(report);
        const QJsonArray errors = report.value(u"errors").toArray();
        if (!errors.isEmpty()) {
            err() << errors.size() << " resources have errors; see \"errors\" in the report for each one and its recovery action.\n";
        }
        return report.value(u"ok").toBool() ? 0 : 1;
    }
    if (command == u"build-index") {
        if (arguments.size() != 1) {
            err() << "Usage: cald-tool build-index [--force] [--output FILE]\n";
            return 64;
        }
        // Default: the application's index in its cache folder, built only
        // when missing, damaged or stale unless --force.
        const QByteArray identity = cald::metadataIdentity(root);
        const bool defaultOutput = !parser.isSet(outputOption);
        const QString output = defaultOutput ? cald::indexPath(cald::cacheFolder(), identity) : parser.value(outputOption);
        if (defaultOutput && !parser.isSet(forceOption) && QFile::exists(output)) {
            try {
                cald::SearchIndex::open(output, identity, true);
                err() << "The search index is current: " << output << '\n';
                return 0;
            } catch (const cald::IndexError &) {
                // damaged or stale: rebuilt below
            }
        }
        QElapsedTimer timer;
        timer.start();
        QString stage;
        cald::IndexBuildOptions options;
        options.progress = [&](const QString &name, qint64 done, qint64 total) {
            if (name != stage || done == total) {
                err() << "\r" << name << ": " << done << " / " << total << (done == total ? "\n" : "") << Qt::flush;
                stage = name;
            }
        };
        const QJsonObject counts = cald::buildIndex(root, output, options);
        if (defaultOutput) {
            cald::removeObsoleteIndexes(cald::cacheFolder(), output);
        }
        printJson(counts);
        err() << "Built " << output << " in " << timer.elapsed() << " ms\n";
        return 0;
    }
    if (command == u"export-thesaurus") {
        if (arguments.size() != 2) {
            err() << "Usage: cald-tool export-thesaurus DIR\n";
            return 64;
        }
        // Reconstruction reads the SMART index token of each missing page.
        const QByteArray identity = cald::metadataIdentity(root);
        const auto index = cald::SearchIndex::open(cald::indexPath(cald::cacheFolder(), identity), identity);
        cald::Corpus corpus(root);
        const QStringList codes = cald::Thesaurus::exportReconstructed(corpus, *index, arguments.at(1));
        err() << "Wrote " << codes.size() << " reconstructed pages (" << codes.join(QStringLiteral(", ")) << ") and provenance.json to "
              << arguments.at(1) << '\n';
        return 0;
    }
    err() << "Unknown command: " << command << '\n';
    return 64;
}

}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("cald-tool"));
    QCoreApplication::setApplicationVersion(cald::version());

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral(
        "Maintenance commands for the CALD3 dictionary corpus.\n\n"
        "Commands:\n"
        "  manifest                     Print the size and SHA-256 of every original file as JSON\n"
        "  verify-manifest FILE         Compare the original files with a manifest; exit 1 if they differ\n"
        "  validate                     Read every resource and check cross-references; exit 1 on errors\n"
        "  build-index                  Build the search index if it is missing or stale (--force: always)\n"
        "  export-thesaurus DIR         Write the reconstructed SMART pages and their provenance to DIR\n"
        "  smoke-test                   Check corpus, current index, query and entry XML\n"
        "  full-check REPORT.json       Run native full-corpus checks and write a report\n"
        "  inventory                    Inventory original controls with optional --evidence and --output\n\n"
        "OED2 commands (the source is --oed PATH or CALD_OED: the disc image, the mounted disc or OED2.DAT):\n"
        "  oed-decode --block N [--record R] | --words A:B [--unicode]\n"
        "                               Print the decoded SGML of a block, a record or a word range\n"
        "  oed-validate [--report FILE] Decode every block and check the text; exit 1 on errors\n"
        "  oed-validate --render [--report FILE]\n"
        "                               Render every entry and check that no text is dropped\n"
        "  oed-build-index [--force] [--output FILE]\n"
        "                               Build the OED2 search index if it is missing or stale\n"
        "  oed-search QUERY [--full-text] [--index FILE]\n"
        "                               Print the OED2 results for QUERY: headword, part of speech, sense\n"
        "  oed-entry HEADWORD|ORDINAL   Print OED2 entries as the application renders them\n"
        "  oed-links [--report FILE]    Report how many OED2 cross-references resolve, as JSON"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption corpusOption(QStringLiteral("corpus"), QStringLiteral("Original CALD3 folder (default: CALD_CORPUS)"),
                                          QStringLiteral("dir"));
    const QCommandLineOption resourceManifestOption(QStringLiteral("resource-manifest"),
                                                    QStringLiteral("validate: also write one JSON line per resource (collection, path, size, sha256)"),
                                                    QStringLiteral("file"));
    const QCommandLineOption forceOption(QStringLiteral("force"), QStringLiteral("build-index, oed-build-index: rebuild even when the index is current"));
    const QCommandLineOption outputOption(QStringLiteral("output"),
                                          QStringLiteral("build-index: separate index; inventory: Markdown destination"),
                                          QStringLiteral("file"));
    const QCommandLineOption indexOption(QStringLiteral("index"), QStringLiteral("Use this search index for smoke-test or full-check"), QStringLiteral("file"));
    const QCommandLineOption evidenceOption(QStringLiteral("evidence"), QStringLiteral("inventory: status/evidence overlay JSON"), QStringLiteral("file"));
    const QCommandLineOption oedOption(QStringLiteral("oed"), QStringLiteral("OED2 disc image, mounted disc or OED2.DAT (default: CALD_OED)"),
                                       QStringLiteral("path"));
    const QCommandLineOption blockOption(QStringLiteral("block"), QStringLiteral("oed-decode: block number"), QStringLiteral("n"));
    const QCommandLineOption recordOption(QStringLiteral("record"), QStringLiteral("oed-decode: record number within --block"), QStringLiteral("r"));
    const QCommandLineOption wordsOption(QStringLiteral("words"), QStringLiteral("oed-decode: word range A:B (B excluded)"), QStringLiteral("range"));
    const QCommandLineOption unicodeOption(QStringLiteral("unicode"), QStringLiteral("oed-decode: map entities to Unicode (UTF-8)"));
    const QCommandLineOption renderOption(QStringLiteral("render"), QStringLiteral("oed-validate: render every entry and check that no text is dropped"));
    const QCommandLineOption fullTextOption(QStringLiteral("full-text"), QStringLiteral("oed-search: search the whole entry text"));
    const QCommandLineOption reportOption(QStringLiteral("report"), QStringLiteral("oed-validate: also write the report to this file"),
                                          QStringLiteral("file"));
    parser.addOption(fullTextOption);
    parser.addOption(renderOption);
    parser.addOptions({corpusOption, resourceManifestOption, forceOption, outputOption, indexOption, evidenceOption, oedOption, blockOption,
                       recordOption, wordsOption, unicodeOption, reportOption});
    parser.addPositionalArgument(QStringLiteral("command"), QStringLiteral("manifest, verify-manifest, validate, build-index, export-thesaurus, oed-decode or oed-validate"));
    parser.process(app);

    if (parser.positionalArguments().isEmpty()) {
        parser.showHelp(64);
    }
    try {
        oed2tool::Options oedOptions;
        oedOptions.oed = parser.value(oedOption);
        oedOptions.block = parser.value(blockOption);
        oedOptions.record = parser.value(recordOption);
        oedOptions.words = parser.value(wordsOption);
        oedOptions.report = parser.value(reportOption);
        oedOptions.unicode = parser.isSet(unicodeOption);
        oedOptions.force = parser.isSet(forceOption);
        oedOptions.output = parser.value(outputOption);
        oedOptions.index = parser.value(indexOption);
        oedOptions.fullText = parser.isSet(fullTextOption);
        oedOptions.render = parser.isSet(renderOption);
        return run(parser, corpusOption, resourceManifestOption, forceOption, outputOption, indexOption, evidenceOption, oedOptions);
    } catch (const cald::CorpusError &error) {
        err() << error.message() << '\n';
        return 65;
    } catch (const cald::IndexError &error) {
        err() << error.message() << '\n';
        return 73;
    }
}
