#include "thesaurus.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>

#include "corpus.h"
#include "corpuserror.h"
#include "queryengine.h"
#include "searchindex.h"
#include "validation.h"

namespace cald {

namespace {

const QString RootTitle = QStringLiteral("SMART thesaurus");

void refuseDocumentTypes(QXmlStreamReader &reader, const QString &where)
{
    if (reader.tokenType() == QXmlStreamReader::DTD || reader.tokenType() == QXmlStreamReader::EntityReference) {
        throw CorpusError(QStringLiteral("XML document types and entities are forbidden in %1").arg(where));
    }
}

// <thes id="..."><ancestor|parent|sibling|child|me><id/><description/></...>...</thes>
Category parseCategory(const QByteArray &xml, const QString &path)
{
    Category category;
    QXmlStreamReader reader(xml);
    while (!reader.atEnd()) {
        reader.readNext();
        refuseDocumentTypes(reader, path);
        if (!reader.isStartElement()) {
            continue;
        }
        if (reader.name() == u"thes") {
            category.code = reader.attributes().value(u"id").toString();
            continue;
        }
        const QString kind = reader.name().toString();
        if (kind != u"ancestor" && kind != u"parent" && kind != u"sibling" && kind != u"child" && kind != u"me") {
            reader.skipCurrentElement();
            continue;
        }
        QString code;
        QString title;
        while (reader.readNextStartElement()) {
            if (reader.name() == u"id") {
                code = reader.readElementText().trimmed();
            } else if (reader.name() == u"description") {
                title = reader.readElementText().simplified();
            } else {
                reader.skipCurrentElement();
            }
        }
        if (kind == u"me") {
            category.title = title;
            if (category.code.isEmpty()) {
                category.code = code;
            }
            continue;
        }
        if (kind == u"parent") {
            category.parent = code;
        }
        category.relations.push_back({kind, code, title});
    }
    if (reader.hasError()) {
        throw CorpusError(QStringLiteral("Malformed SMART category page %1: %2").arg(path, reader.errorString()));
    }
    if (category.code.isEmpty()) {
        throw CorpusError(QStringLiteral("SMART category page %1 names no category").arg(path));
    }
    if (category.title.isEmpty()) {
        category.title = category.code;
    }
    return category;
}

// Text of the first headword (<hw> or <w>) in a record's display markup.
QString displayLabel(const QString &display)
{
    QXmlStreamReader reader(display);
    QString all;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() && (reader.name() == u"hw" || reader.name() == u"w")) {
            return reader.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
        }
        if (reader.isCharacters()) {
            all += reader.text();
        }
    }
    return all.simplified();
}

void copyMarkup(const QString &markup, QXmlStreamWriter &writer)
{
    QXmlStreamReader reader(markup);
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartDocument() || reader.isEndDocument()) {
            continue;
        }
        if (reader.hasError()) {
            break;
        }
        writer.writeCurrentToken(reader);
    }
}

bool inside(const QString &folder, const QString &root)
{
    return folder == root || folder.startsWith(root + u'/');
}

}

const QStringList &Thesaurus::reconstructableCodes()
{
    static const QStringList codes{QStringLiteral("F+B"), QStringLiteral("IID"), QStringLiteral("KJAA")};
    return codes;
}

QString Thesaurus::query(const QString &code)
{
    return u'"' + code + QStringLiteral("*\"");
}

