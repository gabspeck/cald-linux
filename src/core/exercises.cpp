#include "exercises.h"

#include <QRegularExpression>
#include <QStringDecoder>

#include "corpus.h"
#include "corpuserror.h"
#include "virtualfiles.h"

namespace cald {

const QStringList &exerciseSections()
{
    static const QStringList sections{QStringLiteral("Grammar"), QStringLiteral("Vocabulary"), QStringLiteral("Pictures"),
                                      QStringLiteral("Exam practice")};
    return sections;
}

QString exercisePolicy()
{
    return QStringLiteral("default-src 'none'; script-src cald:; style-src cald: 'unsafe-inline'; img-src cald:; frame-src cald:; "
                          "font-src cald:; media-src cald:; base-uri 'none'; form-action 'none'");
}

std::vector<Exercise> exerciseMenu(const Corpus &corpus)
{
    QString source = QString::fromUtf8(corpus.chromeMember(QStringLiteral("cald3"), QStringLiteral("content/popup/exercises_menu.xul")));
    static const QRegularExpression comments(QStringLiteral("<!--.*?-->"), QRegularExpression::DotMatchesEverythingOption);
    source.remove(comments);
    static const QRegularExpression tags(QStringLiteral(R"re(<(hbox|button)\b([^>]*)>)re"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression attribute(QStringLiteral(R"re(([\w:-]+)="([^"]*)")re"));
    static const QRegularExpression sectionId(QStringLiteral("^cald-ex-hbox-([0-3])$"));
    static const QRegularExpression loadCall(QStringLiteral(R"re(loadExercises\(this,\s*(\d)\))re"));
    std::vector<Exercise> items;
    int section = -1;
    QString group;
    for (const QRegularExpressionMatch &tag : tags.globalMatch(source)) {
        QHash<QString, QString> values;
        for (const QRegularExpressionMatch &a : attribute.globalMatchView(tag.capturedView(2))) {
            values.insert(a.captured(1), a.captured(2));
        }
        if (tag.captured(1) == u"hbox") {
            const QRegularExpressionMatch id = sectionId.match(values.value(QStringLiteral("id")));
            if (id.hasMatch()) {
                section = id.captured(1).toInt();
                group.clear();
            }
            continue;
        }
        const QString command = values.value(QStringLiteral("oncommand"));
        const QRegularExpressionMatch kind = loadCall.match(command);
        if (command.contains(u"setSubMenuChoice(this)") && !kind.hasMatch()) {
            group = values.value(QStringLiteral("label"));
        } else if (kind.hasMatch() && section >= 0) {
            items.push_back({section, group, values.value(QStringLiteral("label")), cleanPath(values.value(QStringLiteral("exid"))), kind.captured(1).toInt()});
        }
    }
    if (items.empty()) {
        throw CorpusError(QStringLiteral("The exercise menu lists no exercises"));
    }
    return items;
}

QHash<QString, int> exercisePageCounts(const Corpus &corpus)
{
    QHash<QString, int> counts;
    static const QRegularExpression entry(QStringLiteral(R"re('([\w.]+)':\s*(\d+))re"));
    for (const char *member : {"voc.js", "gram.js"}) {
        const QString text = QString::fromUtf8(corpus.customMember(QString::fromLatin1(member)));
        for (const QRegularExpressionMatch &match : entry.globalMatch(text)) {
            counts.insert(match.captured(1), match.captured(2).toInt());
        }
    }
    return counts;
}

QStringList exercisePages(const Exercise &exercise, const QHash<QString, int> &counts)
{
    const QStringList parts = exercise.path.split(u'/');
    const QString folder = parts.size() >= 2 ? parts.at(parts.size() - 2) : QString();
    const int count = counts.value(folder);
    const qsizetype extension = exercise.path.lastIndexOf(QStringLiteral(".htm"));
    if (exercise.kind == Exercise::Picture || count <= 0 || extension < 2) {
        return {exercise.path};
    }
    const QString prefix = exercise.path.left(extension - 2);
    QStringList pages;
    for (int index = 0; index < count; ++index) {
        pages.append(prefix + QStringLiteral("%1.html").arg(index, 2, 10, QLatin1Char('0')));
    }
    return pages;
}

QByteArray adaptExercisePage(const QByteArray &page)
{
    // The pages are UTF-8 or Windows-1252.
    QString text;
    auto utf8 = QStringDecoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    text = utf8.decode(page);
    if (utf8.hasError()) {
        auto latin = QStringDecoder("windows-1252");
        text = latin.isValid() ? latin.decode(page) : QString::fromLatin1(page);
    }
    // The map pages open graphics.js without closing the tag; the shim draws
    // the outlines it provided.
    static const QRegularExpression graphics(QStringLiteral(R"re(<script\b[^>]*graphics\.js[^>]*>(\s*</script>)?)re"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression charset(QStringLiteral(R"re(<meta\b[^>]*charset[^>]*>)re"), QRegularExpression::CaseInsensitiveOption);
    text.remove(graphics);
    text.remove(charset);
    text.replace(QStringLiteral("chrome://cald3/"), QStringLiteral("cald://chrome/cald3/"));
    text.replace(QStringLiteral("chrome://plugs/"), QStringLiteral("cald://chrome/plugs/"));
    QString head = QStringLiteral(R"(<meta charset="utf-8"><meta http-equiv="Content-Security-Policy" content="%1">)").arg(exercisePolicy());
    if (text.contains(QStringLiteral("top.LoadManager.onLoad"))) {
        head += QStringLiteral(R"(<script src="cald://chrome/cald3/content/js/exercise.js"></script>)");
    }
    head += QStringLiteral(R"(<script src="cald://asset/exercise-shim.js"></script><script src="cald://asset/selection.js" defer></script>)");
    static const QRegularExpression headTag(QStringLiteral(R"re(<head\b[^>]*>)re"), QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = headTag.match(text);
    if (match.hasMatch()) {
        text.insert(match.capturedEnd(), head);
    } else {
        text.prepend(head);
    }
    return text.toUtf8();
}

QByteArray adaptExerciseEngine(const QByteArray &script)
{
    QByteArray adapted = script;
    for (const QByteArray &call : {QByteArray(R"(setTimeout( "CTimerTick( );", 10))"), QByteArray(R"(setTimeout( "CTimerTick();", 10))")}) {
        if (!adapted.contains(call)) {
            throw CorpusError(QStringLiteral("Unexpected exercise engine: timer call not found"));
        }
        adapted.replace(call, "setTimeout( CTimerTick, 10)");
    }
    return adapted;
}

}
