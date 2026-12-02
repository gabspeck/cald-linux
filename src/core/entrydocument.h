#pragma once

#include <QColor>
#include <QFont>
#include <QHash>
#include <QImage>
#include <QList>
#include <QSet>
#include <QSize>
#include <QString>
#include <QTextLayout>

#include <functional>
#include <memory>
#include <vector>

namespace cald {

class Corpus;

// Layout-only control glyph slots; strip these from copied/accessible text.
inline constexpr char16_t EntryIconSlot = u'\u2007';
inline constexpr char16_t EntryIconGap = u'\u202f';

// Colors and fonts for rendered entries, taken from the desktop theme on the
// interface thread and passed by value to the builder on the lookup thread.
// The text-size preference is applied to `font` before building.
struct EntryStyle {
    QFont font;
    QColor text;
    QColor muted;    // phonetics, labels, examples
    QColor accent;   // sense numbers, guide words
    QColor link;
    QColor background;
    qreal width = 800; // layout width in device-independent pixels
};

// What an entry shows: the display preferences, the window mode, and which
// supplements are expanded.
struct EntryOptions {
    bool phonetics = true;
    bool ukSpeakers = true;
    bool usSpeakers = true;
    bool microphones = true;
    bool grammar = true;
    bool irregular = true; // irregular word endings
    bool smart = true;     // SMART thesaurus panels
    bool otherButtons = true; // collocations, learner errors, extra examples, usage notes, word building, verb endings
    enum class Mode { Main, QuickFind, SuperWrite };
    Mode mode = Mode::Main;
    QSet<QString> expanded; // supplement keys shown open
    bool expandAll = false;
    // OED2: the words of a full-text query, highlighted where they occur
    // (terms as typed; wildcards allowed).
    QStringList highlightTerms;
    // Checked while an OED2 entry is built: when it turns true the build
    // stops early and returns an incomplete document, marked partial, whose
    // caller discards it (a speculative build giving way to a lookup).
    std::function<bool()> cancelled;
};

/*
 * A dictionary entry as paragraphs of formatted text, laid out with
 * QTextLayout front to back on the lookup thread: the first part (through
 * the target sense and a screen beyond) before the entry is shown, the rest
 * right after, so a long entry appears as fast as a short one.
 *
 * Paragraph text and formats never change after building, and layouts are
 * only ever attached in order, so the rest can be laid out on the lookup
 * thread while the interface shows the first part.
 *
 * Source ids, links and controls are kept in tables, not in character
 * formats: a format per id or link would make most text runs' formats unique,
 * which Qt's format interning handles poorly.
 */
struct EntryParagraph {
    QString text;
    QList<QTextLayout::FormatRange> formats;
    qreal topMargin = 0;
    qreal bottomMargin = 0;
    qreal indent = 0;
    // An illustration paragraph shows an image instead of text.
    QString imageCollection; // "thumb" or "pict"
    QString imagePath;
    QSize imageSize;
    QImage image; // decoded at imageSize on the lookup thread
    QString imageLink;
    // Tab stops of a table row, from the paragraph's left edge.
    QList<qreal> tabs;
    // Set when laid out:
    std::unique_ptr<QTextLayout> layout;
    qreal y = 0;      // top of the first line (or of the image)
    qreal height = 0; // of the lines (or of the image)
};

struct EntryDocument {
    struct Anchor {
        QString id;
        QString tag;
        int paragraph; // where the element's text starts
        int offset;    // in the paragraph's text
        int endParagraph = -1; // where it ends
        int endOffset = -1;
    };
    struct Link {
        int paragraph;
        int start;
        int end;
        QString href;
    };
    // An icon drawn in the explicitly measured slot at `offset`.
    struct Icon {
        int paragraph;
        int offset;
        QString name; // freedesktop icon name
    };
    struct Recording {
        QString variant; // UK or US
        QString path;    // sound collection
        QStringList ancestors; // source ids of the elements around it, outermost first
    };
    struct Supplement {
        QString key;
        QString label;
        int paragraph; // of its header
        bool expanded;
    };
    // Words of a full-text query in the text.
    struct Highlight {
        int paragraph;
        int start;
        int end;
    };

