#include "catalogs.h"

#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringDecoder>

#include "corpus.h"
#include "corpuserror.h"
#include "virtualfiles.h"

namespace cald {

QJsonArray sourceArray(const Corpus &corpus, const QString &member, const QString &name)
{
    const QString text = QString::fromUtf8(corpus.customMember(member));
    const QRegularExpression assignment(QStringLiteral("\\b") + QRegularExpression::escape(name) + QStringLiteral("\\s*=\\s*(\\[.*?\\]);"),
                                        QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch match = assignment.match(text);
    if (!match.hasMatch()) {
        throw CorpusError(QStringLiteral("Missing source array %1 in %2").arg(name, member));
    }
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(match.captured(1).toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !document.isArray()) {
        throw CorpusError(QStringLiteral("Malformed source array %1 in %2: %3").arg(name, member, error.errorString()));
    }
    return document.array();
}

std::vector<AdvancedFilter> advancedFilters(const Corpus &corpus)
{
    std::vector<AdvancedFilter> filters;
    static const QRegularExpression token(QStringLiteral("^\\|\\d{1,3}\\|$"));
    for (const QJsonValue &group : sourceArray(corpus, QStringLiteral("as.js"), QStringLiteral("g_AS_Array"))) {
        const QJsonArray items = group.toArray();
        if (items.size() < 2 || !items.at(0).isString()) {
            throw CorpusError(QStringLiteral("Malformed advanced-search filter in as.js"));
        }
        AdvancedFilter filter{items.at(0).toString(), {}};
        for (qsizetype i = 1; i < items.size(); ++i) {
            const QJsonArray value = items.at(i).toArray();
            if (value.size() != 2 || !token.match(value.at(1).toString()).hasMatch() || value.at(0).toString().isEmpty()) {
                throw CorpusError(QStringLiteral("Malformed value of the advanced-search filter %1").arg(filter.name));
            }
            filter.values.emplace_back(value.at(0).toString(), value.at(1).toString());
        }
        filters.push_back(std::move(filter));
    }
    return filters;
}

std::vector<StudyTopic> studyTopics(const Corpus &corpus)
{
    std::vector<StudyTopic> topics;
    int group = 0;
    for (const char *name : {"aTopStudy", "aBottomStudy"}) {
        int row = 0;
        for (const QJsonValue &value : sourceArray(corpus, QStringLiteral("study_pages.js"), QString::fromLatin1(name))) {
            const QJsonArray item = value.toArray();
            if (item.size() != 2 || item.at(0).toString().isEmpty() || !item.at(1).toString().endsWith(u".pdf", Qt::CaseInsensitive)) {
                throw CorpusError(QStringLiteral("Malformed study page in study_pages.js"));
            }
            topics.push_back({group, row++, item.at(0).toString(), cleanPath(item.at(1).toString())});
        }
        ++group;
    }
    return topics;
}

std::vector<HelpNode> helpContents(const Corpus &corpus)
{
    auto decoder = QStringDecoder("windows-1252");
    const QString source = decoder.isValid() ? decoder.decode(corpus.read(QStringLiteral("help"), QStringLiteral("whxdata/whtdata0.xml")))
                                             : QString::fromLatin1(corpus.read(QStringLiteral("help"), QStringLiteral("whxdata/whtdata0.xml")));
    static const QRegularExpression tag(QStringLiteral(R"re(<(/?)(book|item)\b([^>]*?)(/?)>)re"));
    static const QRegularExpression attribute(QStringLiteral(R"re((\w+)="([^"]*)")re"));
    std::vector<HelpNode> root;
    std::vector<std::vector<HelpNode> *> stack{&root};
    for (const QRegularExpressionMatch &match : tag.globalMatch(source)) {
        if (!match.captured(1).isEmpty()) {
            if (stack.size() > 1) {
                stack.pop_back();
            }
            continue;
        }
        HelpNode node;
        for (const QRegularExpressionMatch &a : attribute.globalMatchView(match.capturedView(3))) {
            if (a.captured(1) == u"name") {
                node.name = a.captured(2);
            } else if (a.captured(1) == u"url") {
                node.url = cleanPath(a.captured(2));
            }
        }
        stack.back()->push_back(std::move(node));
        if (match.captured(2) == u"book" && match.captured(4).isEmpty()) {
            stack.push_back(&stack.back()->back().children);
        }
    }
    if (root.empty()) {
        throw CorpusError(QStringLiteral("The help contents are empty"));
    }
    return root;
}

QString advancedQuery(const QString &words, const QStringList &tokens)
{
    QStringList parts{words.trimmed()};
    parts.append(tokens);
    parts.removeAll(QString());
    return parts.join(u' ');
}

}
