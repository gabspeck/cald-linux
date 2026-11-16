#include "fullcheck.h"

#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSysInfo>
#include <QTemporaryFile>
#ifdef CALD_HAS_PDF
#include <QPdfDocument>
#endif

#include "catalogs.h"
#include "corpus.h"
#include "corpuserror.h"
#include "corpuslocation.h"
#include "entrydocument.h"
#include "exercises.h"
#include "lexicon.h"
#include "indexmanager.h"
#include "pictures.h"
#include "searchindex.h"
#include "thesaurus.h"
#include "validation.h"
#include "version.h"
#include "virtualfiles.h"

namespace cald {
QJsonObject fullCheck(const QString &root, const QString &indexFile, const std::function<void(const QString &)> &progress)
{
    QJsonObject checks;
    QJsonObject timings;
    QJsonArray failures;
    const auto step = [&](const QString &name, const auto &work) {
        if (progress) progress(name);
        QElapsedTimer timer;
        timer.start();
        try { checks.insert(name, work()); }
        catch (const std::exception &error) { failures.append(QJsonObject{{QStringLiteral("check"), name}, {QStringLiteral("error"), QString::fromLocal8Bit(error.what())}}); }
        timings.insert(name, timer.elapsed() / 1000.0);
    };
    const QJsonObject before = originalManifest(root);
    checks.insert(QStringLiteral("manifest_before"), QJsonObject{{QStringLiteral("files"), before.value(QStringLiteral("files")).toObject().size()}});
    const std::shared_ptr<const SearchIndex> index = SearchIndex::open(indexFile, metadataIdentity(root));
    Corpus corpus(root);
    corpus.setIndex(index);
    const QueryEngine engine(*index);
    const Lexicon lexicon(*index);
    EntryStyle style;
    style.font = QFont(QStringLiteral("sans-serif"), 10);
    style.width = 700;
    step(QStringLiteral("validation"), [&] {
        auto validation = validateCorpus(corpus);
        QFile file(QStringLiteral(":/tool/known-source-gaps.json"));
        if (!file.open(QIODevice::ReadOnly)) throw CorpusError(QStringLiteral("Missing reviewed source-gap catalog"));
        const auto approved = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("errors")).toArray();
        if (approved.size() != 34) throw CorpusError(QStringLiteral("Invalid reviewed source-gap catalog"));
        QJsonArray known;
        QJsonArray unexpected;
        for (const auto &error : validation.value(QStringLiteral("errors")).toArray()) {
            auto key = error.toObject();
            key.remove(QStringLiteral("recovery"));
            if (approved.contains(key)) known.append(error); else unexpected.append(error);
        }
        validation.insert(QStringLiteral("known_source_gaps"), known);
        validation.insert(QStringLiteral("unexpected_errors"), unexpected);
        if (!unexpected.isEmpty()) failures.append(QStringLiteral("Unexpected corpus validation errors"));
        return validation;
    });
    step(QStringLiteral("entry_rendering"), [&] {
        QJsonObject unknown;
        QJsonArray errors;
        qint64 anchors = 0;
        for (const auto &entry : index->entries()) {
            try {
                const auto document = buildEntryDocument(corpus, index->string(entry.path), style);
                anchors += qint64(document->anchors.size());
                for (auto it = document->unknownTags.cbegin(); it != document->unknownTags.cend(); ++it)
                    unknown.insert(it.key(), unknown.value(it.key()).toInt() + it.value());
            } catch (const std::exception &error) { errors.append(QJsonObject{{QStringLiteral("entry"), index->string(entry.id)}, {QStringLiteral("error"), QString::fromLocal8Bit(error.what())}}); }
        }
        if (!errors.isEmpty() || !unknown.isEmpty()) failures.append(QStringLiteral("Entry rendering failures or unknown source tags"));
        return QJsonObject{{QStringLiteral("entries"), qint64(index->entries().size())}, {QStringLiteral("anchors"), anchors},
                           {QStringLiteral("failures"), errors}, {QStringLiteral("unknown_tags"), unknown}};
    });
    step(QStringLiteral("headword_search"), [&] {
        QJsonArray empty;
        QJsonArray unreachable;
        QJsonArray errors;
        for (qint64 row = 0; row < lexicon.count(); ++row) {
            const QString word = lexicon.label(row);
            try {
                if (engine.search(word, index::Dictionary, 1).empty()) {
                    empty.append(word);
                    if (lexicon.headwordResults(word).empty()) unreachable.append(word);
                }
            } catch (const std::exception &error) { errors.append(QJsonObject{{QStringLiteral("word"), word}, {QStringLiteral("error"), QString::fromLocal8Bit(error.what())}}); }
        }
        if (!unreachable.isEmpty() || !errors.isEmpty()) failures.append(QStringLiteral("Unreachable headwords"));
        return QJsonObject{{QStringLiteral("headwords"), lexicon.count()}, {QStringLiteral("without_typed_results"), empty},
                           {QStringLiteral("without_word_list_results"), unreachable}, {QStringLiteral("errors"), errors}};
    });
    step(QStringLiteral("smart_thesaurus"), [&] {
        const auto thesaurus = Thesaurus::load(corpus, index.get());
        QJsonArray reconstructed;
        for (const auto &code : Thesaurus::reconstructableCodes())
            if (const auto *category = thesaurus->category(code); category && category->reconstructed) reconstructed.append(code);
        qint64 linked = 0;
        for (const auto &record : index->records(index::Smart)) if (index->findAnchor(index->string(record.sourceId).toUtf8()) != index::NoEntry) ++linked;
        if (!thesaurus->problems().isEmpty() || linked != qint64(index->records(index::Smart).size())) failures.append(QStringLiteral("SMART resolution failures"));
        return QJsonObject{{QStringLiteral("categories"), thesaurus->size()}, {QStringLiteral("reconstructed"), reconstructed},
                           {QStringLiteral("problems"), QJsonArray::fromStringList(thesaurus->problems())},
                           {QStringLiteral("records"), qint64(index->records(index::Smart).size())}, {QStringLiteral("linked_records"), linked}};
    });
    step(QStringLiteral("advanced_search"), [&] {
        QJsonObject counts;
        for (const auto &filter : advancedFilters(corpus))
            for (const auto &[label, query] : filter.values) counts.insert(filter.name + QStringLiteral(": ") + label, qint64(engine.search(query, index::Advanced).size()));
        return QJsonObject{{QStringLiteral("filters"), counts.size()}, {QStringLiteral("result_counts"), counts}};
    });
    step(QStringLiteral("pictures"), [&] {
        qint64 areas = 0;
        const auto topics = pictureTopics(corpus);
        for (const auto &topic : topics) {
            const auto page = parsePicturePage(corpus.read(QStringLiteral("pict"), topic.page), topic.page);
            if (QImage::fromData(corpus.read(QStringLiteral("pict"), page.image)).isNull()) throw CorpusError(QStringLiteral("Undecodable picture: ") + page.image);
            areas += qint64(page.areas.size());
        }
        return QJsonObject{{QStringLiteral("pictures"), qint64(topics.size())}, {QStringLiteral("hotspots"), areas}};
    });
    step(QStringLiteral("study_pages"), [&] {
        const auto topics = studyTopics(corpus);
        qint64 pages = 0;
        for (const auto &topic : topics) {
            const auto bytes = corpus.read(QStringLiteral("study_pages"), topic.path);
            if (!bytes.startsWith("%PDF-") || !bytes.contains("%%EOF")) throw CorpusError(QStringLiteral("Invalid study PDF: ") + topic.path);
#ifdef CALD_HAS_PDF
            QTemporaryFile file;
            if (!file.open() || file.write(bytes) != bytes.size() || !file.flush()) throw CorpusError(QStringLiteral("Cannot prepare study PDF"));
            QPdfDocument pdf;
            if (pdf.load(file.fileName()) != QPdfDocument::Error::None || pdf.pageCount() < 1) throw CorpusError(QStringLiteral("Cannot read study PDF: ") + topic.path);
            pages += pdf.pageCount();
#endif
        }
        return QJsonObject{{QStringLiteral("documents"), qint64(topics.size())}, {QStringLiteral("pages"), pages},
#ifdef CALD_HAS_PDF
                           {QStringLiteral("pdf_parser_checked"), true}
#else
                           {QStringLiteral("pdf_parser_checked"), false}
#endif
        };
    });
    step(QStringLiteral("learning_catalogs"), [&] {
        QSet<QString> reachable;
        const auto menu = exerciseMenu(corpus);
        const auto counts = exercisePageCounts(corpus);
        for (const auto &item : menu) for (const auto &page : exercisePages(item, counts)) reachable.insert(page);
        for (const auto &page : reachable) if (corpus.read(QStringLiteral("exercises"), page).isEmpty()) throw CorpusError(QStringLiteral("Empty exercise: ") + page);
        qint64 topics = 0;
        const std::function<void(const std::vector<HelpNode> &)> help = [&](const auto &nodes) {
            for (const auto &node : nodes) {
                if (!node.url.isEmpty()) { corpus.read(QStringLiteral("help"), node.url); ++topics; }
                help(node.children);
            }
        };
        help(helpContents(corpus));
        return QJsonObject{{QStringLiteral("exercises"), qint64(menu.size())}, {QStringLiteral("reachable_pages"), reachable.size()}, {QStringLiteral("original_help_topics"), topics}};
    });
    step(QStringLiteral("manifest_after"), [&] {
        const auto changes = compareManifest(root, before);
        bool unchanged = true;
        for (const auto &value : changes) unchanged = unchanged && value.toArray().isEmpty();
        if (!unchanged) failures.append(QStringLiteral("Original files changed during validation"));
        return QJsonObject{{QStringLiteral("unchanged"), unchanged}, {QStringLiteral("changes"), changes}};
    });
    return {{QStringLiteral("format"), 2}, {QStringLiteral("corpus"), root}, {QStringLiteral("index"), indexFile},
            {QStringLiteral("checks"), checks}, {QStringLiteral("failures"), failures}, {QStringLiteral("ok"), failures.isEmpty()},
            {QStringLiteral("timings_seconds"), timings}, {QStringLiteral("environment"), QJsonObject{
                {QStringLiteral("application"), version()}, {QStringLiteral("qt"), QString::fromLatin1(qVersion())}, {QStringLiteral("platform"), QSysInfo::prettyProductName()}}}};
}
}
