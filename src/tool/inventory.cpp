#include "inventory.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

#include "corpuserror.h"
#include "table.h"
#include "ziparchive.h"

namespace cald {
namespace {
struct Feature {
    QString source;
    qsizetype line;
    QString kind;
    QString description;
    QString capability;
    QString destination;
    QString key() const {
        const QString text = source + u':' + QString::number(line) + u':' + kind + u':' + description;
        return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex().first(16));
    }
};
std::pair<QString, QString> destination(const QString &source)
{
    struct Rule { QStringList tokens; QString capability; QString view; };
    const QList<Rule> rules{
        {{QStringLiteral("exer"), QStringLiteral("ex_standard")}, QStringLiteral("learning-content"), QStringLiteral("Exercises")},
        {{QStringLiteral("study")}, QStringLiteral("learning-content"), QStringLiteral("Study pages")},
        {{QStringLiteral("pron"), QStringLiteral("mp3"), QStringLiteral("sound")}, QStringLiteral("pronunciation-practice"), QStringLiteral("Pronunciation practice")},
        {{QStringLiteral("smart"), QStringLiteral("adv"), QStringLiteral("picture")}, QStringLiteral("lexical-discovery"), QStringLiteral("Discovery")},
        {{QStringLiteral("topic"), QStringLiteral("basket"), QStringLiteral("annotation"), QStringLiteral("option"), QStringLiteral("history"), QStringLiteral("pref")}, QStringLiteral("personal-library"), QStringLiteral("Lists, notes and preferences")},
        {{QStringLiteral("quick"), QStringLiteral("clip"), QStringLiteral("print"), QStringLiteral("super")}, QStringLiteral("desktop-integration"), QStringLiteral("Desktop modes and output")},
        {{QStringLiteral("help"), QStringLiteral("popupmanager"), QStringLiteral("download")}, QStringLiteral("native-application"), QStringLiteral("Application and help")}
    };
    for (const auto &rule : rules) for (const auto &token : rule.tokens) if (source.toLower().contains(token)) return {rule.capability, rule.view};
    return {QStringLiteral("dictionary-lookup"), QStringLiteral("Dictionary and entry actions")};
}
QString read(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw CorpusError(QStringLiteral("Cannot read inventory input: ") + path);
    return QString::fromUtf8(file.readAll());
}
QStringList files(const QString &root, const QStringList &filters)
{
    QStringList paths;
    QDirIterator iterator(root, filters, QDir::Files, QDirIterator::Subdirectories);
    while (iterator.hasNext()) paths.append(iterator.next());
    paths.sort();
    return paths;
}
QString cell(QString text) { return text.replace(u'|', QStringLiteral("&#124;")).replace(u'\n', u' ').replace(u'\r', u' '); }
}

