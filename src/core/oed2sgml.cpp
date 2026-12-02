#include "oed2sgml.h"

#include "normalize.h"
#include "oed2entities.h"

namespace cald {

namespace {

bool isNameByte(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool isStress(char16_t c)
{
    return c == u'ˈ' || c == u'ˌ';
}

bool isWordCharacter(QChar c)
{
    return c.isLetterOrNumber() || c.isMark() || isStress(c.unicode());
}

}

bool Oed2Scanner::next(Oed2Token &token)
{
    const qsizetype size = m_sgml.size();
    if (m_at >= size) {
        return false;
    }
    const qsizetype start = m_at;
    if (m_sgml[start] == '<') {
        qsizetype i = start + 1;
        const bool end = i < size && m_sgml[i] == '/';
        if (end) {
            ++i;
        }
        const qsizetype nameStart = i;
        while (i < size && isNameByte(m_sgml[i])) {
            ++i;
        }
        const qsizetype nameEnd = i;
        if (nameEnd > nameStart) {
            if (!end) {
                while (i < size && m_sgml[i] != '>' && m_sgml[i] != '<') {
                    ++i;
                }
            }
            if (i < size && m_sgml[i] == '>') {
                token.type = end ? Oed2Token::Type::End : Oed2Token::Type::Start;
                token.name = m_sgml.sliced(nameStart, nameEnd - nameStart);
                token.attributes = end ? QByteArrayView() : m_sgml.sliced(nameEnd, i - nameEnd);
                token.text = {};
                token.offset = start;
                token.end = i + 1;
                m_at = i + 1;
                return true;
            }
        }
    }
    // Text up to the next '<' (a '<' that is not a tag stays in the text).
    qsizetype i = start + 1;
    while (i < size && m_sgml[i] != '<') {
        ++i;
    }
    token.type = Oed2Token::Type::Text;
    token.name = {};
    token.attributes = {};
    token.text = m_sgml.sliced(start, i - start);
    token.offset = start;
    token.end = i;
    m_at = i;
    return true;
}

QByteArrayView oed2Attribute(QByteArrayView attributes, QByteArrayView name)
{
    qsizetype i = 0;
    const qsizetype size = attributes.size();
    while (i < size) {
        while (i < size && attributes[i] == ' ') {
            ++i;
        }
        const qsizetype nameStart = i;
        while (i < size && attributes[i] != '=' && attributes[i] != ' ') {
            ++i;
        }
        const QByteArrayView found = attributes.sliced(nameStart, i - nameStart);
        if (i >= size || attributes[i] != '=') {
            continue;
        }
        ++i;
        const bool quoted = i < size && attributes[i] == '"';
        if (quoted) {
            ++i;
        }
        const qsizetype valueStart = i;
        while (i < size && (quoted ? attributes[i] != '"' : attributes[i] != ' ')) {
            ++i;
        }
        const QByteArrayView value = attributes.sliced(valueStart, i - valueStart);
        if (quoted && i < size) {
            ++i;
        }
        if (found == name) {
            return value;
        }
    }
    return {};
}

char16_t oed2GreekLetter(char c)
{
    static constexpr char16_t lower[26] = {
        u'α', u'β', u'ξ', u'δ', u'ε', u'φ', u'γ', u'η', u'ι', u'ς', u'κ', u'λ', u'μ',
        u'ν', u'ο', u'π', u'θ', u'ρ', u'σ', u'τ', u'υ', 0,    u'ω', u'χ', u'ψ', u'ζ',
    };
    if (c >= 'a' && c <= 'z') {
        return lower[c - 'a'];
    }
    if (c >= 'A' && c <= 'Z') {
        const char16_t letter = lower[c - 'A'];
        // No capital final sigma: J stays a Latin letter.
        return letter == 0 || letter == u'ς' ? char16_t(0) : QChar(letter).toUpper().unicode();
    }
    return 0;
}

void appendOed2Text(QString &out, QByteArrayView raw, bool greek, const Oed2Entities &entities)
{
    const qsizetype size = raw.size();
    for (qsizetype i = 0; i < size; ++i) {
        const char c = raw[i];
        if (c == '&') {
            qsizetype end = i + 1;
            while (end < size && isNameByte(raw[end])) {
                ++end;
            }
            if (end > i + 1 && end < size && raw[end] == '.') {
                const Oed2Entities::Entity *entity = entities.find(raw.sliced(i + 1, end - i - 1));
                if (entity && entity->kind != Oed2Entities::Kind::Unknown) {
                    out += entity->replacement;
                    i = end;
                    continue;
                }
                out += QLatin1StringView(raw.sliced(i, end + 1 - i));
                i = end;
                continue;
            }
        }
        if (greek) {
            if (const char16_t letter = oed2GreekLetter(c)) {
                out += QChar(letter);
                continue;
            }
        }
        out += QLatin1Char(c);
    }
}

void forEachOed2Word(QStringView text, const std::function<void(QStringView word)> &visit)
{
    const qsizetype size = text.size();
    qsizetype i = 0;
    while (i < size) {
        while (i < size && !isWordCharacter(text[i])) {
            ++i;
        }
        if (i >= size) {
            break;
        }
        const qsizetype start = i;
        qsizetype end = i;
        while (i < size) {
            const QChar c = text[i];
            if (isWordCharacter(c)) {
                end = ++i;
            } else if ((c == u'\'' || c == u'-') && i + 1 < size && isWordCharacter(text[i + 1])) {
                ++i; // inside the word
            } else {
                break;
            }
        }
        visit(text.sliced(start, end - start));
    }
}

QString foldOed2(QStringView word)
{
    QString kept;
    kept.reserve(word.size());
    for (QChar c : word) {
        if (c == u'-' || isStress(c.unicode()) || c == u'‖' || c == u'¶' || c == u'†') {
            continue;
        }
        kept += c;
    }
    QString folded = simplify(kept);
    if (folded.contains(u'æ') || folded.contains(u'œ')) {
        folded.replace(u'æ', QStringLiteral("ae"));
        folded.replace(u'œ', QStringLiteral("oe"));
    }
    return folded;
}

QString oed2BrowseKey(QStringView text)
{
    static const QString separators = QStringLiteral(" .*?;!()+,[:]<>^_`-{}~");
    QString kept;
    kept.reserve(text.size());
    for (QChar c : text) {
        if (!separators.contains(c)) {
            kept += c;
        }
    }
    return foldOed2(kept);
}

}