std::shared_ptr<const Thesaurus> Thesaurus::load(const Corpus &corpus, const SearchIndex *index, const std::function<bool()> &cancelled)
{
    auto thesaurus = std::make_shared<Thesaurus>();
    const VirtualFiles &pages = corpus.collection(QStringLiteral("st"));
    for (qint64 row = 0; row < pages.fileCount(); ++row) {
        if (cancelled && (row % 64) == 0 && cancelled()) {
            throw CorpusError(QStringLiteral("Loading the SMART thesaurus was cancelled"));
        }
        const QString path = pages.filePath(row);
        if (!path.endsWith(u".xml")) {
            continue;
        }
        Category category = parseCategory(pages.content(row), path);
        if (thesaurus->m_byCode.contains(category.code)) {
            throw CorpusError(QStringLiteral("SMART category %1 has two pages").arg(category.code));
        }
        thesaurus->m_byCode.insert(category.code, qsizetype(thesaurus->m_categories.size()));
        thesaurus->m_categories.push_back(std::move(category));
    }
    for (const QString &code : reconstructableCodes()) {
        if (thesaurus->m_byCode.contains(code)) {
            continue; // the original page takes precedence
        }
        if (!index) {
            thesaurus->m_problems.append(QStringLiteral("%1: the page is missing and no search index is available to reconstruct it").arg(code));
            continue;
        }
        try {
            const ReconstructedCategory page = reconstruct(corpus, *index, code);
            Category category;
            category.code = code;
            category.title = page.title;
            category.relations.push_back({QStringLiteral("parent"), QString(), RootTitle});
            category.reconstructed = true;
            thesaurus->m_byCode.insert(code, qsizetype(thesaurus->m_categories.size()));
            thesaurus->m_categories.push_back(std::move(category));
        } catch (const CorpusError &error) {
            thesaurus->m_problems.append(QStringLiteral("%1: %2").arg(code, error.message()));
        }
    }
    for (const Category &category : thesaurus->m_categories) {
        // A parent without a page (or the category itself) puts it under the root.
        const bool known = !category.parent.isEmpty() && category.parent != category.code && thesaurus->m_byCode.contains(category.parent);
        thesaurus->m_children[known ? category.parent : QString()].append(category.code);
    }
    for (QStringList &codes : thesaurus->m_children) {
        std::sort(codes.begin(), codes.end(), [&](const QString &a, const QString &b) {
            const QString &ta = thesaurus->category(a)->title;
            const QString &tb = thesaurus->category(b)->title;
            const int c = ta.compare(tb, Qt::CaseInsensitive);
            return c != 0 ? c < 0 : a < b;
        });
    }
    return thesaurus;
}

const Category *Thesaurus::category(const QString &code) const
{
    const auto it = m_byCode.constFind(code);
    return it == m_byCode.cend() ? nullptr : &m_categories[size_t(*it)];
}

QStringList Thesaurus::children(const QString &code) const
{
    return m_children.value(code);
}

QStringList Thesaurus::ancestors(const QString &code) const
{
    QStringList chain;
    QSet<QString> seen{code};
    const Category *current = category(code);
    while (current && !current->parent.isEmpty() && !seen.contains(current->parent) && category(current->parent)) {
        seen.insert(current->parent);
        chain.prepend(current->parent);
        current = category(current->parent);
    }
    return chain;
}

ReconstructedCategory Thesaurus::reconstruct(const Corpus &corpus, const SearchIndex &index, const QString &code)
{
    if (!reconstructableCodes().contains(code)) {
        throw CorpusError(QStringLiteral("No reconstruction is defined for SMART category %1").arg(code));
    }
    if (corpus.find(QStringLiteral("st"), categoryPath(code)) >= 0) {
        throw CorpusError(QStringLiteral("SMART category %1 exists; its original page must be used").arg(code));
    }
    // The surviving index token, exactly (SMART codes are case-sensitive).
    const std::vector<quint32> rows = QueryEngine(index).evaluate(code, index::Smart);
    const auto records = index.records(index::Smart);
    std::vector<Evidence> evidence;
    for (const quint32 row : rows) {
        const index::ArlRecord &record = records[row];
        const QString path = index.string(record.resource);
        evidence.push_back({row, index.string(record.sourceId), path, index.string(record.display), corpus.read(QStringLiteral("as"), path)});
    }
    return fromEvidence(code, evidence);
}

