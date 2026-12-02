#include "oed2render.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QRegularExpression>

#include "corpuserror.h"
#include "entrylinks.h"
#include "oed2data.h"
#include "oed2entities.h"
#include "oed2index.h"
#include "oed2phonetics.h"
#include "oed2sgml.h"
#include "searchindex.h"

namespace cald {

using namespace index;

namespace {

qreal baseSize(const QFont &font)
{
    return font.pointSizeF() > 0 ? font.pointSizeF() : (font.pixelSize() > 0 ? font.pixelSize() : 10);
}

void relativeFontSize(QTextCharFormat &format, const QFont &font, qreal factor)
{
    if (font.pixelSize() > 0) {
        format.clearProperty(QTextFormat::FontPointSize);
        format.setProperty(QTextFormat::FontPixelSize, qMax(1, qRound(font.pixelSize() * factor)));
    } else {
        format.clearProperty(QTextFormat::FontPixelSize);
        format.setFontPointSize(baseSize(font) * factor);
    }
}

// How an element is laid out.
enum class Block {
    Inline,
    Head,      // the headword group: the first paragraph
    Paragraph, // its own paragraph at the enclosing indent
    Indented,  // its own paragraph one level in
    Sense,     // a numbered sense: a paragraph one level in, number first
    Quotation, // a quotation: a paragraph one level in, smaller
    Line,      // a table row or verse line
    Break,     // <par>: a paragraph break
};

struct TagStyle {
    Block block = Block::Inline;
    bool bold = false;
    bool italic = false;
    bool upright = false;
    bool smallCaps = false;
    bool sans = false;
    bool overline = false;
    bool underline = false;
    int position = 0; // 1 superscript, -1 subscript
    qreal size = 1.0;
    const char16_t *before = u"";
    const char16_t *after = u"";
};

// One row per tag name the disc uses (docs/entry-rendering.md).
const QHash<QByteArray, TagStyle> &styles()
{
    static const QHash<QByteArray, TagStyle> table = [] {
        QHash<QByteArray, TagStyle> t;
        auto add = [&](const char *name, TagStyle style) { t.insert(QByteArray(name), style); };
        TagStyle s;
        // Entries and the headword group.
        add("e", {});
        add("ve", {});
        s = {};
        s.block = Block::Head;
        add("hg", s);
        s = {};
        s.bold = true;
        s.size = 1.35;
        add("hw", s);
        s = {};
        s.before = u"(";
        s.after = u")";
        add("pr", s);
        add("ph", {});
        s = {};
        s.italic = true;
        add("ps", s);
        s = {};
        s.position = 1;
        add("hm", s);
        // Labels.
        s = {};
        s.italic = true;
        add("la", s);
        add("gr", s);
        add("qla", s);
        add("xid", s);
        add("cf", s);
        add("i", s);
        add("w", s);
        add("tt", s);
        add("s", s);
        add("xi", s);
        s = {};
        s.upright = true;
        add("r", s);
        s = {};
        s.position = 1;
        s.before = u"−";
        add("fq", s);
        // Etymology: in brackets, continuing the headword line as in print.
        s = {};
        s.before = u"[";
        s.after = u"]";
        add("etym", s);
        add("et", s);
        add("ed", s);
        // Variant forms.
        s = {};
        s.block = Block::Paragraph;
        s.size = 0.9;
        add("vfl", s);
        add("vd", {});
        s = {};
        s.bold = true;
        add("vf", s);
        add("bl", s);
        add("b", s);
        add("qd", s);
        add("qsn", s);
        add("qig", s);
        s = {};
        s.bold = true;
        s.italic = true;
        add("il", s);
        // Senses.
        s = {};
        s.block = Block::Sense;
        for (const char *sense : {"s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7a", "s7n", "sn", "sgk"}) {
            add(sense, s);
        }
        s = {};
        s.block = Block::Indented;
        add("sub", s);
        add("verse", s);
        s = {};
        s.block = Block::Paragraph;
        add("db", s);
        add("cb", s);
        add("p", s);
        add("table", s);
        s = {};
        s.block = Block::Break;
        add("par", s);
        s = {};
        s.block = Block::Paragraph;
        s.size = 0.9;
        add("n", s);
        // Quotations.
        s = {};
        s.block = Block::Paragraph;
        add("qp", s);
        add("pqp", s);
        s = {};
        s.block = Block::Quotation;
        s.size = 0.9;
        add("q", s);
        s = {};
        s.smallCaps = true;
        add("a", s);
        add("ba", s);
        add("sc", s);
        add("x", s);
        for (const char *plain : {"lc", "qt", "bib", "pt", "dat", "xr", "xs", "rx", "xd", "gk", "form", "frac", "pi", "fr", "chem", "bch"}) {
            add(plain, {});
        }
        // Formulas.
        s = {};
        s.position = 1;
        add("su", s);
        add("co", s);
        s.after = u"⁄";
        add("nu", s);
        s = {};
        s.position = -1;
        add("in", s);
        add("cu", s);
        add("dn", s);
        s = {};
        s.overline = true;
        add("ov", s);
        add("bo", s);
        s = {};
        s.underline = true;
        add("bu", s);
        s = {};
        s.sans = true;
        add("ss", s);
        s.bold = true;
        add("ssb", s);
        s.bold = false;
        s.italic = true;
        add("ssi", s);
        // Tables and verse.
        s = {};
        s.block = Block::Line;
        add("l", s);
        s = {};
        s.block = Block::Line;
        s.bold = true;
        add("xhd", s);
        return t;
    }();
    return table;
}

const char16_t *statusSign(quint8 status)
{
    switch (status) {
    case OedObsolete:
        return u"†";
    case OedAlien:
        return u"‖";
    case OedErroneous:
        return u"¶";
    default:
        return u"";
    }
}

quint8 statusOf(QByteArrayView attributes)
{
    const QByteArrayView status = oed2Attribute(attributes, "st");
    return status == "obs" ? OedObsolete : status == "ali" ? OedAlien : status == "err" ? OedErroneous : status == "spu" ? OedSpurious : OedCurrent;
}

bool isSense(QByteArrayView name)
{
    return (name.size() >= 2 && name[0] == 's' && name[1] >= '0' && name[1] <= '7') || name == "sn" || name == "sgk";
}

// The number a sense shows: "A.", "I.", "1.", "a.", "(a)", "(i)", Greek
// letters for <sgk>.
QString senseLabel(QByteArrayView name, QByteArrayView number)
{
    if (number.isEmpty()) {
        return {};
    }
    QString text = QString::fromLatin1(number);
    if (name == "sgk" && number.size() == 1) {
        if (const char16_t letter = oed2GreekLetter(number[0])) {
            text = QChar(letter);
        }
    }
    if (name == "s7a" || name == "s7n") {
        return u'(' + text + u')';
    }
    return text + u'.';
}

class Renderer
{
public:
    Renderer(const SearchIndex &index, quint32 entry, const EntryStyle &style, const EntryOptions &options, EntryDocument &document)
        : m_index(index)
        , m_entry(entry)
        , m_record(index.oedEntries()[entry])
        , m_style(style)
        , m_options(options)
        , m_document(document)
        , m_entities(Oed2Entities::builtin())
        , m_phonetics(Oed2Phonetics::builtin())
    {
        m_base.setForeground(style.text);
        m_base.setFont(style.font);
        m_document.paragraphs.emplace_back();
        m_unit = baseSize(style.font) * 1.4;
    }

