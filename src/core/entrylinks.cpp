#include "entrylinks.h"

#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

#include "corpuserror.h"
#include "validation.h"
#include "virtualfiles.h"

namespace cald {

namespace {

QString encode(const QString &value)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(value));
}

QString decode(QStringView value)
{
    return QUrl::fromPercentEncoding(value.toUtf8());
}

CorpusError invalid(const QString &why)
{
    return CorpusError(QStringLiteral("Invalid link: %1").arg(why));
}

void checkCode(const QString &code)
{
    // The characters the supplied SMART codes use ("F+B", "F%H", "F_", "F~").
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9#$%+_~-]{1,12}$"));
    if (!pattern.match(code).hasMatch()) {
        throw invalid(QStringLiteral("SMART code %1").arg(code));
    }
}

}

QString entryLink(const QString &entryId, const QString &focus)
{
    return QStringLiteral("cald:entry/") + entryId + (focus.isEmpty() ? QString() : u'#' + encode(focus));
}

QString oedEntryLink(const QString &entryId, const QString &focus)
{
    return QStringLiteral("cald:oed/") + entryId + (focus.isEmpty() || focus == entryId ? QString() : u'#' + focus);
}

QString categoryLink(const QString &code, const QStringList &also)
{
    return QStringLiteral("cald:category/") + encode(code) + (also.isEmpty() ? QString() : QStringLiteral("?also=") + encode(also.join(u',')));
}

QString actionLink(const QString &action, const QList<std::pair<QString, QString>> &arguments)
{
    QString link = QStringLiteral("cald:action/") + action;
    for (qsizetype i = 0; i < arguments.size(); ++i) {
        link += (i ? u'&' : u'?') + arguments.at(i).first + u'=' + encode(arguments.at(i).second);
    }
    return link;
}

