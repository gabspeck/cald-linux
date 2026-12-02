#pragma once

#include <QString>

namespace bench {
int runMemoryChild(const QString &corpusRoot, const QString &indexFile);
// 500 OED2 lookups and navigations with OED2 active and CALD3 open beside it
// (when `corpusRoot` is given); prints {"oed_memory": {...}} with the peak
// private memory against the 200 MB limit.
int runOedMemoryChild(const QString &corpusRoot, const QString &source, const QString &oedIndex);
}
