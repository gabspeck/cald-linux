#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>

namespace cald {

/*
 * The OED2 SGML entities (`&name.`) and what they stand for, from
 * src/core/oed2-entities.tsv: one row per entity with its replacement text,
 * its kind and the evidence for the mapping. See docs/oed2-format.md.
 */
class Oed2Entities
{
public:
    enum class Kind {
        Char,      // replacement characters
        Combining, // a combining mark for the preceding letter (composed by NFC)
        Quote,     // a quotation mark
        Spacing,   // a space or tab
        Editorial, // an editorial abbreviation (c, a, ? before dates; "or")
        Described, // a sign Unicode lacks: a short description in brackets
        Marker,    // a source marker the original viewer drew as nothing
        Unknown,   // meaning not established: kept as written
    };

    struct Entity {
        QString replacement;
        Kind kind = Kind::Unknown;
        QString evidence;
    };

    // Parses the table format; throws CorpusError for a malformed row, an
    // unknown kind, a duplicate name, a mapped row without replacement, a
    // marker or unknown row with one, or a description not in brackets.
    static Oed2Entities parse(const QByteArray &tsv);
    // The table compiled into the application.
    static const Oed2Entities &builtin();

    // nullptr for a name the table does not list.
    const Entity *find(QByteArrayView name) const;
    qsizetype size() const
    {
        return m_entities.size();
    }
    const QHash<QByteArray, Entity> &entities() const
    {
        return m_entities;
    }

private:
    QHash<QByteArray, Entity> m_entities;
};

// Text with entities replaced, and the entities kept as written because they
// are unknown or not in the table, with their counts.
struct Oed2MappedText {
    QString text;
    QHash<QByteArray, qint64> unmapped;
};

// Replaces every `&name.` in decoded OED2 SGML with its replacement and
// returns the result in Unicode normalization form C, so combining marks
// join the letters before them. Unknown and unlisted entities stay as
// `&name.` and are counted.
Oed2MappedText mapOed2Entities(QByteArrayView sgml, const Oed2Entities &entities = Oed2Entities::builtin());

}