ReconstructedCategory Thesaurus::fromEvidence(const QString &code, const std::vector<Evidence> &evidence)
{
    ReconstructedCategory page;
    page.code = code;
    QSet<QString> titles;
    QSet<QString> seen;
    for (const Evidence &item : evidence) {
        // The sense's advanced-search page names its categories with labels.
        QXmlStreamReader reader(item.sensePage);
        QString rootId;
        QSet<QString> labels;
        while (!reader.atEnd()) {
            reader.readNext();
            refuseDocumentTypes(reader, item.sensePath);
            if (!reader.isStartElement()) {
                continue;
            }
            if (rootId.isNull()) {
                rootId = reader.attributes().value(u"id").toString();
            }
            if (reader.name() == u"cat-xref" && reader.attributes().value(u"code") == code) {
                labels.insert(reader.readElementText(QXmlStreamReader::IncludeChildElements).simplified());
            }
        }
        if (reader.hasError()) {
            throw CorpusError(QStringLiteral("Malformed sense page %1 while reconstructing %2").arg(item.sensePath, code));
        }
        if (rootId != item.senseId) {
            throw CorpusError(QStringLiteral("Indexed sense %1 does not match its page %2 while reconstructing %3").arg(item.senseId, item.sensePath, code));
        }
        if (labels.isEmpty() || labels.contains(QString())) {
            throw CorpusError(QStringLiteral("Indexed sense %1 has no label for %2").arg(item.senseId, code));
        }
        titles.unite(labels);
        const QString identity = item.senseId + u'\n' + item.display;
        if (seen.contains(identity)) {
            continue;
        }
        seen.insert(identity);
        page.results.push_back({item.record, item.senseId, item.sensePath, item.display, displayLabel(item.display)});
    }
    if (titles.size() != 1 || page.results.empty()) {
        QStringList sorted(titles.cbegin(), titles.cend());
        sorted.sort();
        throw CorpusError(QStringLiteral("Cannot reconstruct %1 unambiguously: labels [%2], %3 indexed senses")
                              .arg(code, sorted.join(QStringLiteral(", ")))
                              .arg(page.results.size()));
    }
    page.title = *titles.cbegin();
    return page;
}

QByteArray ReconstructedCategory::xml() const
{
    QByteArray out;
    QXmlStreamWriter writer(&out);
    writer.writeStartDocument();
    writer.writeStartElement(QStringLiteral("thes"));
    writer.writeAttribute(QStringLiteral("id"), code);
    writer.writeAttribute(QStringLiteral("reconstructed"), QStringLiteral("true"));
    writer.writeAttribute(QStringLiteral("recovery-version"), QString::number(Thesaurus::ReconstructionVersion));
    writer.writeStartElement(QStringLiteral("parent"));
    writer.writeTextElement(QStringLiteral("id"), QString());
    writer.writeTextElement(QStringLiteral("description"), RootTitle);
    writer.writeEndElement();
    writer.writeStartElement(QStringLiteral("me"));
    writer.writeTextElement(QStringLiteral("id"), code);
    writer.writeTextElement(QStringLiteral("description"), title);
    writer.writeEndElement();
    writer.writeStartElement(QStringLiteral("reconstruction"));
    writer.writeAttribute(QStringLiteral("hierarchy"), QStringLiteral("unavailable"));
    writer.writeCharacters(QStringLiteral("Reconstructed from the original category labels and indexed word associations. "
                                          "The original category page and its hierarchy details are unavailable."));
    writer.writeEndElement();
    writer.writeStartElement(QStringLiteral("results"));
    writer.writeAttribute(QStringLiteral("count"), QString::number(results.size()));
    for (const ReconstructedResult &result : results) {
        writer.writeStartElement(QStringLiteral("result"));
        writer.writeAttribute(QStringLiteral("guid"), result.senseId);
        writer.writeAttribute(QStringLiteral("source-row"), QString::number(result.record));
        writer.writeAttribute(QStringLiteral("collection"), QStringLiteral("as"));
        writer.writeAttribute(QStringLiteral("path"), result.sensePath);
        writer.writeTextElement(QStringLiteral("label"), result.label);
        writer.writeStartElement(QStringLiteral("display"));
        copyMarkup(result.display, writer);
        writer.writeEndElement();
        writer.writeEndElement();
    }
    writer.writeEndElement();
    writer.writeEndElement();
    writer.writeEndDocument();
    return out;
}

