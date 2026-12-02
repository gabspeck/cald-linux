#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <functional>

#include "indexformat.h"
#include "searchindex.h"

namespace cald {

class Oed2Data;
struct Oed2Location;

// Hex SHA-256 of the OED2 source's canonical path, size and modification
// time, and of the data file's offset and size inside it. Computed from
// stat only; a different form or path of the same disc gives another
// identity (and so another index), the same content hash.
QByteArray oed2MetadataIdentity(const Oed2Location &location);

/*
 * Builds the OED2 search index (see indexformat.h) for the source at
 * `source` (disc image, folder or OED2.DAT) into `output`, which must not be
 * inside the source. As buildIndex() does for CALD3, the build holds
 * `output`.lock, writes a temporary file beside `output`, checks every
 * section checksum of the written file, and only then renames it over
 * `output`; on failure or cancellation (IndexCancelled) the previous index
 * and no temporary file are left. Memory stays bounded: postings of the full
 * text are sorted in runs written beside `output` and merged.
 * Returns the build counts.
 */
QJsonObject buildOed2Index(const QString &source, const QString &output, const IndexBuildOptions &options = {});

// True when `output` would be the source file or inside the source folder.
bool oed2OutputInsideSource(const Oed2Location &location, const QString &output);

// The SGML of an indexed entry, read from the disc.
QByteArray oed2EntrySgml(const Oed2Data &data, const index::OedEntryRecord &entry);

/*
 * The cross-reference report (cald-tool oed-links): counts of resolved,
 * unresolved and ambiguous references, in all and by kind, and each
 * unresolved and each ambiguous reference with its entry and its text.
 */
QJsonObject oed2LinkReport(const Oed2Data &data, const SearchIndex &index, const std::function<void(qint64, qint64)> &progress = {});

// Anchor ids: "e<ordinal>" for an entry, "e<ordinal>.<sense>" for a sense
// (1-based in its entry) and "e<ordinal>.q<quotation>" for a quotation.
QString oed2EntryId(quint32 entry);
QString oed2SenseId(quint32 entry, quint32 sense);
QString oed2QuotationId(quint32 entry, quint32 quotation);
// The entry ordinal of an entry, sense or quotation id, or NoEntry.
quint32 oed2EntryOfId(QStringView id);

// What a result list shows for an entry: its headwords and part of speech
// ("set n.¹"), with the sense number when given ("set n.¹ 3.b").
QString oed2EntryLabel(const SearchIndex &index, quint32 entry, quint32 sense = 0);

}
