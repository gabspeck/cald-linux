#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QStringList>

#include <functional>
#include <memory>

#include "entrydocument.h"

namespace cald {

class Oed2Data;
class SearchIndex;

/*
 * Builds an OED2 entry (`entry`, an ordinal in `index`) from its SGML as
 * paragraphs: the headword group with its pronunciation in IPA, status signs,
 * variant forms, the etymology in brackets, numbered senses indented by level,
 * notes, quotations with date, author, work, location and text in their own
 * styles, tables with column tab stops, formulas and verse. Entities appear as
 * Unicode, Greek in <gk> as Greek; no element's text is dropped. Resolved
 * cross-references are links (cald:oed/...), unresolved ones plain text.
 * Anchors: the entry ("e<n>"), each sense ("e<n>.<k>", to the next sense) and
 * each quotation ("e<n>.q<k>").
 *
 * With `firstPart` set and `focus` naming a sense of a long entry, only the
 * paragraphs from that sense through about a screen beyond are built (the
 * scanner skips the text before it without building anything) and the
 * document is marked partial, even when it reaches the end of the entry,
 * since the paragraphs before the sense are missing; a full build replaces
 * it. With `firstPart` set and no focus (or the entry's own id), a long entry
 * is built through about a screen from its start, partial when it stops
 * before the end.
 */
std::unique_ptr<EntryDocument> buildOed2EntryDocument(const QByteArray &sgml, const SearchIndex &index, quint32 entry, const EntryStyle &style,
                                                      const EntryOptions &options = {}, const QString &focus = {}, bool firstPart = false);

// Entries whose SGML is longer than this are built in two parts when opened
// at a sense.
inline constexpr qsizetype Oed2FirstPartThreshold = 32 * 1024;

// Every tag name the renderer has a style for: the 88 the disc uses.
QStringList oed2RenderedTags();

// The entry's text as a reader sees it, without markup: entities mapped,
// Greek in <gk> and pronunciations in <ph> transliterated, white space
// collapsed. The rendered text contains every character of it, in order.
QString oed2SourceText(const QByteArray &sgml);

// The rendered text of a document for that comparison: paragraphs joined by
// spaces, layout-only slots removed, white space collapsed.
QString oed2RenderedText(const EntryDocument &document);

/*
 * Renders every entry and checks it (cald-tool oed-validate --render): the
 * rendered text contains every character of oed2SourceText() in order, every
 * tag has a style, and every pronunciation symbol is in the phonetics table.
 * Returns {entries, ok, failures: [{entry, label, reason}], unknown_tags,
 * unmapped_phonetics: {symbol: entry id}}; at most 100 failures are listed,
 * all are counted.
 */
QJsonObject checkOed2Rendering(const Oed2Data &data, const SearchIndex &index, const std::function<void(qint64, qint64)> &progress = {});

}
