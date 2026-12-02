#include "entrydocument.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QImageReader>
#include <QRegularExpression>
#include <QTextOption>
#include <QXmlStreamReader>

#include "corpus.h"
#include "corpuserror.h"
#include "entrylinks.h"
#include "validation.h"
#include "virtualfiles.h"

namespace cald {

namespace {

QSet<QString> tagSet(std::initializer_list<const char *> tags)
{
    QSet<QString> set;
    for (const char *tag : tags) {
        set.insert(QString::fromLatin1(tag));
    }
    return set;
}

// Every tag the supplied entry XML uses outside include fragments. A tag
// outside this set is counted in EntryDocument::unknownTags.
const QSet<QString> &knownTags()
{
    static const QSet<QString> tags = tagSet(
        {"b", "c", "cat-xref", "category", "cg", "clepan", "collpan", "cp-gw", "cp-head", "cp-title", "def", "dn", "eg", "entry", "examp",
         "extraexamp", "extraexamps", "fr", "freq", "gl", "gram", "grams", "gwblock", "gwblock_b", "gwblock_h", "head", "hw", "i", "idiom",
         "idiom_b", "idiom_h", "include", "inf", "infgrp", "infl", "lab", "label", "lex", "mcat", "nondv", "note", "note_icon", "nu", "obj",
         "phrasal_verb", "phrasal_verb_b", "phrasal_verb_h", "phrase", "phraserec", "phraserec_b", "phraserec_h", "picref", "picrefs", "pos",
         "posblock", "posblock_b", "posblock_h", "posblock_t", "posgram", "pron", "prons", "pronunciation-practice", "region", "runon",
         "runon_b", "runon_h", "sb", "scat", "scroll_tag", "sense", "sense_b", "sense_t", "senseno", "sk_img", "sm", "smartt",
         "smartt_container", "sp", "spellvar", "spoken-pron", "spoken-prons", "table", "td", "text", "title", "tr", "type", "u", "upan",
         "usage", "ussymbol", "v", "var", "verb-endings", "w", "word-building", "x", "xeg", "xref", "xtext"});
    return tags;
}

// Elements that start a paragraph (boxes in the original XUL rendering).
const QSet<QString> &blockTags()
{
    static const QSet<QString> tags = tagSet({"entry", "head", "posblock", "posblock_h", "posblock_b", "posblock_t", "gwblock", "gwblock_h",
                                              "gwblock_b", "sense", "sense_b", "sense_t", "idiom", "idiom_h", "idiom_b", "runon", "runon_h",
                                              "runon_b", "phrasal_verb", "phrasal_verb_h", "phrasal_verb_b", "phraserec", "phraserec_h",
                                              "phraserec_b", "examp", "extraexamp", "eg", "def", "category", "cg", "cp-title", "cp-head",
                                              "picrefs", "tr"});
    return tags;
}

// Elements whose id is the "context" a note or result selection refers to.
const QSet<QString> &contextBlocks()
{
    static const QSet<QString> tags = tagSet({"entry", "gwblock", "posblock", "idiom", "runon", "phrasal_verb", "phraserec"});
    return tags;
}

// Collapsible panels and their headers.
const QHash<QString, QString> &panels()
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("collpan"), QStringLiteral("Collocations")},       {QStringLiteral("clepan"), QStringLiteral("Common learner errors")},
        {QStringLiteral("extraexamps"), QStringLiteral("Extra examples")}, {QStringLiteral("upan"), QStringLiteral("Usage note")},
        {QStringLiteral("smartt"), QStringLiteral("SMART thesaurus")},
    };
    return labels;
}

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

// UK or US, from the speaker icon the original binds its playback to.
QString pronunciationVariant(const QString &iconType, const QString &title)
{
    if (iconType == u"snd/us_speak.png") {
        return QStringLiteral("US");
    }
    if (iconType == u"snd/uk_speak.png") {
        return QStringLiteral("UK");
    }
    return title.contains(u"American") ? QStringLiteral("US") : QStringLiteral("UK");
}

const QChar IconSlot(EntryIconSlot);
const QChar IconGap(EntryIconGap);

class Builder
{
public:
    Builder(const Corpus &corpus, const EntryStyle &style, const EntryOptions &options, EntryDocument &entry)
        : m_corpus(corpus)
        , m_style(style)
        , m_options(options)
        , m_entry(entry)
    {
        m_base.setForeground(style.text);
        m_base.setFont(style.font);
        m_muted = m_base;
        m_muted.setForeground(style.muted);
        m_entry.paragraphs.emplace_back();
    }

    void element(QXmlStreamReader &reader, const QTextCharFormat &inherited, bool included);
    // A bold heading paragraph linked to `href`, above a block of content.
    void heading(const QString &text, const QString &href, bool first);
    // A plain paragraph in the muted color.
    void note(const QString &text);
    void finish();
    QTextCharFormat m_base;

private:
    struct Frame {
        QString tag;
        QString id;
        QString className;
        QHash<QString, QString> spoken; // variant → file, of spoken-pron children
    };