    // Renders tokens of `sgml` from `from`. With a stop budget, stops at the
    // first paragraph start once `budget` characters have been rendered and
    // the element that opened at `from` has ended, or (with `pastTarget`, from
    // the entry's start) at the first paragraph boundary past the budget; or
    // at `hardLimit`. False when stopped.
    bool render(QByteArrayView sgml, qsizetype from, qsizetype budget, qsizetype hardLimit, bool pastTarget = false);
    // Rebuilds the open elements and the ordinals at byte `offset` without
    // rendering anything.
    void skipTo(QByteArrayView sgml, qsizetype offset);
    void finish();
    bool cancelled() const
    {
        return m_cancelled;
    }

private:
    struct Open {
        QByteArray name;
        TagStyle style;
        QTextCharFormat format;
        int anchor = -1;  // quotation anchor closed with this element
        int link = -1;    // index into m_document.links of a resolved <xr>
        bool linkStart = false;
        bool phonetics = false;
        bool greek = false;
        bool table = false;
        int columns = 0;
        qreal scale = 1.0;
    };

    void start(QByteArrayView name, QByteArrayView attributes);
    void end(QByteArrayView name);
    void text(QByteArrayView raw);
    void startParagraph(qreal indent, qreal topMargin = 0);
    void append(QStringView text, const QTextCharFormat &format);
    // `scale`: the element's font size relative to the base font.
    QTextCharFormat formatFor(const TagStyle &style, const QTextCharFormat &inherited, qreal scale) const;
    int depth() const;
    void closeSenseAnchor();
    EntryParagraph &current()
    {
        return m_document.paragraphs.back();
    }
    int paragraph() const
    {
        return int(m_document.paragraphs.size()) - 1;
    }