EntryLink parseEntryLink(const QString &link)
{
    if (!link.startsWith(u"cald:") || link.size() > 4096) {
        throw invalid(link.left(80));
    }
    const QStringView rest = QStringView(link).mid(5);
    const qsizetype slash = rest.indexOf(u'/');
    if (slash < 0) {
        throw invalid(link.left(80));
    }
    const QStringView kind = rest.left(slash);
    QStringView body = rest.mid(slash + 1);
    QStringView fragment;
    QStringView query;
    if (const qsizetype hash = body.indexOf(u'#'); hash >= 0) {
        fragment = body.mid(hash + 1);
        body = body.left(hash);
    }
    if (const qsizetype question = body.indexOf(u'?'); question >= 0) {
        query = body.mid(question + 1);
        body = body.left(question);
    }
    EntryLink result;
    QStringList keys;
    if (!query.isEmpty()) {
        for (QStringView pair : query.split(u'&')) {
            const qsizetype equals = pair.indexOf(u'=');
            if (equals <= 0) {
                throw invalid(QStringLiteral("malformed arguments"));
            }
            const QString key = pair.left(equals).toString();
            const QString value = decode(pair.mid(equals + 1));
            if (result.args.contains(key)) {
                throw invalid(QStringLiteral("repeated argument %1").arg(key));
            }
            if (value.size() > 1000) {
                throw invalid(QStringLiteral("argument %1 is too long").arg(key));
            }
            result.args.insert(key, value);
            keys.append(key);
        }
    }
    const QSet<QString> given(keys.cbegin(), keys.cend());

    if (kind == u"entry") {
        result.kind = EntryLink::Kind::Entry;
        result.target = body.toString();
        idPath(result.target);
        result.fragment = decode(fragment);
        if (!result.fragment.isEmpty()) {
            idPath(result.fragment);
        }
        if (!given.isEmpty()) {
            throw invalid(QStringLiteral("entry links take no arguments"));
        }
        return result;
    }
    if (kind == u"oed") {
        static const QRegularExpression entry(QStringLiteral("^e\\d{1,7}$"));
        static const QRegularExpression anchor(QStringLiteral("^e\\d{1,7}\\.q?\\d{1,6}$"));
        result.kind = EntryLink::Kind::Entry;
        result.oed = true;
        result.target = body.toString();
        result.fragment = fragment.toString();
        if (!entry.match(result.target).hasMatch() || !given.isEmpty()
            || (!result.fragment.isEmpty() && (!anchor.match(result.fragment).hasMatch() || !result.fragment.startsWith(result.target + u'.')))) {
            throw invalid(QStringLiteral("OED2 entry %1").arg(link.left(80)));
        }
        return result;
    }
    if (kind == u"category") {
        result.kind = EntryLink::Kind::Category;
        result.target = decode(body);
        checkCode(result.target);
        if (!(given.isEmpty() || given == QSet<QString>{QStringLiteral("also")}) || !fragment.isEmpty()) {
            throw invalid(QStringLiteral("category arguments"));
        }
        for (const QString &code : result.args.value(QStringLiteral("also")).split(u',', Qt::SkipEmptyParts)) {
            checkCode(code);
        }
        return result;
    }
    if (kind != u"action" || !fragment.isEmpty()) {
        throw invalid(link.left(80));
    }
    result.kind = EntryLink::Kind::Action;
    result.target = body.toString();
    static const QHash<QString, QSet<QString>> allowed{
        {QStringLiteral("lookup"), {QStringLiteral("text")}},
        {QStringLiteral("play"), {QStringLiteral("path")}},
        {QStringLiteral("note"), {QStringLiteral("id"), QStringLiteral("sense")}},
        {QStringLiteral("record"), {QStringLiteral("id"), QStringLiteral("word"), QStringLiteral("uk"), QStringLiteral("us")}},
        {QStringLiteral("select"), {QStringLiteral("id")}},
        {QStringLiteral("help"), {QStringLiteral("topic")}},
        {QStringLiteral("supplement"), {QStringLiteral("collection"), QStringLiteral("path")}},
        {QStringLiteral("picture"), {QStringLiteral("row"), QStringLiteral("area")}},
        {QStringLiteral("study"), {QStringLiteral("group"), QStringLiteral("row")}},
        {QStringLiteral("external"), {QStringLiteral("url")}},
        {QStringLiteral("expand"), {QStringLiteral("key")}}, // open or close a supplement panel
        {QStringLiteral("more"), {QStringLiteral("count")}},  // show more expanded search results
    };
    const auto expected = allowed.constFind(result.target);
    if (expected == allowed.cend() || *expected != given) {
        throw invalid(QStringLiteral("unknown or malformed action %1").arg(result.target));
    }
    const QHash<QString, QString> &a = result.args;
    const QString &action = result.target;
    static const QRegularExpression digits(QStringLiteral("^\\d{1,7}$"));
    static const QRegularExpression topic(QStringLiteral("^[a-z][a-z-]{0,39}$"));
    if (action == u"note" || action == u"record" || action == u"select") {
        idPath(a.value(QStringLiteral("id")));
    }
    if (action == u"note") {
        idPath(a.value(QStringLiteral("sense")));
    }
    if (action == u"lookup" && a.value(QStringLiteral("text")).trimmed().isEmpty()) {
        throw invalid(QStringLiteral("empty lookup"));
    }
    if (action == u"play" || action == u"supplement") {
        cleanPath(a.value(QStringLiteral("path")));
    }
    if (action == u"record") {
        for (const QString &key : {QStringLiteral("uk"), QStringLiteral("us")}) {
            if (!a.value(key).isEmpty()) {
                cleanPath(a.value(key));
            }
        }
    }
    if (action == u"supplement" && a.value(QStringLiteral("collection")) != u"extra/wordbuild" && a.value(QStringLiteral("collection")) != u"extra/vending") {
        throw invalid(QStringLiteral("supplement collection"));
    }
    if (action == u"picture" && (!digits.match(a.value(QStringLiteral("row"))).hasMatch() || !digits.match(a.value(QStringLiteral("area"))).hasMatch())) {
        throw invalid(QStringLiteral("picture target"));
    }
    if (action == u"more" && (!digits.match(a.value(QStringLiteral("count"))).hasMatch() || a.value(QStringLiteral("count")).toInt() == 0)) {
        throw invalid(QStringLiteral("result count"));
    }
    if (action == u"study"
        && ((a.value(QStringLiteral("group")) != u"0" && a.value(QStringLiteral("group")) != u"1") || !digits.match(a.value(QStringLiteral("row"))).hasMatch()
            || a.value(QStringLiteral("row")).toInt() > 31)) {
        throw invalid(QStringLiteral("study topic"));
    }
    if (action == u"help" && !topic.match(a.value(QStringLiteral("topic"))).hasMatch()) {
        throw invalid(QStringLiteral("help topic"));
    }
    static const QRegularExpression panelKey(QStringLiteral("^[A-Za-z0-9]{1,16}$"));
    if (action == u"expand" && !panelKey.match(a.value(QStringLiteral("key"))).hasMatch()) {
        throw invalid(QStringLiteral("panel key"));
    }
    if (action == u"external") {
        const QUrl url(a.value(QStringLiteral("url")), QUrl::StrictMode);
        if ((url.scheme() != u"http" && url.scheme() != u"https") || url.host().isEmpty() || !url.userInfo().isEmpty()) {
            throw invalid(QStringLiteral("external link"));
        }
    }
    return result;
}

}