    bool hidden(const QString &tag, const QXmlStreamAttributes &attributes) const;
    bool hasAncestor(QStringView tag) const;
    QString parentTag() const
    {
        return m_stack.size() >= 2 ? m_stack.at(m_stack.size() - 2).tag : QString();
    }
    QTextCharFormat formatFor(const QString &tag, const QTextCharFormat &inherited) const;
    void startParagraph(const QString &tag = {});
    void append(QStringView text, const QTextCharFormat &format);
    // A control: an icon slot, a label, linked to `href`.
    void control(const QString &icon, const QString &label, const QString &href);
    void icon(const QString &name, const QTextCharFormat &labelFormat);
    void image(const QString &source, const QString &href);
    // A space where the source stylesheet had padding or a margin. It is
    // added with the next text, and not at all before closing punctuation
    // ("[T]", not "[T ]") or at a paragraph's end.
    void space()
    {
        m_softSpace = !current().text.isEmpty() && !current().text.back().isSpace();
    }
    bool m_softSpace = false;
    QString context() const;
    QStringList ancestorIds() const;
    void content(QXmlStreamReader &reader, const QTextCharFormat &format, bool included);
    EntryParagraph &current()
    {
        return m_entry.paragraphs.back();
    }
    int paragraph() const
    {
        return int(m_entry.paragraphs.size()) - 1;
    }
    int offset()
    {
        return int(current().text.size());
    }

    const Corpus &m_corpus;
    const EntryStyle &m_style;
    const EntryOptions &m_options;
    EntryDocument &m_entry;
    QTextCharFormat m_muted;
    std::vector<Frame> m_stack;
    QStringList m_includes;
    int m_panels = 0;
};

bool Builder::hasAncestor(QStringView tag) const
{
    for (size_t i = 0; i + 1 < m_stack.size(); ++i) {
        if (m_stack[i].tag == tag) {
            return true;
        }
    }
    return false;
}

// UK and US speaker preferences are applied where the recording's variant
// is known, in element().
bool Builder::hidden(const QString &tag, const QXmlStreamAttributes &attributes) const
{
    static const QSet<QString> always = tagSet({"infs", "sense_h", "note", "scroll_tag"});
    if (always.contains(tag)) {
        return true;
    }
    // Duplicated header data the original stylesheet hid.
    const QString parent = parentTag();
    if ((parent == u"posblock" && (tag == u"headpan" || tag == u"posblock_h")) || (parent == u"phrasal_verb" && tag == u"phrasal_verb_h")
        || (parent == u"gwblock_h2" && tag == u"gw") || (tag == u"pos" && hasAncestor(u"posblock_h2")) || (tag == u"gram" && hasAncestor(u"head"))) {
        return true;
    }
    // Display preferences.
    const EntryOptions &o = m_options;
    if ((!o.phonetics && (tag == u"pron" || tag == u"prons")) || (!o.grammar && (tag == u"gram" || tag == u"grams"))
        || (!o.irregular && tag == u"infgrp") || (!o.smart && tag == u"smartt_container") || (!o.microphones && tag == u"pronunciation-practice")) {
        return true;
    }
    static const QSet<QString> buttons = tagSet({"collpan", "clepan", "extraexamps", "word-building", "verb-endings", "upan"});
    if (!o.otherButtons && buttons.contains(tag)) {
        return true;
    }
    // QUICKfind and SUPERwrite show a plain lookup (qf.css, sw.css).
    const bool pictureTable = tag == u"table" && attributes.value(u"class") == u"picture_table";
    const bool includeInSense = tag == u"include" && hasAncestor(u"sense");
    if (o.mode == EntryOptions::Mode::QuickFind) {
        static const QSet<QString> quick = tagSet({"pron", "prons", "slash", "pronunciation-practice", "smartt", "smartt_container", "clepan",
                                                   "collpan", "upan", "extraexamps", "word-building", "verb-endings"});
        return quick.contains(tag) || pictureTable || includeInSense;
    }
    if (o.mode == EntryOptions::Mode::SuperWrite) {
        static const QSet<QString> super = tagSet({"prons", "slash", "pronunciation-practice", "smartt_container", "picrefs"});
        return super.contains(tag) || pictureTable || includeInSense;
    }
    return false;
}

QTextCharFormat Builder::formatFor(const QString &tag, const QTextCharFormat &inherited) const
{
    QTextCharFormat format = inherited;
    if (tag == u"hw" || tag == u"phrase" || tag == u"w" || tag == u"b") {
        format.setFontWeight(QFont::Bold);
        if (tag == u"hw" && parentTag() == u"head" && !hasAncestor(u"sense")) {
            relativeFontSize(format, m_style.font, 1.8);
        }
    } else if (tag == u"pron") {
        format.setForeground(m_style.muted);
    } else if (tag == u"pos" || tag == u"posabb" || tag == u"gram" || tag == u"region" || tag == u"lab" || tag == u"usage") {
        format.setForeground(m_style.muted);
        relativeFontSize(format, m_style.font, 0.85);
    } else if (tag == u"senseno") {
        format.setFontWeight(QFont::Bold);
        format.setForeground(m_style.accent);
    } else if (tag == u"gw") {
        format.setForeground(m_style.accent);
        format.setFontWeight(QFont::DemiBold);
        relativeFontSize(format, m_style.font, 0.85);
    } else if (tag == u"gwblock_h" || tag == u"idiom_h" || tag == u"phrasal_verb_h" || tag == u"runon_h") {
        relativeFontSize(format, m_style.font, 1.2);
    } else if (tag == u"eg" || tag == u"i" || tag == u"xeg") {
        format.setFontItalic(true);
        if (tag != u"i") {
            format.setForeground(m_style.muted);
        }
    } else if (tag == u"u") {
        format.setFontUnderline(true);
    } else if (tag == u"x" || tag == u"xref" || tag == u"nondv" || tag == u"cat-xref" || tag == u"picref") {
        format.setForeground(m_style.link);
    } else if (tag == u"freq") {
        format.setForeground(m_style.accent);
        relativeFontSize(format, m_style.font, 0.75);
    }
    return format;
}