    QString entryId;
    QString title;
    QFont font;
    qreal width = 0;
    qreal margin = 0;
    std::vector<EntryParagraph> paragraphs;
    std::vector<Anchor> anchors; // in document order
    std::vector<Link> links;     // in document order
    std::vector<Icon> icons;
    std::vector<Recording> recordings; // in document order
    std::vector<Supplement> supplements;
    std::vector<Highlight> highlights; // in document order
    QHash<QString, int> unknownTags; // source tags outside the known set, by count
    // OED2: only the part from the target sense through about a screen
    // beyond was built; the full document replaces it once built.
    bool partial = false;
    int laidOut = 0;                 // paragraphs [0, laidOut) have layouts
    qint64 buildNs = 0;
    qint64 layoutNs = 0;             // of the part laid out before showing

    // Bottom of the last laid-out paragraph plus the document margin.
    qreal laidOutHeight() const;
    // Paragraph containing the element with this source id, or -1.
    int paragraphOf(const QString &id) const;
    // The element with this source id, or nullptr.
    const Anchor *anchor(const QString &id) const;
    // All text, one paragraph per line, for copying and accessibility.
    QString plainText() const;
};

// The recording autoplay plays for `variant` (UK or US) when the entry opens
// at `focus`: the first of that variant inside the focus element, or the
// first in the entry when there is no focus. Empty when there is none.
QString autoplayRecording(const EntryDocument &document, const QString &variant, const QString &focus);

// Lays out a short sample in every entry format, so the first real entry
// does not pay for loading fonts and filling glyph caches. Run once on the
// lookup thread at startup.
void warmTextLayout(const EntryStyle &style);

// Builds the entry at `path` (an fs virtual path) without laying it out.
// Throws CorpusError for missing or malformed entry XML, executable source
// tags and cyclic or too deep includes.
std::unique_ptr<EntryDocument> buildEntryDocument(const Corpus &corpus, const QString &path, const EntryStyle &style,
                                                  const EntryOptions &options = {});

// One result of a SMART or advanced search, as the expanded view shows it.
struct ResultItem {
    QString entryId;
    QString senseId;   // the record's guid
    QString sensePath; // its advanced-search page (as collection)
    QString label;     // the record's display text
};

// The expanded result view of the original (getSearchEntry): for each result
// its display text as a heading linked to the entry at that sense, then the
// sense's advanced-search page rendered as in entries. Results from
// `first` up to `first + limit` are built; when more remain, a final link
// (cald:action/more) asks for the next ones. `title` names the page.
std::unique_ptr<EntryDocument> buildResultsDocument(const Corpus &corpus, const std::vector<ResultItem> &results, const QString &title,
                                                    const EntryStyle &style, const EntryOptions &options = {}, size_t limit = 200);

// Lays out paragraphs from `document.laidOut` on until one ends below
// `untilY`, or all of them for a negative value. Returns how many it added.
int layoutParagraphs(EntryDocument &document, qreal untilY);
// Lays out through paragraph `paragraph` and then on until `extra` below it.
void layoutThrough(EntryDocument &document, int paragraph, qreal extra);

// Layouts of paragraphs [first, end), computed from text and formats only, for
// laying out the rest of a shown document on another thread. attachLayouts
// adds them in order on the document's thread.
struct ParagraphLayouts {
    int first = 0;
    std::vector<std::unique_ptr<QTextLayout>> layouts;
    std::vector<qreal> heights;
};
ParagraphLayouts layoutRange(const EntryDocument &document, int first, int end);
void attachLayouts(EntryDocument &document, ParagraphLayouts &&layouts);

}
