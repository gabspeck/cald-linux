#pragma once

#include <QHash>
#include <QString>

namespace cald {

/*
 * Targets of links and controls in rendered dictionary content. Every link is
 * built by the entry builder from source attributes and validated again when
 * activated, so malformed source data cannot reach an action.
 *
 *   cald:entry/<9-digit id>[#<focus id>]
 *   cald:oed/e<ordinal>[#e<ordinal>.<sense> | #e<ordinal>.q<quotation>]   an OED2 entry
 *   cald:category/<SMART code>[?also=<codes>]
 *   cald:action/<name>?<arguments>   play, note, record, select, lookup,
 *                                    supplement, picture, study, help, external, expand,
 *                                    more
 */
struct EntryLink {
    enum class Kind { Entry, Category, Action };
    Kind kind = Kind::Action;
    QString target;               // entry id, category code or action name
    bool oed = false;             // an OED2 entry link
    QString fragment;             // focus id for entry links
    QHash<QString, QString> args; // action and category arguments
};

QString entryLink(const QString &entryId, const QString &focus = {});
QString oedEntryLink(const QString &entryId, const QString &focus = {});
QString categoryLink(const QString &code, const QStringList &also = {});
QString actionLink(const QString &action, const QList<std::pair<QString, QString>> &arguments);

// Parses and validates a link; throws CorpusError for anything malformed:
// unknown actions, missing or extra arguments, arguments over 1,000
// characters, unsafe paths, invalid ids, unknown supplement collections,
// non-HTTP external links.
EntryLink parseEntryLink(const QString &link);

}