void Builder::startParagraph(const QString &tag)
{
    m_softSpace = false;
    if (!current().text.trimmed().isEmpty() || !current().imagePath.isEmpty()) {
        m_entry.paragraphs.emplace_back();
    } else {
        current() = EntryParagraph();
    }
    EntryParagraph &p = current();
    const qreal size = baseSize(m_style.font);
    if (tag == u"head") {
        p.bottomMargin = size;
    } else if (tag == u"gwblock_h" || tag == u"idiom_h" || tag == u"phrasal_verb_h" || tag == u"runon_h") {
        p.topMargin = size * 1.4;
    } else if (tag == u"sense") {
        p.topMargin = size * 0.8;
    } else if (tag == u"eg" || tag == u"extraexamp" || tag == u"examp") {
        p.indent = size * 1.5;
    }
}

void Builder::append(QStringView text, const QTextCharFormat &format)
{
    if (m_softSpace) {
        m_softSpace = false;
        static const QString closing = QStringLiteral("]),.;:!?");
        const QStringView rest = text.trimmed();
        if (!rest.isEmpty() && !closing.contains(rest.front()) && !text.front().isSpace()) {
            append(u" ", m_base);
        }
    }
    EntryParagraph &p = current();
    // Collapse white space as HTML does; no space at a paragraph start.
    QString collapsed;
    collapsed.reserve(text.size());
    bool space = p.text.isEmpty() || p.text.back().isSpace();
    for (QChar c : text) {
        if (c.isSpace() && c != IconSlot) {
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
    if (!p.formats.isEmpty() && p.formats.last().format == format && p.formats.last().start + p.formats.last().length == start) {
        p.formats.last().length += int(collapsed.size());
    } else {
        p.formats.append({start, int(collapsed.size()), format});
    }
}

void Builder::control(const QString &icon, const QString &label, const QString &href)
{
    QTextCharFormat format = m_base;
    format.setForeground(m_style.link);
    relativeFontSize(format, m_style.font, 0.85);
    if (!current().text.isEmpty() && !current().text.back().isSpace()) {
        append(u" ", m_base);
    }
    const int start = offset();
    this->icon(icon, format);
    append(label, format);
    m_entry.links.push_back({paragraph(), start, offset(), href});
    append(u" ", m_base);
}

void Builder::icon(const QString &name, const QTextCharFormat &labelFormat)
{
    const int start = offset();
    m_entry.icons.push_back({paragraph(), start, name});
    // Keep parsing usable from QCoreApplication maintenance tools. The
    // GUI-dependent font measurements are applied only when laying out.
    QTextCharFormat slotFormat = labelFormat;
    slotFormat.setFont(m_style.font);
    current().text += IconSlot;
    current().text += IconGap;
    current().formats.append({start, 1, slotFormat});
    current().formats.append({start + 1, 1, labelFormat});
}

void Builder::image(const QString &source, const QString &href)
{
    const QString collection = m_corpus.find(QStringLiteral("thumb"), source) >= 0 ? QStringLiteral("thumb") : QStringLiteral("pict");
    QByteArray data = m_corpus.read(collection, source);
    QBuffer buffer(&data);
    QImageReader reader(&buffer);
    QSize size = reader.size();
    if (!size.isValid()) {
        throw CorpusError(QStringLiteral("Unreadable illustration %1/%2").arg(collection, source));
    }
    // Thumbnails at their size; anything wider than the text column is scaled down.
    const qreal maximum = m_style.width - 4 * baseSize(m_style.font);
    if (size.width() > maximum) {
        size = size.scaled(int(maximum), size.height(), Qt::KeepAspectRatio);
    }
    reader.setScaledSize(size);
    const QImage decoded = reader.read();
    if (decoded.isNull()) {
        throw CorpusError(QStringLiteral("Unreadable illustration %1/%2: %3").arg(collection, source, reader.errorString()));
    }
    startParagraph();
    EntryParagraph &p = current();
    p.imageCollection = collection;
    p.imagePath = source;
    p.imageSize = size;
    p.image = decoded;
    p.imageLink = href;
    m_entry.paragraphs.emplace_back();
}

QString Builder::context() const
{
    for (auto it = m_stack.rbegin(); it != m_stack.rend(); ++it) {
        if (contextBlocks().contains(it->tag) && !it->id.isEmpty()) {
            return it->id;
        }
    }
    return m_entry.entryId;
}

QStringList Builder::ancestorIds() const
{
    QStringList ids;
    for (const Frame &frame : m_stack) {
        if (!frame.id.isEmpty()) {
            ids.append(frame.id);
        }
    }
    return ids;
}

void Builder::content(QXmlStreamReader &reader, const QTextCharFormat &format, bool included)
{
    while (!reader.atEnd()) {
        switch (reader.readNext()) {
        case QXmlStreamReader::StartElement:
            element(reader, format, included);
            break;
        case QXmlStreamReader::Characters:
            append(reader.text(), format);
            break;
        case QXmlStreamReader::EndElement:
            return;
        case QXmlStreamReader::DTD:
        case QXmlStreamReader::EntityReference:
            throw CorpusError(QStringLiteral("XML document types and entities are forbidden"));
        default:
            break;
        }
    }
}

void Builder::element(QXmlStreamReader &reader, const QTextCharFormat &inherited, bool included)
{
    const QString tag = reader.name().toString();
    const QXmlStreamAttributes attributes = reader.attributes();
    if (tag == u"script" || tag == u"iframe" || tag == u"object" || tag == u"style") {
        throw CorpusError(QStringLiteral("Executable source tag is not permitted in entry XML: %1").arg(tag));
    }
    if (!included && !knownTags().contains(tag)) {
        ++m_entry.unknownTags[tag];
    }
    m_stack.push_back({tag, included ? QString() : attributes.value(u"id").toString(), attributes.value(u"class").toString(), {}});
    struct Pop {
        std::vector<Frame> &stack;
        ~Pop()
        {
            stack.pop_back();
        }
    } pop{m_stack};

    if (hidden(tag, attributes)) {
        reader.skipCurrentElement();
        return;
    }
    const QString id = m_stack.back().id;
    // Source element anchors describe their own content, after its block
    // boundary, rather than the end of the preceding paragraph.
    if (blockTags().contains(tag) || panels().contains(tag) || tag == u"include") {
        startParagraph(tag);
    }
    const size_t anchorIndex = m_entry.anchors.size();
    if (!id.isEmpty()) {
        m_entry.anchors.push_back({id, tag, paragraph(), offset()});
    }
    // Records where the element ends, however this function returns.
    struct End {
        Builder &builder;
        size_t index;
        bool tracked;
        ~End()
        {
            if (tracked) {
                builder.m_entry.anchors[index].endParagraph = builder.paragraph();
                builder.m_entry.anchors[index].endOffset = builder.offset();
            }
        }
    } end{*this, anchorIndex, !id.isEmpty()};

    if (tag == u"include" && attributes.hasAttribute(u"path")) {
        const QString path = cleanPath(attributes.value(u"path").toString());
        if (m_includes.contains(path) || m_includes.size() >= 32) {
            throw CorpusError(QStringLiteral("Cyclic or excessively deep include: %1").arg(path));
        }
        reader.skipCurrentElement();
        startParagraph(); // the original shows an included header as a block
        QXmlStreamReader fragment(m_corpus.read(QStringLiteral("fs/include"), path));
        m_includes.append(path);
        while (!fragment.atEnd()) {
            const QXmlStreamReader::TokenType token = fragment.readNext();
            if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
                throw CorpusError(QStringLiteral("XML document types and entities are forbidden in %1").arg(path));
            }
            if (token == QXmlStreamReader::StartElement) {
                element(fragment, inherited, true);
            }
        }
        m_includes.removeLast();
        if (fragment.hasError()) {
            throw CorpusError(QStringLiteral("Malformed include %1: %2").arg(path, fragment.errorString()));
        }
        startParagraph();
        return;
    }
    if (tag == u"sk_img") {
        const QString source = attributes.value(u"src").toString();
        if (!source.isEmpty() && !attributes.hasAttribute(u"skin")) {
            static const QRegularExpression pictureCall(QStringLiteral(R"(^openPictureDictionary\((\d+),\s*['"](\d+)['"]\)$)"));
            const QRegularExpressionMatch target = pictureCall.match(attributes.value(u"onclick").toString());
            image(cleanPath(source), target.hasMatch() ? actionLink(QStringLiteral("picture"), {{QStringLiteral("row"), target.captured(1)},
                                                                                              {QStringLiteral("area"), target.captured(2)}})
                                                       : QString());
        }
        reader.skipCurrentElement(); // presentation icons are replaced by labelled controls
        return;
    }
    if (tag == u"spoken-pron") {
        // The icon child names the variant; read it before rendering.
        QString file = attributes.value(u"file").toString();
        QString iconType;
        while (reader.readNextStartElement()) {
            if (reader.name() == u"sk_img") {
                iconType = reader.attributes().value(u"type").toString();
            }
            reader.skipCurrentElement();
        }
        const QString variant = pronunciationVariant(iconType, attributes.value(u"title").toString());
        if ((variant == u"UK" && !m_options.ukSpeakers) || (variant == u"US" && !m_options.usSpeakers)) {
            return;
        }
        if (!file.isEmpty()) {
            file = cleanPath(file);
            if (m_stack.size() >= 2) {
                m_stack[m_stack.size() - 2].spoken.insert(variant, m_stack[m_stack.size() - 2].spoken.value(variant, file));
            }
            m_entry.recordings.push_back({variant, file, ancestorIds()});
            control(QStringLiteral("audio-volume-high"), variant, actionLink(QStringLiteral("play"), {{QStringLiteral("path"), file}}));
        }
        return;
    }
    if (tag == u"pronunciation-practice") {
        reader.skipCurrentElement();
        const QHash<QString, QString> files = m_stack.size() >= 2 ? m_stack[m_stack.size() - 2].spoken : QHash<QString, QString>();
        control(QStringLiteral("audio-input-microphone"), QStringLiteral("Practise"),
                actionLink(QStringLiteral("record"), {{QStringLiteral("id"), m_entry.entryId},
                                                      {QStringLiteral("word"), attributes.value(u"pword").toString().left(256)},
                                                      {QStringLiteral("uk"), files.value(QStringLiteral("UK"))},
                                                      {QStringLiteral("us"), files.value(QStringLiteral("US"))}}));
        return;
    }
    if (tag == u"note_icon") {
        reader.skipCurrentElement();
        control(QStringLiteral("document-edit"), QStringLiteral("Note"),
                actionLink(QStringLiteral("note"), {{QStringLiteral("id"), m_entry.entryId}, {QStringLiteral("sense"), context()}}));
        return;
    }
    if (tag == u"word-building" || tag == u"verb-endings") {
        // The icon's file names the page after its first slash; entries spell
        // verb endings "vendings/V…" while the collection is vending.
        QString file;
        while (reader.readNextStartElement()) {
            if (reader.name() == u"sk_img") {
                file = reader.attributes().value(u"file").toString();
            }
            reader.skipCurrentElement();
        }
        const bool building = tag == u"word-building";
        if (!file.contains(u'/')) {
            throw CorpusError(QStringLiteral("%1 reference has no source file").arg(building ? QStringLiteral("Word building") : QStringLiteral("Verb endings")));
        }
        control(building ? QStringLiteral("format-text-bold") : QStringLiteral("format-list-unordered"),
                building ? QStringLiteral("Word building") : QStringLiteral("Verb endings"),
                actionLink(QStringLiteral("supplement"), {{QStringLiteral("collection"), building ? QStringLiteral("extra/wordbuild") : QStringLiteral("extra/vending")},
                                                          {QStringLiteral("path"), cleanPath(file.section(u'/', 1) + QStringLiteral(".HTM"))}}));
        return;
    }
    if (panels().contains(tag)) {
        const QString key = id.isEmpty() ? QStringLiteral("p%1").arg(m_panels) : id;
        ++m_panels;
        const bool expanded = m_options.expandAll || m_options.expanded.contains(key);
        startParagraph();
        QTextCharFormat header = m_base;
        header.setFontWeight(QFont::DemiBold);
        header.setForeground(m_style.link);
        m_entry.supplements.push_back({key, panels().value(tag), paragraph(), expanded});
        const int start = offset();
        icon(expanded ? QStringLiteral("go-down") : QStringLiteral("go-next"), header);
        append(panels().value(tag), header);
        m_entry.links.push_back({paragraph(), start, offset(), actionLink(QStringLiteral("expand"), {{QStringLiteral("key"), key}})});
        startParagraph();
        if (!expanded) {
            reader.skipCurrentElement();
            return;
        }
        if (tag == u"smartt") {
            // Each category link lists the panel's other categories as "See also".
            const size_t firstLink = m_entry.links.size();
            QStringList codes;
            content(reader, inherited, included);
            for (size_t i = firstLink; i < m_entry.links.size(); ++i) {
                if (m_entry.links[i].href.startsWith(u"cald:category/")) {
                    codes.append(parseEntryLink(m_entry.links[i].href).target);
                }
            }
            for (size_t i = firstLink; i < m_entry.links.size(); ++i) {
                if (m_entry.links[i].href.startsWith(u"cald:category/")) {
                    const QString code = parseEntryLink(m_entry.links[i].href).target;
                    QStringList also = codes;
                    also.removeAll(code);
                    m_entry.links[i].href = categoryLink(code, also);
                }
            }
        } else {
            content(reader, inherited, included);
        }
        startParagraph();
        return;
    }

    const QTextCharFormat format = formatFor(tag, inherited);
    if (tag == u"ussymbol") {
        reader.skipCurrentElement();
        append(u"US ", format);
        return;
    }
    if (tag == u"c" && attributes.hasAttribute(u"reglabel")) {
        QTextCharFormat label = m_muted;
        relativeFontSize(label, m_style.font, 0.85);
        append(QString(attributes.value(u"reglabel").toString() + u' '), label);
    }
    // The source stylesheet spaced these with padding and margins.
    static const QSet<QString> spacedBefore = tagSet({"pron", "gw", "prons", "infgrp", "grams"});
    static const QSet<QString> spacedAfter = tagSet({"pos", "posabb", "gram", "grams", "region", "lab", "usage", "senseno", "gw", "pron", "prons",
                                                     "hw", "posgram", "infgrp", "freq", "xtext", "type", "cat-xref"});
    if (spacedBefore.contains(tag)) {
        space();
    }
    if (tag == u"cat-xref" && !m_entry.links.empty()) {
        const auto &previous = m_entry.links.back();
        if (previous.paragraph == paragraph() && previous.href.startsWith(u"cald:category/")
            && current().text.mid(previous.end).trimmed().isEmpty()) {
            // Keep the separator subdued and outside both clickable labels.
            append(u" · ", m_muted);
        }
    }
    const int linkParagraph = paragraph();
    const int linkStart = offset();
    content(reader, format, included);
    const bool sameParagraph = paragraph() == linkParagraph;
    const QString text = sameParagraph ? current().text.mid(linkStart) : QString();
    auto link = [&](const QString &href) {
        if (sameParagraph && offset() > linkStart) {
            m_entry.links.push_back({linkParagraph, linkStart, offset(), href});
        }
    };
    if (tag == u"freq" && text.trimmed().isEmpty()) {
        append(attributes.value(u"title").toString().section(u':', 0, 0), format);
    } else if (tag == u"x" && attributes.hasAttribute(u"ref_entry")) {
        const QString target = attributes.value(u"ref_entry").toString();
        idPath(target);
        static const QRegularExpression sourceId(QStringLiteral("^\\d{9}$"));
        const QString focus = attributes.value(u"focus").toString();
        link(entryLink(target, sourceId.match(focus).hasMatch() ? focus : QString()));
    } else if (tag == u"x" && attributes.hasAttribute(u"onclick")) {
        static const QRegularExpression studyCall(QStringLiteral(R"(^openStudyPage\(['"]([01])['"],\s*['"](\d+)['"]\)$)"));
        const QRegularExpressionMatch target = studyCall.match(attributes.value(u"onclick").toString());
        if (target.hasMatch()) {
            link(actionLink(QStringLiteral("study"), {{QStringLiteral("group"), target.captured(1)}, {QStringLiteral("row"), target.captured(2)}}));
        }
    } else if (tag == u"nondv" && !text.trimmed().isEmpty()) {
        link(actionLink(QStringLiteral("lookup"), {{QStringLiteral("text"), text.trimmed().left(256)}}));
    } else if (tag == u"cat-xref") {
        link(categoryLink(attributes.value(u"code").toString()));
    } else if (tag == u"picref") {
        // "See picture: foot" (the original main view's #pic binding).
        static const QRegularExpression pictureCall(QStringLiteral(R"re(^openPictureDictionary\((\d+),\s*['"](\d+)['"]\)$)re"));
        const QRegularExpressionMatch target = pictureCall.match(attributes.value(u"onclick").toString());
        if (target.hasMatch()) {
            link(actionLink(QStringLiteral("picture"), {{QStringLiteral("row"), target.captured(1)}, {QStringLiteral("area"), target.captured(2)}}));
        }
    }
    if (tag == u"hw" && m_entry.title.isEmpty()) {
        m_entry.title = text.trimmed();
    }
    if (tag == u"td" || spacedAfter.contains(tag)) {
        space();
    }
}

void Builder::heading(const QString &text, const QString &href, bool first)
{
    startParagraph();
    current().topMargin = first ? 0 : baseSize(m_style.font) * 1.6;
    QTextCharFormat format = m_base;
    format.setFontWeight(QFont::Bold);
    format.setForeground(m_style.link);
    const int start = offset();
    append(text, format);
    m_entry.links.push_back({paragraph(), start, offset(), href});
    startParagraph();
}

void Builder::note(const QString &text)
{
    startParagraph();
    current().topMargin = baseSize(m_style.font);
    append(text, m_muted);
    startParagraph();
}

void Builder::finish()
{
    while (m_entry.paragraphs.size() > 1 && m_entry.paragraphs.back().text.trimmed().isEmpty() && m_entry.paragraphs.back().imagePath.isEmpty()) {
        m_entry.paragraphs.pop_back();
    }
    for (auto &anchor : m_entry.anchors) {
        if (anchor.paragraph >= int(m_entry.paragraphs.size())) {
            anchor.paragraph = int(m_entry.paragraphs.size()) - 1;
            anchor.offset = int(m_entry.paragraphs.back().text.size());
        }
        if (anchor.endParagraph >= int(m_entry.paragraphs.size())) {
            anchor.endParagraph = int(m_entry.paragraphs.size()) - 1;
            anchor.endOffset = int(m_entry.paragraphs.back().text.size());
        }
    }
}

std::unique_ptr<QTextLayout> layoutOne(const EntryDocument &document, const EntryParagraph &paragraph, qreal &height)
{
    if (!paragraph.imagePath.isEmpty()) {
        height = paragraph.imageSize.height();
        return nullptr;
    }
    auto layout = std::make_unique<QTextLayout>(paragraph.text, document.font);
    auto formats = paragraph.formats;
    if (paragraph.text.contains(IconSlot)) {
        // Icons use 90% of the base line height, which is larger than an
        // em space in the reduced label font. Reserve the full line height.
        QFont slotFont = document.font;
        slotFont.setLetterSpacing(QFont::AbsoluteSpacing, 0);
        const QFontMetricsF metrics(slotFont);
        slotFont.setLetterSpacing(QFont::AbsoluteSpacing,
                                  qMax<qreal>(0, qCeil(metrics.height()) - metrics.horizontalAdvance(IconSlot)));
        for (auto &range : formats) {
            if (range.length == 1 && paragraph.text.at(range.start) == IconSlot)
                range.format.setFont(slotFont);
        }
    }
    layout->setFormats(formats);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    if (!paragraph.tabs.isEmpty()) {
        option.setTabArray(paragraph.tabs);
    }
    layout->setTextOption(option);
    layout->setCacheEnabled(true);
    const qreal available = document.width - 2 * document.margin - paragraph.indent;
    // Keep text and icons clear of a section's highlight border, even when
    // adjacent paragraphs have no explicit semantic margin.
    constexpr qreal verticalInset = 2;
    qreal y = verticalInset;
    layout->beginLayout();
    for (QTextLine line = layout->createLine(); line.isValid(); line = layout->createLine()) {
        line.setLineWidth(qMax<qreal>(available, 10));
        line.setPosition(QPointF(0, y));
        y += line.height();
    }
    layout->endLayout();
    height = y + verticalInset;
    return layout;
}

qreal nextTop(const EntryDocument &document)
{
    if (document.laidOut == 0) {
        return document.margin;
    }
    const EntryParagraph &previous = document.paragraphs[size_t(document.laidOut - 1)];
    return previous.y + previous.height + previous.bottomMargin;
}

void place(EntryDocument &document, EntryParagraph &paragraph)
{
    paragraph.y = nextTop(document) + paragraph.topMargin;
    if (paragraph.layout) {
        paragraph.layout->setPosition(QPointF(document.margin + paragraph.indent, paragraph.y));
    }
    ++document.laidOut;
}

}

qreal EntryDocument::laidOutHeight() const
{
    if (laidOut == 0) {
        return 2 * margin;
    }
    const EntryParagraph &last = paragraphs[size_t(laidOut - 1)];
    return last.y + last.height + last.bottomMargin + margin;
}

int EntryDocument::paragraphOf(const QString &id) const
{
    const Anchor *found = anchor(id);
    return found ? found->paragraph : -1;
}

const EntryDocument::Anchor *EntryDocument::anchor(const QString &id) const
{
    for (const Anchor &a : anchors) {
        if (a.id == id) {
            return &a;
        }
    }
    return nullptr;
}

QString EntryDocument::plainText() const
{
    QStringList lines;
    for (const EntryParagraph &paragraph : paragraphs) {
        if (paragraph.imagePath.isEmpty()) {
            lines.append(QString(paragraph.text).remove(IconSlot).remove(IconGap).trimmed());
        }
    }
    return lines.join(u'\n');
}

QString autoplayRecording(const EntryDocument &document, const QString &variant, const QString &focus)
{
    if (variant != u"UK" && variant != u"US") {
        return {};
    }
    for (const EntryDocument::Recording &recording : document.recordings) {
        if (recording.variant == variant && (focus.isEmpty() || recording.ancestors.contains(focus))) {
            return recording.path;
        }
    }
    return {};
}

void warmTextLayout(const EntryStyle &style)
{
    EntryDocument document;
    document.font = style.font;
    document.width = style.width;
    QTextCharFormat base;
    base.setFont(style.font);
    EntryParagraph paragraph;
    auto add = [&](const QString &text, const QTextCharFormat &format) {
        paragraph.formats.append({int(paragraph.text.size()), int(text.size()), format});
        paragraph.text += text;
    };
    // The text styles both dictionaries use, including the OED2's small
    // capitals, sans serif, superscripts and subscripts, with the scripts
    // and signs whose fallback fonts would otherwise be found on the first
    // entry: IPA, Greek, Hebrew, Cyrillic, and the OED's status and
    // reference signs.
    const QString sample = QStringLiteral("The quick brown fox jumps over the lazy dog /ˈdɪkʃənəri/ ABC 123 [T] verb noun UK US ");
    for (bool bold : {false, true}) {
        for (bool italic : {false, true}) {
            QTextCharFormat format = base;
            format.setFontWeight(bold ? QFont::Bold : QFont::Normal);
            format.setFontItalic(italic);
            relativeFontSize(format, style.font, bold && italic ? 0.85 : 1.0);
            add(sample, format);
        }
    }
    QTextCharFormat smallCaps = base;
    smallCaps.setFontCapitalization(QFont::SmallCaps);
    add(QStringLiteral("Chaucer Shakespeare Milton "), smallCaps);
    QTextCharFormat sans = base;
    sans.setFontFamilies({QStringLiteral("sans-serif")});
    sans.setFontStyleHint(QFont::SansSerif);
    add(QStringLiteral("Sans serif 1, 2 "), sans);
    QTextCharFormat superscript = base;
    superscript.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
    add(QStringLiteral("12 "), superscript);
    QTextCharFormat subscript = base;
    subscript.setVerticalAlignment(QTextCharFormat::AlignSubScript);
    add(QStringLiteral("2 "), subscript);
    add(QStringLiteral("æ ɛ ʃ ʒ ŋ θ ð ɔ ʌ ː ˌ ǣ ȝ þ ƿ λόγος עִבְרִית слово † ‖ ¶ § ½ ⅓ ° ′ ″ ― … "), base);
    qreal height = 0;
    layoutOne(document, paragraph, height);
}

std::unique_ptr<EntryDocument> buildEntryDocument(const Corpus &corpus, const QString &path, const EntryStyle &style, const EntryOptions &options)
{
    auto result = std::make_unique<EntryDocument>();
    QElapsedTimer timer;
    timer.start();
    result->font = style.font;
    result->width = style.width;
    result->margin = baseSize(style.font) * 2;
    const QByteArray xml = corpus.read(QStringLiteral("fs"), path);
    QXmlStreamReader reader(xml);
    Builder builder(corpus, style, options, *result);
    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
            throw CorpusError(QStringLiteral("XML document types and entities are forbidden in %1").arg(path));
        }
        if (token == QXmlStreamReader::StartElement) {
            if (result->entryId.isEmpty()) {
                result->entryId = reader.attributes().value(u"id").toString();
            }
            builder.element(reader, builder.m_base, false);
        }
    }
    if (reader.hasError()) {
        throw CorpusError(QStringLiteral("Malformed entry %1: %2").arg(path, reader.errorString()));
    }
    builder.finish();
    result->buildNs = timer.nsecsElapsed();
    return result;
}

std::unique_ptr<EntryDocument> buildResultsDocument(const Corpus &corpus, const std::vector<ResultItem> &results, const QString &title,
                                                    const EntryStyle &style, const EntryOptions &options, size_t limit)
{
    auto result = std::make_unique<EntryDocument>();
    QElapsedTimer timer;
    timer.start();
    result->title = title;
    result->font = style.font;
    result->width = style.width;
    result->margin = baseSize(style.font) * 2;
    Builder builder(corpus, style, options, *result);
    const size_t count = std::min(results.size(), limit);
    for (size_t i = 0; i < count; ++i) {
        const ResultItem &item = results[i];
        builder.heading(item.label, entryLink(item.entryId, item.senseId), i == 0);
        const QByteArray xml = corpus.read(QStringLiteral("as"), item.sensePath);
        QXmlStreamReader reader(xml);
        while (!reader.atEnd()) {
            const QXmlStreamReader::TokenType token = reader.readNext();
            if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
                throw CorpusError(QStringLiteral("XML document types and entities are forbidden in %1").arg(item.sensePath));
            }
            if (token == QXmlStreamReader::StartElement) {
                builder.element(reader, builder.m_base, false);
            }
        }
        if (reader.hasError()) {
            throw CorpusError(QStringLiteral("Malformed sense %1: %2").arg(item.sensePath, reader.errorString()));
        }
    }
    if (count < results.size()) {
        builder.note(QStringLiteral("Showing %1 of %2 matches.").arg(count).arg(results.size()));
        builder.heading(QStringLiteral("Show %1 more").arg(std::min<size_t>(limit, results.size() - count)),
                        actionLink(QStringLiteral("more"), {{QStringLiteral("count"), QString::number(count + limit)}}), false);
    }
    builder.finish();
    result->buildNs = timer.nsecsElapsed();
    return result;
}