InventoryResult inventory(const QString &root, const QString &evidencePath)
{
    QList<Feature> features;
    const auto scan = [&](const QString &source, QString text) {
        const QRegularExpression comments(QStringLiteral("<!--.*?-->"), QRegularExpression::DotMatchesEverythingOption);
        const auto matches = comments.globalMatch(text);
        QList<QRegularExpressionMatch> found;
        for (const auto &match : matches) found.prepend(match);
        for (const auto &match : found) text.replace(match.capturedStart(), match.capturedLength(), QString(match.captured().count(u'\n'), u'\n'));
        const auto [capability, view] = destination(source);
        const auto add = [&](qsizetype offset, const QString &kind, const QString &description) {
            features.append({source, QStringView(text).first(offset).count(u'\n') + 1, kind, description, capability, view});
        };
        const QRegularExpression tags(QStringLiteral(R"re(<([\w:-]+)\b([^<>]*?)>)re"), QRegularExpression::DotMatchesEverythingOption);
        const QRegularExpression attributes(QStringLiteral(R"re(([\w:-]+)\s*=\s*(["'])(.*?)\2)re"), QRegularExpression::DotMatchesEverythingOption);
        const QSet<QString> controls{QStringLiteral("button"), QStringLiteral("menuitem"), QStringLiteral("checkbox"), QStringLiteral("radio"),
            QStringLiteral("textbox"), QStringLiteral("tab"), QStringLiteral("skquickfind"), QStringLiteral("skhistoryspace")};
        for (const auto &tag : tags.globalMatch(text)) {
            QMap<QString, QString> attrs;
            QMap<QString, QString> actions;
            for (const auto &attribute : attributes.globalMatch(tag.captured(2))) attrs[attribute.captured(1)] = attribute.captured(3);
            for (auto it = attrs.cbegin(); it != attrs.cend(); ++it)
                if (it.key().startsWith(u"on") || it.key() == u"command" || it.key() == u"funcCall") actions.insert(it.key(), it.value());
            if (actions.isEmpty() && !controls.contains(tag.captured(1).toLower().section(u':', -1))) continue;
            QString identity;
            for (const auto &key : {QStringLiteral("label"), QStringLiteral("tooltiptext"), QStringLiteral("id"), QStringLiteral("class")}) {
                identity = attrs.value(key);
                if (!identity.isEmpty()) break;
            }
            if (identity.isEmpty()) identity = tag.captured(1);
            QStringList details;
            for (auto it = actions.cbegin(); it != actions.cend(); ++it) details.append(it.key() + u'=' + it.value());
            add(tag.capturedStart(), QStringLiteral("control"), identity + (details.isEmpty() ? QString() : QStringLiteral("; ") + details.join(QStringLiteral("; "))));
        }
        const QList<std::pair<QString, QString>> patterns{
            {QStringLiteral(R"re(\bfunction\s+([\w$]+)\s*\()re"), QStringLiteral("handler")},
            {QStringLiteral(R"re(<(?:xbl:)?binding\s+id="([^"]+)")re"), QStringLiteral("binding")},
            {QStringLiteral(R"re((?:skpref\.[\w.]+))re"), QStringLiteral("preference")},
            {QStringLiteral(R"re(\b(POPUP_[A-Z_]+|WINDOW_(?:NORMAL|QUICK|SUPER))\s*=)re"), QStringLiteral("mode")}
        };
        for (const auto &[pattern, kind] : patterns) {
            const QRegularExpression regex(pattern);
            QSet<QString> seen;
            for (const auto &match : regex.globalMatch(text)) {
                const QString value = match.lastCapturedIndex() > 0 ? match.captured(1) : match.captured(0);
                if (!seen.contains(value)) { seen.insert(value); add(match.capturedStart(), kind, value); }
            }
        }
        if (source.contains(u"custom.jar")) {
            const QRegularExpression options(QStringLiteral(R"re(\[\s*"([^"\n]+)"\s*,\s*"([^"\n]+)"\s*\])re"));
            for (const auto &match : options.globalMatch(text)) add(match.capturedStart(), QStringLiteral("menu option"), match.captured(1) + QStringLiteral(" -> ") + match.captured(2));
        }
    };
    for (const auto &archive : {QStringLiteral("chrome/cald3.jar"), QStringLiteral("chrome/plugs.jar"), QStringLiteral("cald3.data/custom.jar")}) {
        QFile file(QDir(root).filePath(archive));
        if (!file.open(QIODevice::ReadOnly)) throw CorpusError(QStringLiteral("Cannot read source archive: ") + archive);
        const ZipArchive zip(file.readAll(), archive);
        auto names = zip.names();
        names.sort();
        for (const auto &name : names) if (name.endsWith(u".xml") || name.endsWith(u".xul") || name.endsWith(u".js")) scan(archive + QStringLiteral("!/") + name, QString::fromUtf8(zip.read(name)));
    }
    for (const auto &directory : {QStringLiteral("components"), QStringLiteral("defaults"), QStringLiteral("greprefs")})
        for (const auto &file : files(QDir(root).filePath(directory), {QStringLiteral("*.js")})) scan(QDir(root).relativeFilePath(file), read(file));
    for (const auto &file : files(QDir(root).filePath(QStringLiteral("cald3.data")), {QStringLiteral("config.cf*")})) {
        const QString relative = QDir(root).relativeFilePath(file);
        const auto [capability, view] = destination(relative);
        features.append({relative, 1, QStringLiteral("resource"), relative, capability, view});
    }
    const Table pictures(root, QDir(root).filePath(QStringLiteral("cald3.data/pict.skn/toc.skn")));
    for (qint64 row = 0; row < pictures.count(); ++row) features.append({QStringLiteral("cald3.data/pict.skn/toc.skn/config.cft"), 1,
        QStringLiteral("picture menu"), QStringLiteral("row %1: %2 -> %3").arg(row).arg(pictures.text(row, QStringLiteral("TITLE")), pictures.text(row, QStringLiteral("REF"))),
        QStringLiteral("lexical-discovery"), QStringLiteral("Picture dictionary")});

    QJsonObject evidence;
    if (!evidencePath.isEmpty()) {
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(read(evidencePath).toUtf8(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) throw CorpusError(QStringLiteral("Invalid parity evidence JSON"));
        evidence = document.object();
    }
    QSet<QString> keys;
    for (const auto &feature : features) keys.insert(feature.key());
    const QStringList statuses{QStringLiteral("pending"), QStringLiteral("partial"), QStringLiteral("verified"), QStringLiteral("blocked"), QStringLiteral("excluded"), QStringLiteral("internal")};
    for (auto it = evidence.begin(); it != evidence.end(); ++it) {
        const auto record = it.value().toObject();
        const QString status = record.value(QStringLiteral("status")).toString();
        const QString citation = record.value(QStringLiteral("evidence")).toString();
        if (!keys.contains(it.key()) || record.size() != 2 || !record.contains(QStringLiteral("evidence")) || !statuses.contains(status)
            || (status != u"pending" && citation.trimmed().isEmpty()) || (status == u"excluded" && !citation.contains(u"approved")))
            throw CorpusError(QStringLiteral("Invalid or unknown parity evidence record: ") + it.key());
    }
    QJsonObject totals;
    for (const auto &status : statuses) totals.insert(status, 0);
    QStringList rows;
    for (const auto &feature : features) {
        const auto record = evidence.value(feature.key()).toObject();
        const QString status = record.value(QStringLiteral("status")).toString(QStringLiteral("pending"));
        totals.insert(status, totals.value(status).toInt() + 1);
        QStringList values{feature.key(), feature.source + u':' + QString::number(feature.line), feature.kind, feature.description, feature.capability,
            feature.destination, status, record.value(QStringLiteral("evidence")).toString(QStringLiteral("—"))};
        for (auto &value : values) value = cell(value);
        rows.append(QStringLiteral("| ") + values.join(QStringLiteral(" | ")) + QStringLiteral(" |"));
    }
    QStringList counts;
    for (const auto &status : statuses) counts.append(status + u' ' + QString::number(totals.value(status).toInt()));
    const bool complete = totals.value(QStringLiteral("pending")).toInt() == 0 && totals.value(QStringLiteral("partial")).toInt() == 0 && totals.value(QStringLiteral("blocked")).toInt() == 0;
    QStringList lines{QStringLiteral("# Source feature parity inventory"), QString(),
        QStringLiteral("Generated by `cald-tool inventory --corpus CALD3 --evidence docs/parity-evidence.json --output docs/feature-parity.md`."), QString(),
        QStringLiteral("This inventory includes visible controls, shared handlers and resources. Destinations alone do not establish parity. The evidence overlay supplies each status; excluded records retain the approved scope exception, and internal records identify source runtime plumbing."),
        complete ? QStringLiteral("All source rows have evidence or an approved classification. Manual desktop, accessibility and performance release gates remain separate; see docs/acceptance.md.") : QStringLiteral("No full parity claim is made: unresolved rows remain."), QString(),
        QStringLiteral("Status totals: ") + counts.join(QStringLiteral(", ")) + u'.', QString(),
        QStringLiteral("| ID | Source and line | Kind | Source feature / action | Capability | Native destination | Status | Evidence |"),
        QStringLiteral("| --- | --- | --- | --- | --- | --- | --- | --- |")};
    lines.append(rows);
    return {lines.join(u'\n') + u'\n', {{QStringLiteral("records"), features.size()}, {QStringLiteral("status_totals"), totals}, {QStringLiteral("complete"), complete}}};
}
}
