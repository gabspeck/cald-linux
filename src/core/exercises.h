#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <vector>

namespace cald {

class Corpus;

/*
 * The exercises: the menu of the original exercises_menu.xul (sections,
 * groups and items in their order), the pages each item cycles through with
 * More (ex_standard.js), and the adaptations that let the original pages run
 * the original engine (cald3.jar exercise.js) under a content policy that
 * forbids inline code and string evaluation.
 */
struct Exercise {
    int section;   // 0 Grammar, 1 Vocabulary, 2 Pictures, 3 Exam practice
    QString group; // submenu, or empty
    QString label;
    QString path;  // exercises collection
    int kind;      // TextWithMore, Text or Picture

    enum Kind { TextWithMore = 0, Text = 1, Picture = 2 };
};

// Section titles, by Exercise::section.
const QStringList &exerciseSections();

std::vector<Exercise> exerciseMenu(const Corpus &corpus);

// Pages per grammar and vocabulary exercise folder (gAvoc and gAgram).
QHash<QString, int> exercisePageCounts(const Corpus &corpus);

// The pages More cycles through, in order; one page for most exercises.
QStringList exercisePages(const Exercise &exercise, const QHash<QString, int> &counts);

// Serves an original exercise page: UTF-8, chrome:// links to the cald:
// scheme, the engine (when the page uses it), the shim and the selection
// script, under a content policy without inline scripts.
QByteArray adaptExercisePage(const QByteArray &page);

// exercise.js restarts its timer with setTimeout("CTimerTick()"); passes
// the function instead. Throws CorpusError for an unexpected engine.
QByteArray adaptExerciseEngine(const QByteArray &script);

// The content policy of exercise pages.
QString exercisePolicy();

}