    const SearchIndex &m_index;
    quint32 m_entry;
    const OedEntryRecord &m_record;
    const EntryStyle &m_style;
    const EntryOptions &m_options;
    bool m_cancelled = false; // stopped by EntryOptions::cancelled
    EntryDocument &m_document;
    const Oed2Entities &m_entities;
    const Oed2Phonetics &m_phonetics;
    QTextCharFormat m_base;
    qreal m_unit = 14;
    std::vector<Open> m_stack;
    quint32 m_senses = 0;
    quint32 m_quotations = 0;
    quint32 m_links = 0;
    int m_senseAnchor = -1; // open until the next sense starts
    int m_senseDepth = 0;
    bool m_newParagraph = false;
    bool m_firstHeadword = true;
    qsizetype m_rendered = 0;
};

int Renderer::depth() const
{
    int depth = 0;
    for (const Open &open : m_stack) {
        if (open.style.block == Block::Sense || open.style.block == Block::Indented) {
            ++depth;
        }
    }
    return depth;
}

QTextCharFormat Renderer::formatFor(const TagStyle &style, const QTextCharFormat &inherited, qreal scale) const
{
    QTextCharFormat format = inherited;
    if (style.bold) {
        format.setFontWeight(QFont::Bold);
    }
    if (style.italic) {
        format.setFontItalic(true);
    }
    if (style.upright) {
        format.setFontItalic(false);
    }
    if (style.smallCaps) {
        format.setFontCapitalization(QFont::SmallCaps);
    }
    if (style.sans) {
        format.setFontFamilies({QStringLiteral("sans-serif")});
        format.setFontStyleHint(QFont::SansSerif);
    }
    if (style.overline) {
        format.setFontOverline(true);
    }
    if (style.underline) {
        format.setFontUnderline(true);
    }
    if (style.position > 0) {
        format.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
    } else if (style.position < 0) {
        format.setVerticalAlignment(QTextCharFormat::AlignSubScript);
    }
    if (style.size != 1.0) {
        relativeFontSize(format, m_style.font, scale);
    }
    return format;
}

void Renderer::startParagraph(qreal indent, qreal topMargin)
{
    m_newParagraph = false;
    if (!current().text.trimmed().isEmpty()) {
        m_document.paragraphs.emplace_back();
    } else {
        current() = EntryParagraph();
    }
    current().indent = indent;
    current().topMargin = topMargin;
}

void Renderer::append(QStringView text, const QTextCharFormat &format)
{
    const bool table = std::any_of(m_stack.cbegin(), m_stack.cend(), [](const Open &o) { return o.table; });
    if (m_newParagraph) {
        // Text after a block element continues in a paragraph of its own.
        bool blank = true;
        for (QChar c : text) {
            blank = blank && c.isSpace();
        }
        if (blank) {
            return;
        }
        startParagraph(depth() * m_unit);
    }
    EntryParagraph &p = current();
    QString collapsed;
    collapsed.reserve(text.size());
    bool space = p.text.isEmpty() || p.text.back().isSpace();
    for (QChar c : text) {
        if (table && c == u'\t') {
            collapsed += c;
            space = true;
        } else if (c.isSpace()) {
            if (!space) {
                collapsed += u' ';
                space = true;
            }
        } else {
            collapsed += c;
            space = false;
        }
    }
    if (collapsed.isEmpty()) {
        return;
    }
    const int start = int(p.text.size());
    p.text += collapsed;
    m_rendered += collapsed.size();
    if (!p.formats.isEmpty() && p.formats.last().format == format && p.formats.last().start + p.formats.last().length == start) {
        p.formats.last().length += int(collapsed.size());
    } else {
        p.formats.append({start, int(collapsed.size()), format});
    }
}

void Renderer::closeSenseAnchor()
{
    if (m_senseAnchor >= 0) {
        EntryDocument::Anchor &anchor = m_document.anchors[size_t(m_senseAnchor)];
        anchor.endParagraph = paragraph();
        anchor.endOffset = int(current().text.size());
        m_senseAnchor = -1;
    }
}

void Renderer::start(QByteArrayView name, QByteArrayView attributes)
{
    const auto found = styles().constFind(name.toByteArray());
    Open open;
    open.name = name.toByteArray();
    if (found == styles().cend()) {
        ++m_document.unknownTags[QString::fromLatin1(name)];
    } else {
        open.style = *found;
    }
    const QTextCharFormat inherited = m_stack.empty() ? m_base : m_stack.back().format;
    open.scale = (m_stack.empty() ? 1.0 : m_stack.back().scale) * open.style.size;
    open.format = formatFor(open.style, inherited, open.scale);
    open.phonetics = name == "ph" || (!m_stack.empty() && m_stack.back().phonetics);
    open.greek = name == "gk" || (!m_stack.empty() && m_stack.back().greek);
    const quint8 status = statusOf(attributes);

    switch (open.style.block) {
    case Block::Head:
        startParagraph(0);
        current().bottomMargin = baseSize(m_style.font) * 0.6;
        break;
    case Block::Paragraph:
        startParagraph(depth() * m_unit, name == "vfl" ? baseSize(m_style.font) * 0.3 : 0);
        if (name == "table") {
            open.table = true;
            open.columns = qMax(1, QByteArray(oed2Attribute(attributes, "cols")).toInt());
        }
        break;
    case Block::Indented:
        startParagraph((depth() + 1) * m_unit);
        break;
    case Block::Sense: {
        closeSenseAnchor();
        startParagraph((depth() + 1) * m_unit, baseSize(m_style.font) * 0.5);
        ++m_senses;
        m_senseAnchor = int(m_document.anchors.size());
        m_document.anchors.push_back({oed2SenseId(m_entry, m_senses), QStringLiteral("sense"), paragraph(), int(current().text.size())});
        QTextCharFormat number = inherited;
        number.setFontWeight(QFont::Bold);
        number.setForeground(m_style.accent);
        if (status == OedSpurious) {
            QTextCharFormat label = inherited;
            label.setFontItalic(true);
            append(u"spurious ", label);
        } else if (*statusSign(status)) {
            append(QString::fromUtf16(statusSign(status)), number);
        }
        const QString label = senseLabel(name, oed2Attribute(attributes, "num"));
        if (!label.isEmpty()) {
            append(QString(label + u' '), number);
        }
        break;
    }
    case Block::Quotation:
        startParagraph((depth() + 1) * m_unit + m_unit * 0.5);
        ++m_quotations;
        open.anchor = int(m_document.anchors.size());
        m_document.anchors.push_back({oed2QuotationId(m_entry, m_quotations), QStringLiteral("quotation"), paragraph(), 0});
        break;
    case Block::Line: {
        startParagraph(depth() * m_unit + m_unit);
        for (auto it = m_stack.rbegin(); it != m_stack.rend(); ++it) {
            if (it->table) {
                const qreal width = qMax<qreal>(m_unit, m_style.width - 2 * baseSize(m_style.font) * 2 - current().indent);
                for (int column = 1; column < it->columns; ++column) {
                    current().tabs.append(width * column / it->columns);
                }
                break;
            }
        }
        break;
    }
    case Block::Break:
        m_newParagraph = true;
        break;
    case Block::Inline:
        break;
    }

    // Status signs before headwords, forms and cited words.
    if (name == "hw" && m_firstHeadword) {
        m_firstHeadword = false;
        if (m_record.status == OedSpurious) {
            QTextCharFormat label = m_base;
            label.setFontItalic(true);
            append(u"spurious ", label);
        } else if (*statusSign(m_record.status)) {
            append(QString::fromUtf16(statusSign(m_record.status)), open.format);
        }
    }
    // (An entry's own status is shown before its first headword.)
    if (open.style.block == Block::Inline && status != OedCurrent && status != OedSpurious && name != "e" && name != "ve") {
        append(QString::fromUtf16(statusSign(status)), open.format);
    }

    if (name == "xr") {
        const quint32 k = m_links++;
        if (k < m_record.linkCount) {
            const OedLinkRecord &link = m_index.oedLinks()[m_record.firstLink + k];
            if (link.entry != NoEntry) {
                const QString anchor = link.quotation ? oed2QuotationId(link.entry, link.quotation)
                    : link.sense                      ? oed2SenseId(link.entry, link.sense)
                                                      : QString();
                open.link = int(m_document.links.size());
                m_document.links.push_back({paragraph(), int(current().text.size()), int(current().text.size()),
                                            oedEntryLink(oed2EntryId(link.entry), anchor)});
                open.format.setForeground(m_style.link);
                open.linkStart = true;
            }
        }
    }
    if (*open.style.before) {
        append(QString::fromUtf16(open.style.before), open.format);
    }
    m_stack.push_back(std::move(open));
}

void Renderer::end(QByteArrayView name)
{
    // The disc closes every element; close back to the matching one.
    while (!m_stack.empty()) {
        Open open = std::move(m_stack.back());
        m_stack.pop_back();
        if (*open.style.after) {
            append(QString::fromUtf16(open.style.after), open.format);
        }
        if (open.link >= 0) {
            EntryDocument::Link &link = m_document.links[size_t(open.link)];
            if (link.paragraph == paragraph()) {
                link.end = int(current().text.size());
            } else {
                link.end = int(m_document.paragraphs[size_t(link.paragraph)].text.size());
            }
        }
        if (open.anchor >= 0) {
            EntryDocument::Anchor &anchor = m_document.anchors[size_t(open.anchor)];
            anchor.endParagraph = paragraph();
            anchor.endOffset = int(current().text.size());
        }
        // Text after a block continues in a new paragraph; after the
        // headword group it stays on the headword's line, as in print.
        if (open.style.block != Block::Inline && open.style.block != Block::Break && open.style.block != Block::Head) {
            m_newParagraph = true;
        }
        if (open.name == name) {
            break;
        }
    }
}

void Renderer::text(QByteArrayView raw)
{
    const bool phonetics = !m_stack.empty() && m_stack.back().phonetics;
    const bool greek = !m_stack.empty() && m_stack.back().greek;
    const QTextCharFormat &format = m_stack.empty() ? m_base : m_stack.back().format;
    if (phonetics) {
        append(m_phonetics.map(raw), format);
        return;
    }
    QString mapped;
    appendOed2Text(mapped, raw, greek, m_entities);
    append(mapped.normalized(QString::NormalizationForm_C), format);
}

void Renderer::skipTo(QByteArrayView sgml, qsizetype offset)
{
    Oed2Scanner scanner(sgml);
    Oed2Token token;
    std::vector<QByteArray> names;
    std::vector<qsizetype> starts;
    while (scanner.position() < offset && scanner.next(token)) {
        if (token.type == Oed2Token::Type::Start) {
            if (isSense(token.name)) {
                ++m_senses;
            } else if (token.name == "q") {
                ++m_quotations;
            } else if (token.name == "xr") {
                ++m_links;
            } else if (token.name == "hw") {
                m_firstHeadword = false;
            }
            names.push_back(token.name.toByteArray());
            starts.push_back(token.offset);
        } else if (token.type == Oed2Token::Type::End) {
            while (!names.empty()) {
                const QByteArray name = names.back();
                names.pop_back();
                starts.pop_back();
                if (name == token.name) {
                    break;
                }
            }
        }
    }
    // Reopen the enclosing elements without output, so formats, indents and
    // phonetics or Greek modes are as they would be.
    for (size_t i = 0; i < names.size(); ++i) {
        const auto found = styles().constFind(names[i]);
        Open open;
        open.name = names[i];
        if (found != styles().cend()) {
            open.style = *found;
        }
        open.style.before = u"";
        open.scale = (m_stack.empty() ? 1.0 : m_stack.back().scale) * open.style.size;
        open.format = formatFor(open.style, m_stack.empty() ? m_base : m_stack.back().format, open.scale);
        open.phonetics = names[i] == "ph" || (!m_stack.empty() && m_stack.back().phonetics);
        open.greek = names[i] == "gk" || (!m_stack.empty() && m_stack.back().greek);
        m_stack.push_back(std::move(open));
    }
}

bool Renderer::render(QByteArrayView sgml, qsizetype from, qsizetype budget, qsizetype hardLimit, bool pastTarget)
{
    Oed2Scanner scanner(sgml, from);
    Oed2Token token;
    const size_t base = m_stack.size();
    bool targetEnded = budget < 0 || pastTarget;
    int tokens = 0;
    while (scanner.next(token)) {
        if (m_options.cancelled && ++tokens % 512 == 0 && m_options.cancelled()) {
            m_cancelled = true;
            return false;
        }
        switch (token.type) {
        case Oed2Token::Type::Text:
            text(token.text);
            break;
        case Oed2Token::Type::Start:
            if (budget >= 0 && targetEnded && m_rendered >= budget && (!pastTarget || m_newParagraph)) {
                return false; // stopped: the rest is built later
            }
            if (budget >= 0 && m_rendered >= hardLimit) {
                return false;
            }
            start(token.name, token.attributes);
            break;
        case Oed2Token::Type::End:
            end(token.name);
            if (m_stack.size() <= base) {
                targetEnded = true;
            }
            break;
        }
    }
    return true;
}

void Renderer::finish()
{
    closeSenseAnchor();
    while (m_document.paragraphs.size() > 1 && m_document.paragraphs.back().text.trimmed().isEmpty()) {
        m_document.paragraphs.pop_back();
    }
    for (auto &anchor : m_document.anchors) {
        if (anchor.paragraph >= int(m_document.paragraphs.size())) {
            anchor.paragraph = int(m_document.paragraphs.size()) - 1;
            anchor.offset = int(m_document.paragraphs.back().text.size());
        }
        if (anchor.endParagraph >= int(m_document.paragraphs.size())) {
            anchor.endParagraph = int(m_document.paragraphs.size()) - 1;
            anchor.endOffset = int(m_document.paragraphs.back().text.size());
        }
    }
    // Words of a full-text query.
    if (!m_options.highlightTerms.isEmpty()) {
        std::vector<QRegularExpression> patterns;
        for (const QString &term : m_options.highlightTerms) {
            const QString folded = foldOed2(QString(term).remove(u'"'));
            if (!folded.isEmpty()) {
                patterns.emplace_back(QRegularExpression::wildcardToRegularExpression(folded, QRegularExpression::UnanchoredWildcardConversion)
                                          .prepend(u'^')
                                          .append(u'$'));
            }
        }
        for (int p = 0; p < int(m_document.paragraphs.size()); ++p) {
            const QString &text = m_document.paragraphs[size_t(p)].text;
            forEachOed2Word(text, [&](QStringView word) {
                const QString folded = foldOed2(word);
                for (const QRegularExpression &pattern : patterns) {
                    if (pattern.match(folded).hasMatch()) {
                        const int start = int(word.data() - text.constData());
                        m_document.highlights.push_back({p, start, start + int(word.size())});
                        break;
                    }
                }
            });
        }
    }
}

}

std::unique_ptr<EntryDocument> buildOed2EntryDocument(const QByteArray &sgml, const SearchIndex &index, quint32 entry, const EntryStyle &style,
                                                      const EntryOptions &options, const QString &focus, bool firstPart)
{
    const auto entries = index.oedEntries();
    if (entry >= entries.size()) {
        throw CorpusError(QStringLiteral("No OED2 entry %1").arg(entry));
    }
    QElapsedTimer timer;
    timer.start();
    auto document = std::make_unique<EntryDocument>();
    document->entryId = oed2EntryId(entry);
    document->title = oed2EntryLabel(index, entry);
    document->font = style.font;
    document->width = style.width;
    document->margin = baseSize(style.font) * 2;
    Renderer renderer(index, entry, style, options, *document);

    // A long entry opened at a sense: that sense and about a screen beyond.
    // Opened at its head: about a screen from the start.
    const OedEntryRecord &record = entries[entry];
    const bool twoParts = firstPart && sgml.size() > Oed2FirstPartThreshold;
    constexpr qsizetype ScreenCharacters = 6000;
    constexpr qsizetype MostCharacters = 30000;
    quint32 sense = 0;
    if (twoParts && focus.startsWith(oed2EntryId(entry) + u'.') && !focus.contains(u'q')) {
        sense = focus.section(u'.', 1).toUInt();
    }
    if (sense > 0 && sense <= record.senseCount) {
        const qsizetype offset = index.oedSenses()[record.firstSense + sense - 1].offset;
        renderer.skipTo(sgml, offset);
        renderer.render(sgml, offset, ScreenCharacters, MostCharacters);
        // Started at a sense, it lacks the paragraphs before it even when it
        // reaches the end: always a first part, never cached as the entry.
        document->partial = true;
    } else {
        document->anchors.push_back({document->entryId, QStringLiteral("entry"), 0, 0});
        const bool head = twoParts && (focus.isEmpty() || focus == document->entryId);
        // From the start, a first part is the entry's beginning: partial only
        // when it stopped before the end.
        document->partial = !renderer.render(sgml, 0, head ? ScreenCharacters : -1, head ? MostCharacters : -1, true);
    }
    renderer.finish();
    if (renderer.cancelled()) {
        document->partial = true; // incomplete: never shown or cached as the entry
    }
    if (!document->partial && !document->anchors.empty() && document->anchors.front().id == document->entryId) {
        document->anchors.front().endParagraph = int(document->paragraphs.size()) - 1;
        document->anchors.front().endOffset = int(document->paragraphs.back().text.size());
    }
    document->buildNs = timer.nsecsElapsed();
    return document;
}

QStringList oed2RenderedTags()
{
    QStringList tags;
    for (auto it = styles().cbegin(); it != styles().cend(); ++it) {
        tags.append(QString::fromLatin1(it.key()));
    }
    tags.sort();
    return tags;
}

QString oed2SourceText(const QByteArray &sgml)
{
    const Oed2Entities &entities = Oed2Entities::builtin();
    const Oed2Phonetics &phonetics = Oed2Phonetics::builtin();
    QString text;
    Oed2Scanner scanner(sgml);
    Oed2Token token;
    int greek = 0;
    int ph = 0;
    while (scanner.next(token)) {
        if (token.type == Oed2Token::Type::Start) {
            greek += token.name == "gk";
            ph += token.name == "ph";
            text += u' ';
        } else if (token.type == Oed2Token::Type::End) {
            greek -= token.name == "gk";
            ph -= token.name == "ph";
            text += u' ';
        } else if (ph > 0) {
            text += phonetics.map(token.text);
        } else {
            QString mapped;
            appendOed2Text(mapped, token.text, greek > 0, entities);
            text += mapped.normalized(QString::NormalizationForm_C);
        }
    }
    return text.simplified();
}

QString oed2RenderedText(const EntryDocument &document)
{
    QStringList parts;
    for (const EntryParagraph &paragraph : document.paragraphs) {
        parts.append(QString(paragraph.text).remove(EntryIconSlot).remove(EntryIconGap));
    }
    return parts.join(u' ').simplified();
}

QJsonObject checkOed2Rendering(const Oed2Data &data, const SearchIndex &index, const std::function<void(qint64, qint64)> &progress)
{
    EntryStyle style;
    style.font = QFont(QStringLiteral("serif"), 10);
    style.width = 700;
    const auto entries = index.oedEntries();
    const Oed2Phonetics &phonetics = Oed2Phonetics::builtin();
    QJsonArray failures;
    qint64 failed = 0;
    QHash<QString, int> unknownTags;
    QJsonObject unmapped;
    for (quint32 e = 0; e < entries.size(); ++e) {
        if (progress && (e % 4096 == 0 || e + 1 == entries.size())) {
            progress(e + 1, qint64(entries.size()));
        }
        const QByteArray sgml = oed2EntrySgml(data, entries[e]);
        auto fail = [&](const QString &reason) {
            ++failed;
            if (failures.size() < 100) {
                failures.append(QJsonObject{{QStringLiteral("entry"), oed2EntryId(e)}, {QStringLiteral("label"), oed2EntryLabel(index, e)},
                                            {QStringLiteral("reason"), reason}});
            }
        };
        // Pronunciation symbols.
        for (qsizetype at = sgml.indexOf("<ph"); at >= 0; at = sgml.indexOf("<ph", at + 1)) {
            const qsizetype open = sgml.indexOf('>', at);
            const qsizetype close = sgml.indexOf("</ph>", open);
            if (open < 0 || close < 0) {
                break;
            }
            QByteArray missing;
            phonetics.map(QByteArrayView(sgml).sliced(open + 1, close - open - 1), &missing);
            for (const char symbol : missing) {
                const QString key = QString(QLatin1Char(symbol));
                if (!unmapped.contains(key)) {
                    unmapped.insert(key, oed2EntryId(e));
                }
            }
        }
        const auto document = buildOed2EntryDocument(sgml, index, e, style);
        for (auto it = document->unknownTags.cbegin(); it != document->unknownTags.cend(); ++it) {
            unknownTags[it.key()] += it.value();
        }
        const QString source = oed2SourceText(sgml);
        const QString rendered = oed2RenderedText(*document);
        // Every source character, in order.
        qsizetype r = 0;
        qsizetype s = 0;
        for (; s < source.size(); ++s) {
            const QChar c = source.at(s);
            if (c.isSpace()) {
                continue;
            }
            while (r < rendered.size() && rendered.at(r) != c) {
                ++r;
            }
            if (r == rendered.size()) {
                break;
            }
            ++r;
        }
        if (s < source.size()) {
            fail(QStringLiteral("text missing from the rendering at \u201c%1\u201d").arg(source.mid(qMax<qsizetype>(0, s - 20), 60)));
        }
    }
    QJsonObject tags;
    for (auto it = unknownTags.cbegin(); it != unknownTags.cend(); ++it) {
        tags.insert(it.key(), it.value());
    }
    return {{QStringLiteral("entries"), qint64(entries.size())},
            {QStringLiteral("failed_entries"), failed},
            {QStringLiteral("failures"), failures},
            {QStringLiteral("unknown_tags"), tags},
            {QStringLiteral("unmapped_phonetics"), unmapped},
            {QStringLiteral("ok"), failed == 0 && tags.isEmpty() && unmapped.isEmpty()}};
}

}
