#pragma once

#include <QJsonArray>
#include <QString>

#include <utility>
#include <vector>

namespace cald {

class Corpus;

// An array literal assigned to `name` in an original custom script
// (chrome://custom/content/<member>), parsed as JSON. Throws CorpusError
// when the script or the array is missing or malformed.
QJsonArray sourceArray(const Corpus &corpus, const QString &member, const QString &name);

// One advanced-search filter of the original form (g_AS_Array in as.js):
// its name and its values, each a label and the index token it adds.
struct AdvancedFilter {
    QString name;
    std::vector<std::pair<QString, QString>> values;
};
std::vector<AdvancedFilter> advancedFilters(const Corpus &corpus);

// A study page of the original Study Pages popup (study_pages.js): group 0
// (aTopStudy, vocabulary, grammar and pronunciation) or 1 (aBottomStudy,
// general information), its row in the group, title and PDF in study_pages.
struct StudyTopic {
    int group;
    int row;
    QString title;
    QString path;
};
std::vector<StudyTopic> studyTopics(const Corpus &corpus);

// The original help centre's contents (help.skn whxdata/whtdata0.xml):
// books with their topics, in order. `url` is a help.skn path, empty for books.
struct HelpNode {
    QString name;
    QString url;
    std::vector<HelpNode> children;
};
std::vector<HelpNode> helpContents(const Corpus &corpus);

// The original doAdvSearch: the optional words and each chosen value's token,
// joined into one query for the advanced-search index.
QString advancedQuery(const QString &words, const QStringList &tokens);

}
