#pragma once

#include <QString>

namespace bench {

// Why OED2 results of a run would not be comparable: no OED2 source, or no
// current index for it at `index` (default: the application's cache). Empty
// when the disc and its index are complete and current. Sets `indexFile` to
// the index measured.
QString oedProblem(const QString &source, const QString &index, QString *indexFile = nullptr);

/*
 * Child: the OED2 workloads with OED2 active (and CALD3 open beside it when
 * `corpus` is given, for Back across dictionaries), in an entry view with a
 * frame meter. Prints one JSON line of oed_* sample arrays (ms):
 *   oed_lookup         query to its first result's entry shown at its sense
 *   oed_navigation     a cross-reference, Back and Forward to the destination shown
 *   oed_cross_back     Back from an OED2 entry to the CALD3 entry before it
 *   oed_entry_largest  "set", "run", "take", "go", "stand" at their last sense: request to first frame
 *   oed_scroll_frame   frame intervals while scrolling "set v.¹"
 *   oed_typing         keystroke to the word list positioned (headword prefixes)
 *   oed_query, oed_query_wildcard, oed_wildcard_complete, oed_full_text   engine times
 */
int runOedChild(const QString &source, const QString &index, const QString &corpus, int samples);

// Child: launch with OED2 active (--oed) to a focused search field with its
// index ready, then a first lookup; prints launch_ms and first_lookup_ms.
int runOedLaunchChild(const QString &source, const QString &index, const QString &query);

}