QByteArray ReconstructedCategory::provenanceJson() const
{
    QJsonArray labelSources;
    QJsonArray rows;
    QJsonArray senses;
    for (const ReconstructedResult &result : results) {
        labelSources.append(QString(QStringLiteral("cald3.data/as.skn/") + result.sensePath));
        rows.append(qint64(result.record));
        senses.append(result.senseId);
    }
    const QJsonObject object{
        {QStringLiteral("code"), code},
        {QStringLiteral("title"), title},
        {QStringLiteral("path"), categoryPath(code)},
        {QStringLiteral("reconstructed"), true},
        {QStringLiteral("hierarchy"), QStringLiteral("unavailable")},
        {QStringLiteral("recovery_version"), Thesaurus::ReconstructionVersion},
        {QStringLiteral("source_index"), QStringLiteral("cald3.data/st.skn/arl.skn/idx_index.skn/wordlist/tok.skn")},
        {QStringLiteral("source_records"), QStringLiteral("cald3.data/st.skn/arl.skn")},
        {QStringLiteral("label_sources"), labelSources},
        {QStringLiteral("source_rows"), rows},
        {QStringLiteral("sense_ids"), senses},
        {QStringLiteral("result_count"), qint64(results.size())},
        {QStringLiteral("sha256"), QString::fromLatin1(QCryptographicHash::hash(xml(), QCryptographicHash::Sha256).toHex())},
    };
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QStringList Thesaurus::exportReconstructed(const Corpus &corpus, const SearchIndex &index, const QString &folder)
{
    const QString target = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
    // Resolve symbolic links through the deepest existing ancestor.
    QString existing = target;
    while (!QFileInfo::exists(existing) && existing != QDir::rootPath()) {
        existing = QFileInfo(existing).path();
    }
    const QString resolved = QDir::cleanPath(QFileInfo(existing).canonicalFilePath() + target.mid(existing.size()));
    const QString root = QFileInfo(corpus.root()).canonicalFilePath();
    if (inside(target, root) || inside(resolved, root)) {
        throw CorpusError(QStringLiteral("Export reconstructed pages outside the original CALD3 folder"));
    }
    // Everything is computed first, so invalid evidence writes nothing.
    std::vector<ReconstructedCategory> pages;
    for (const QString &code : reconstructableCodes()) {
        if (corpus.find(QStringLiteral("st"), categoryPath(code)) < 0) {
            pages.push_back(reconstruct(corpus, index, code));
        }
    }
    QJsonArray provenance;
    QStringList codes;
    const auto write = [&](const QString &relative, const QByteArray &content) {
        const QString path = QDir(resolved).filePath(relative);
        if (!QDir().mkpath(QFileInfo(path).path())) {
            throw CorpusError(QStringLiteral("Cannot create %1").arg(QFileInfo(path).path()));
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size() || !file.commit()) {
            throw CorpusError(QStringLiteral("Cannot write %1: %2").arg(path, file.errorString()));
        }
    };
    for (const ReconstructedCategory &page : pages) {
        write(categoryPath(page.code), page.xml());
        provenance.append(QJsonDocument::fromJson(page.provenanceJson()).object());
        codes.append(page.code);
    }
    write(QStringLiteral("provenance.json"),
          QJsonDocument(QJsonObject{{QStringLiteral("format"), 1}, {QStringLiteral("pages"), provenance}}).toJson(QJsonDocument::Indented));
    return codes;
}

}
