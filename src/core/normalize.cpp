#include "normalize.h"

#include <QHash>
#include <QRegularExpression>

namespace cald {

namespace {

// Characters whose full case folding is more than one character or differs
// from Qt's simple folding (Unicode CaseFolding.txt, status F), for the
// letters that occur in Latin, Greek and Cyrillic text.
const QHash<char32_t, QString> &fullFoldings()
{
    static const QHash<char32_t, QString> map{
        {0x00DF, QStringLiteral("ss")},       {0x1E9E, QStringLiteral("ss")},       {0x0130, QStringLiteral("i̇")},
        {0x0149, QStringLiteral("ʼn")},  {0x01F0, QStringLiteral("ǰ")},  {0x0390, QStringLiteral("ΐ")},
        {0x03B0, QStringLiteral("ΰ")}, {0x0587, QStringLiteral("եւ")}, {0x1E96, QStringLiteral("ẖ")},
        {0x1E97, QStringLiteral("ẗ")},  {0x1E98, QStringLiteral("ẘ")},  {0x1E99, QStringLiteral("ẙ")},
        {0x1E9A, QStringLiteral("aʾ")},  {0xFB00, QStringLiteral("ff")},       {0xFB01, QStringLiteral("fi")},
        {0xFB02, QStringLiteral("fl")},       {0xFB03, QStringLiteral("ffi")},      {0xFB04, QStringLiteral("ffl")},
        {0xFB05, QStringLiteral("st")},       {0xFB06, QStringLiteral("st")},
    };
    return map;
}

bool isBrowseSeparator(QChar c)
{
    static const QString separators = QStringLiteral(" .*?;!()+,[:]<>^_`-{}~");
    return separators.contains(c);
}

}

QString simplify(const QString &text)
{
    QString folded;
    folded.reserve(text.size());
    bool ascii = true;
    for (QChar c : text) {
        if (c.unicode() >= 0x80) {
            ascii = false;
            break;
        }
    }
    if (ascii) {
        // The common case: ASCII folds to lower case and has no marks.
        return text.toLower();
    }
    const QList<uint> codePoints = text.toUcs4();
    for (uint cp : codePoints) {
        if (const auto it = fullFoldings().constFind(char32_t(cp)); it != fullFoldings().cend()) {
            folded += *it;
        } else {
            folded += QString::fromUcs4(reinterpret_cast<const char32_t *>(&cp), 1).toCaseFolded();
        }
    }
    const QString decomposed = folded.normalized(QString::NormalizationForm_KD);
    QString result;
    result.reserve(decomposed.size());
    for (QChar c : decomposed) {
        const QChar::Category category = c.category();
        if (category != QChar::Mark_NonSpacing && category != QChar::Mark_SpacingCombining && category != QChar::Mark_Enclosing) {
            result += c;
        }
    }
    return result;
}

QString unescapeHtml(const QString &text)
{
    if (!text.contains(u'&')) {
        return text;
    }
    static const QHash<QString, QString> named{
        {QStringLiteral("amp"), QStringLiteral("&")},   {QStringLiteral("lt"), QStringLiteral("<")},
        {QStringLiteral("gt"), QStringLiteral(">")},    {QStringLiteral("quot"), QStringLiteral("\"")},
        {QStringLiteral("apos"), QStringLiteral("'")},  {QStringLiteral("nbsp"), QString(QChar(0xA0))},
    };
    QString out;
    out.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text.at(i) == u'&') {
            const qsizetype end = text.indexOf(u';', i + 1);
            if (end > i + 1 && end - i <= 12) {
                const QString name = text.mid(i + 1, end - i - 1);
                if (name.startsWith(u'#')) {
                    bool ok = false;
                    const uint cp = name.startsWith(u"#x", Qt::CaseInsensitive) ? name.mid(2).toUInt(&ok, 16) : name.mid(1).toUInt(&ok, 10);
                    if (ok && cp > 0 && cp <= 0x10FFFF) {
                        out += QString::fromUcs4(reinterpret_cast<const char32_t *>(&cp), 1);
                        i = end;
                        continue;
                    }
                } else if (const auto it = named.constFind(name); it != named.cend()) {
                    out += *it;
                    i = end;
                    continue;
                }
            }
        }
        out += text.at(i);
    }
    return out;
}

QString plainText(const QString &markup)
{
    // A '<' with no closing '>' is text, as in the source's tag stripping.
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    QString stripped = markup;
    stripped.remove(tag);
    return unescapeHtml(stripped);
}

QString browseKey(const QString &text)
{
    QString kept;
    for (QChar c : unescapeHtml(text)) {
        if (!isBrowseSeparator(c)) {
            kept += c;
        }
    }
    return simplify(kept);
}

}
