#include "validation.h"

#include <QCryptographicHash>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QSet>
#include <QXmlStreamReader>

#include "corpus.h"
#include "corpuserror.h"
#include "corpuslocation.h"

namespace cald {

QString idPath(const QString &identifier)
{
    const bool digits = std::all_of(identifier.cbegin(), identifier.cend(), [](QChar c) { return c >= u'0' && c <= u'9'; });
    if (identifier.size() != 9 || !digits) {
        throw CorpusError(QStringLiteral("Invalid source identifier %1").arg(identifier));
    }
    return identifier.left(5) + u'/' + identifier.left(7) + u'/' + identifier + QStringLiteral(".xml");
}

QString categoryPath(const QString &code)
{
    if (code.isEmpty() || code.contains(u'/') || code.contains(u'\\') || code == u"." || code == u"..") {
        throw CorpusError(QStringLiteral("Invalid SMART category code %1").arg(code));
    }
    return code.leftJustified(4, u'_', true) + u'/' + code + QStringLiteral(".xml");
}

namespace {

const QString Recovery = QStringLiteral("Check this resource against the original distribution; reselect a complete corpus if files are missing.");

struct Reference {
    QString collection;
    QString path;
    QString kind;
};

// The cross-references a source XML element carries.
void collectReferences(const QXmlStreamReader &reader, QList<Reference> &out)
{
    const QStringView tag = reader.name();
    const QXmlStreamAttributes attributes = reader.attributes();
    if (tag == u"include" && attributes.hasAttribute(u"path")) {
        out.append({QStringLiteral("fs/include"), attributes.value(u"path").toString(), QStringLiteral("include")});
    } else if (tag == u"x" && attributes.hasAttribute(u"ref_entry")) {
        out.append({QStringLiteral("fs"), idPath(attributes.value(u"ref_entry").toString()), QStringLiteral("entry reference")});
    } else if (tag == u"spoken-pron" && attributes.hasAttribute(u"file")) {
        out.append({QStringLiteral("sound"), attributes.value(u"file").toString(), QStringLiteral("pronunciation")});
    } else if (tag == u"cat-xref" && attributes.hasAttribute(u"code")) {
        out.append({QStringLiteral("st"), categoryPath(attributes.value(u"code").toString()), QStringLiteral("SMART category")});
    } else if (tag == u"sk_img" && attributes.hasAttribute(u"file")) {
        // Supplement icons name their page after the first slash; entries
        // spell verb endings "vendings/V…" while the collection is vending.
        const QString value = attributes.value(u"file").toString();
        const QString name = value.section(u'/', 1) + QStringLiteral(".HTM");
        if (value.startsWith(u"wordbuild/")) {
            out.append({QStringLiteral("extra/wordbuild"), name, QStringLiteral("word building")});
        } else if (value.startsWith(u"vendings/") || value.startsWith(u"vending/")) {
            out.append({QStringLiteral("extra/vending"), name, QStringLiteral("verb endings")});
        }
    }
}

QList<Reference> parseReferences(const QByteArray &xml)
{
    QList<Reference> references;
    QXmlStreamReader reader(xml);
    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
            throw CorpusError(QStringLiteral("XML document types and entities are not permitted"));
        }
        if (token == QXmlStreamReader::StartElement) {
            collectReferences(reader, references);
        }
    }
    if (reader.hasError()) {
        throw CorpusError(QStringLiteral("Malformed XML at line %1: %2").arg(reader.lineNumber()).arg(reader.errorString()));
    }
    return references;
}

const QSet<QString> &xmlCollections()
{
    static const QSet<QString> names{QStringLiteral("fs"), QStringLiteral("popup_fs"), QStringLiteral("fs/include"), QStringLiteral("as"),
                                     QStringLiteral("st")};
    return names;
}

}

