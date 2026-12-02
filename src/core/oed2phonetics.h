#pragma once

#include <QByteArrayView>
#include <QHash>
#include <QString>

namespace cald {

/*
 * The OED2 pronunciation transcription: the ASCII symbols the disc writes
 * inside <ph> and their IPA, from src/core/oed2-phonetics.tsv (symbol, IPA,
 * evidence). See docs/oed2-format.md.
 */
class Oed2Phonetics
{
public:
    struct Symbol {
        QString ipa; // empty: the symbol draws nothing
        QString evidence;
    };

    // Parses the table; throws CorpusError for a malformed row, a symbol that
    // is not one printable ASCII character, or a duplicate symbol.
    static Oed2Phonetics parse(const QByteArray &tsv);
    // The table compiled into the application.
    static const Oed2Phonetics &builtin();

    const Symbol *find(char symbol) const;
    qsizetype size() const
    {
        return m_symbols.size();
    }

    // The IPA of a transcription. Symbols the table lacks are kept as written
    // and, when `unmapped` is set, appended to it.
    QString map(QByteArrayView transcription, QByteArray *unmapped = nullptr) const;

private:
    QHash<char, Symbol> m_symbols;
};

}
