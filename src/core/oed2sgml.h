#pragma once

#include <QByteArrayView>
#include <QString>

#include <functional>

namespace cald {

class Oed2Entities;

/*
 * The decoded OED2 SGML is ASCII: start tags with unquoted attributes
 * (`<s4 st=obs num=6>`), end tags, and text with `&name.` entities. Every
 * element is closed explicitly; there are no comments, declarations or
 * empty-element tags. See docs/oed2-format.md.
 */
struct Oed2Token {
    enum class Type { Text, Start, End };
    Type type = Type::Text;
    QByteArrayView name;       // of a tag
    QByteArrayView attributes; // of a start tag, as written
    QByteArrayView text;       // of a text run, as written
    qsizetype offset = 0;      // of the token in the scanned bytes
    qsizetype end = 0;         // just past the token
};

// Splits SGML into tokens. A `<` that does not begin a well-formed tag is text.
class Oed2Scanner
{
public:
    explicit Oed2Scanner(QByteArrayView sgml, qsizetype from = 0)
        : m_sgml(sgml)
        , m_at(from)
    {
    }
    // False at the end of the bytes.
    bool next(Oed2Token &token);
    qsizetype position() const
    {
        return m_at;
    }

private:
    QByteArrayView m_sgml;
    qsizetype m_at = 0;
};

// Value of attribute `name` in a start tag's attribute text, or a null view.
QByteArrayView oed2Attribute(QByteArrayView attributes, QByteArrayView name);

// The Greek letter the OED's ASCII key gives an ASCII letter inside <gk>
// (a α, b β, g γ, d δ, e ε, z ζ, h η, q θ, i ι, k κ, l λ, m μ, n ν, c ξ,
// o ο, p π, r ρ, s σ, j ς, t τ, u υ, f φ, x χ, y ψ, w ω), or 0.
char16_t oed2GreekLetter(char c);

// Appends `raw` text with entities replaced as mapOed2Entities does (unknown
// and unlisted ones kept as written) and, when `greek` is set, ASCII letters
// outside entities transliterated to Greek. Not normalized: callers that
// show the text apply NFC.
void appendOed2Text(QString &out, QByteArrayView raw, bool greek, const Oed2Entities &entities);

// Calls `visit` with each word of mapped text: letters, digits and marks,
// with apostrophes, hyphens and stress marks inside the word.
void forEachOed2Word(QStringView text, const std::function<void(QStringView word)> &visit);

// The search key of an OED2 word: hyphens, stress marks and the vertical
// bars of status signs removed, case and accents folded as simplify() does,
// and the ligatures æ and œ written out ("Æon" → "aeon").
QString foldOed2(QStringView word);

// The word-list key of typed text or a headword: the separators browseKey()
// removes are removed, then the text is folded as foldOed2() does.
QString oed2BrowseKey(QStringView text);

}
