#pragma once

#include <memory>

#include "entrydocument.h"

namespace cald {

class Corpus;
class SearchIndex;

/*
 * A script-free HTML page of the corpus (word building, verb endings) as an
 * EntryDocument, so it is shown, selected, copied and read by screen readers
 * like an entry. The page's own colors are dropped in favor of the theme.
 * Table rows become one paragraph each, cells separated by tabs. Links with a
 * source `url` attribute (word-building pages) become links to the entry and
 * element with that url.
 *
 * `entryId` of the result is "<collection>/<path>"; `title` is the page's
 * <title>. Throws CorpusError for a missing page.
 */
std::unique_ptr<EntryDocument> buildHtmlDocument(const Corpus &corpus, const SearchIndex &index, const QString &collection, const QString &path,
                                                 const EntryStyle &style);

}
