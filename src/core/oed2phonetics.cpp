#include "oed2phonetics.h"

#include <QFile>

#include "corpuserror.h"

namespace cald {

Oed2Phonetics Oed2Phonetics::parse(const QByteArray &tsv)
{
    Oed2Phonetics table;
    int lineNumber = 0;
    for (const QByteArray &line : tsv.split('\n')) {
        ++lineNumber;
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        auto fail = [&](const QString &reason) {
            return CorpusError(QStringLiteral("OED2 phonetics table, line %1: %2").arg(lineNumber).arg(reason));
        };
        const QList<QByteArray> fields = line.split('\t');
        if (fields.size() != 3) {
            throw fail(QStringLiteral("expected symbol, IPA and evidence separated by tabs"));
        }
        const QByteArray symbol = fields[0] == "\\s" ? QByteArray(" ") : fields[0];
        if (symbol.size() != 1 || symbol[0] < ' ' || symbol[0] > '~') {
            throw fail(QStringLiteral("a symbol is one printable ASCII character"));
        }
        if (table.m_symbols.contains(symbol[0])) {
            throw fail(QStringLiteral("duplicate symbol \"%1\"").arg(QString::fromLatin1(symbol)));
        }
        if (fields[2].trimmed().isEmpty()) {
            throw fail(QStringLiteral("a symbol needs its evidence"));
        }
        table.m_symbols.insert(symbol[0], {QString::fromUtf8(fields[1]), QString::fromUtf8(fields[2])});
    }
    return table;
}

const Oed2Phonetics &Oed2Phonetics::builtin()
{
    static const Oed2Phonetics table = [] {
        QFile file(QStringLiteral(":/cald/oed2-phonetics.tsv"));
        if (!file.open(QIODevice::ReadOnly)) {
            throw CorpusError(QStringLiteral("The OED2 phonetics table is missing from this build"));
        }
        return parse(file.readAll());
    }();
    return table;
}

const Oed2Phonetics::Symbol *Oed2Phonetics::find(char symbol) const
{
    const auto it = m_symbols.constFind(symbol);
    return it == m_symbols.cend() ? nullptr : &it.value();
}

QString Oed2Phonetics::map(QByteArrayView transcription, QByteArray *unmapped) const
{
    QString ipa;
    ipa.reserve(transcription.size());
    for (const char c : transcription) {
        if (const Symbol *symbol = find(c)) {
            ipa += symbol->ipa;
        } else {
            ipa += QLatin1Char(c);
            if (unmapped && !unmapped->contains(c)) {
                unmapped->append(c);
            }
        }
    }
    return ipa.normalized(QString::NormalizationForm_C);
}

}