QJsonObject validateCorpus(const Corpus &corpus, QIODevice *resourceManifest, const ValidationProgress &progress)
{
    QJsonObject collections;
    QJsonArray errors;
    QMap<QString, qint64> referenceCounts;
    auto addError = [&](const QString &collection, const QString &resource, const QString &message, const QString &recovery) {
        QJsonObject error{{QStringLiteral("collection"), collection}, {QStringLiteral("message"), message},
                          {QStringLiteral("recovery"), recovery}};
        if (!resource.isEmpty()) {
            error.insert(QStringLiteral("resource"), resource);
        }
        errors.append(error);
    };
    // Path maps of reference targets, resolved once and reused.
    auto exists = [&](const QString &collection, const QString &path) {
        return corpus.collection(collection).find(path) >= 0;
    };

    for (const QString &name : Corpus::collectionNames()) {
        qint64 resources = 0;
        qint64 bytes = 0;
        qint64 blocks = 0;
        qint64 failures = 0;
        try {
            const VirtualFiles &files = corpus.collection(name);
            if (const CompressedColumn *column = files.files().compressedColumn(files.contentField())) {
                for (qsizetype i = 0; i < column->blockCount(); ++i) {
                    column->block(i);
                }
                blocks = column->blockCount();
            }
            const qint64 total = files.fileCount();
            files.pathMap(); // duplicate or unsafe paths fail the collection
            for (qint64 row = 0; row < total; ++row) {
                ++resources;
                QString path;
                try {
                    path = files.filePath(row);
                    const QByteArray content = files.content(row);
                    bytes += content.size();
                    if (resourceManifest) {
                        const QJsonObject line{{QStringLiteral("collection"), name},
                                               {QStringLiteral("path"), path},
                                               {QStringLiteral("size"), content.size()},
                                               {QStringLiteral("sha256"), QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex())}};
                        resourceManifest->write(QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n');
                    }
                    if (xmlCollections().contains(name) && path.endsWith(u".xml", Qt::CaseInsensitive)) {
                        for (const Reference &reference : parseReferences(content)) {
                            ++referenceCounts[reference.kind];
                            if (!exists(reference.collection, reference.path)) {
                                throw CorpusError(QStringLiteral("Unresolved %1: %2/%3").arg(reference.kind, reference.collection, reference.path));
                            }
                        }
                    }
                } catch (const CorpusError &error) {
                    ++failures;
                    addError(name, path, error.message(), Recovery);
                }
                if (progress && (row % 4096 == 0 || row + 1 == total)) {
                    progress(name, row + 1, total);
                }
            }
        } catch (const CorpusError &error) {
            ++failures;
            addError(name, QString(), error.message(), QStringLiteral("Restore this collection from the original distribution, then run validation again."));
        }
        collections.insert(name, QJsonObject{{QStringLiteral("resources"), resources},
                                             {QStringLiteral("bytes"), bytes},
                                             {QStringLiteral("compressed_blocks"), blocks},
                                             {QStringLiteral("errors"), failures}});
    }
    QJsonObject counts;
    for (auto it = referenceCounts.cbegin(); it != referenceCounts.cend(); ++it) {
        counts.insert(it.key(), it.value());
    }
    return QJsonObject{
        {QStringLiteral("format"), 1},
        {QStringLiteral("collections"), collections},
        {QStringLiteral("errors"), errors},
        {QStringLiteral("reference_counts"), counts},
        {QStringLiteral("reference_scope"),
         QStringLiteral("XML include, entry, pronunciation, SMART, word-building and verb-ending references; HTML and script content is "
                        "checked by its own feature tests.")},
        {QStringLiteral("ok"), errors.isEmpty()},
    };
}

QJsonObject originalManifest(const QString &root)
{
    QJsonObject files;
    for (const OriginalFile &original : originalFiles(root)) {
        QFile file(root + u'/' + original.relativePath);
        if (!file.open(QIODevice::ReadOnly)) {
            throw CorpusError(QStringLiteral("Cannot read %1: %2").arg(file.fileName(), file.errorString()));
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(&file);
        files.insert(original.relativePath, QJsonObject{{QStringLiteral("size"), original.size},
                                                        {QStringLiteral("sha256"), QString::fromLatin1(hash.result().toHex())}});
    }
    return QJsonObject{{QStringLiteral("format"), 1}, {QStringLiteral("files"), files}};
}

QJsonObject compareManifest(const QString &root, const QJsonObject &expected)
{
    if (expected.value(u"format").toInt() != 1) {
        throw CorpusError(QStringLiteral("Unrecognized manifest format"));
    }
    const QJsonObject before = expected.value(u"files").toObject();
    const QJsonObject after = originalManifest(root).value(u"files").toObject();
    QStringList added;
    QStringList missing;
    QStringList changed;
    for (auto it = after.begin(); it != after.end(); ++it) {
        if (!before.contains(it.key())) {
            added.append(it.key());
        } else if (before.value(it.key()) != it.value()) {
            changed.append(it.key());
        }
    }
    for (auto it = before.begin(); it != before.end(); ++it) {
        if (!after.contains(it.key())) {
            missing.append(it.key());
        }
    }
    return QJsonObject{{QStringLiteral("added"), QJsonArray::fromStringList(added)},
                       {QStringLiteral("missing"), QJsonArray::fromStringList(missing)},
                       {QStringLiteral("changed"), QJsonArray::fromStringList(changed)}};
}

}