int layoutParagraphs(EntryDocument &document, qreal untilY)
{
    QElapsedTimer timer;
    timer.start();
    const int before = document.laidOut;
    while (document.laidOut < int(document.paragraphs.size())) {
        EntryParagraph &paragraph = document.paragraphs[size_t(document.laidOut)];
        paragraph.layout = layoutOne(document, paragraph, paragraph.height);
        place(document, paragraph);
        if (untilY >= 0 && paragraph.y + paragraph.height > untilY) {
            break;
        }
    }
    document.layoutNs += timer.nsecsElapsed();
    return document.laidOut - before;
}

void layoutThrough(EntryDocument &document, int paragraph, qreal extra)
{
    while (document.laidOut <= paragraph && document.laidOut < int(document.paragraphs.size())) {
        layoutParagraphs(document, 0); // one paragraph at a time
    }
    const qreal target = paragraph >= 0 && paragraph < document.laidOut ? document.paragraphs[size_t(paragraph)].y : 0;
    layoutParagraphs(document, target + extra);
}

ParagraphLayouts layoutRange(const EntryDocument &document, int first, int end)
{
    ParagraphLayouts result;
    result.first = first;
    for (int i = first; i < end && i < int(document.paragraphs.size()); ++i) {
        qreal height = 0;
        result.layouts.push_back(layoutOne(document, document.paragraphs[size_t(i)], height));
        result.heights.push_back(height);
    }
    return result;
}

void attachLayouts(EntryDocument &document, ParagraphLayouts &&layouts)
{
    if (layouts.first != document.laidOut) {
        return; // out of order: a newer layout pass replaced this one
    }
    for (size_t i = 0; i < layouts.layouts.size(); ++i) {
        EntryParagraph &paragraph = document.paragraphs[size_t(document.laidOut)];
        paragraph.height = layouts.heights[i];
        paragraph.layout = std::move(layouts.layouts[i]);
        place(document, paragraph);
    }
}

}
