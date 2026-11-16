#include "htmldocument.h"

#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextTable>

#include <cstring>

#include "corpus.h"
#include "corpuserror.h"
#include "entrylinks.h"
#include "searchindex.h"

namespace cald {

namespace {

// The entry and element a source url names, or an empty link.
QString linkForSourceUrl(const SearchIndex &index, const QString &url)
{
    const QByteArray key = url.toUtf8();
    const auto urls = index.sourceUrls();
    const auto it = std::lower_bound(urls.begin(), urls.end(), QByteArrayView(key), [&](const index::SourceUrlRecord &r, QByteArrayView k) {
        const QByteArrayView v = index.bytes(r.url);
        const int c = std::memcmp(v.data(), k.data(), size_t(qMin(v.size(), k.size())));
        return c != 0 ? c < 0 : v.size() < k.size();
    });
    if (it == urls.end() || index.bytes(it->url) != QByteArrayView(key)) {
        return {};
    }
    const QString entry = index.string(index.entries()[it->entry].id);
    const QString anchor = index.string(index.anchors()[it->anchor].id);
    return entryLink(entry, anchor == entry ? QString() : anchor);
}

class Converter
{
public:
    Converter(const SearchIndex &index, const EntryStyle &style, EntryDocument &result)
        : m_index(index)
        , m_style(style)
        , m_result(result)
    {
    }

    void frame(QTextFrame *frame)
    {
        for (auto it = frame->begin(); !it.atEnd(); ++it) {
            if (QTextFrame *child = it.currentFrame()) {
                if (auto *table = qobject_cast<QTextTable *>(child)) {
                    this->table(table);
                } else {
                    this->frame(child);
                }
            } else {
                start();
                block(it.currentBlock());
            }
        }
    }

private:
    void start()
    {
        if (m_result.paragraphs.empty() || !m_result.paragraphs.back().text.trimmed().isEmpty()) {
            m_result.paragraphs.emplace_back();
        }
    }

    void table(QTextTable *table)
    {
        for (int row = 0; row < table->rows(); ++row) {
            start();
            for (int column = 0; column < table->columns(); ++column) {
                const QTextTableCell cell = table->cellAt(row, column);
                if (cell.row() != row || cell.column() != column) {
                    continue; // covered by a spanning cell
                }
                if (column > 0 && !m_result.paragraphs.back().text.isEmpty()) {
                    m_result.paragraphs.back().text += u'\t';
                }
                for (auto it = cell.begin(); !it.atEnd(); ++it) {
                    if (QTextFrame *child = it.currentFrame()) {
                        if (auto *inner = qobject_cast<QTextTable *>(child)) {
                            this->table(inner); // nested tables continue as rows
                        }
                    } else {
                        block(it.currentBlock());
                    }
                }
            }
        }
    }

    void block(const QTextBlock &block)
    {
        EntryParagraph &p = m_result.paragraphs.back();
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            const QString text = fragment.text().replace(QChar::Nbsp, u' ');
            if (text.isEmpty()) {
                continue;
            }
            QTextCharFormat format;
            format.setFont(m_style.font);
            format.setForeground(m_style.text);
            const QTextCharFormat source = fragment.charFormat();
            if (source.fontWeight() >= QFont::DemiBold) {
                format.setFontWeight(QFont::Bold);
            }
            format.setFontItalic(source.fontItalic());
            const int start = int(p.text.size());
            p.text += text;
            QString href;
            if (source.isAnchor() && source.anchorHref().startsWith(u"source-url:")) {
                href = linkForSourceUrl(m_index, source.anchorHref().mid(11));
            }
            if (!href.isEmpty()) {
                format.setForeground(m_style.link);
                m_result.links.push_back({int(m_result.paragraphs.size()) - 1, start, int(p.text.size()), href});
            }
            p.formats.append({start, int(text.size()), format});
        }
    }

    const SearchIndex &m_index;
    const EntryStyle &m_style;
    EntryDocument &m_result;
};

}

std::unique_ptr<EntryDocument> buildHtmlDocument(const Corpus &corpus, const SearchIndex &index, const QString &collection, const QString &path,
                                                 const EntryStyle &style)
{
    if (collection != u"extra/wordbuild" && collection != u"extra/vending") {
        throw CorpusError(QStringLiteral("Not a supplement collection: %1").arg(collection));
    }
    QString html = QString::fromUtf8(corpus.read(collection, path));
    // Theme colors, not the page's; source urls as links the converter knows.
    static const QRegularExpression inlineStyle(QStringLiteral(R"(\sstyle\s*=\s*"[^"]*")"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression stylesheet(QStringLiteral(R"(<link[^>]*>)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression sourceUrl(QStringLiteral(R"(<a\s+url\s*=\s*['"](\d+)['"]\s*>)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression title(QStringLiteral(R"(<title>(.*?)</title>)"), QRegularExpression::CaseInsensitiveOption);
    html.remove(inlineStyle).remove(stylesheet).replace(sourceUrl, QStringLiteral(R"(<a href="source-url:\1">)"));

    auto result = std::make_unique<EntryDocument>();
    result->entryId = collection + u'/' + path;
    result->title = title.match(html).captured(1).trimmed();
    result->font = style.font;
    result->width = style.width;
    result->margin = (style.font.pointSizeF() > 0 ? style.font.pointSizeF() : 10) * 2;

    QTextDocument document;
    document.setDefaultFont(style.font);
    document.setDefaultStyleSheet(QStringLiteral(".part, .head { font-weight: bold; }"));
    document.setHtml(html);
    Converter(index, style, *result).frame(document.rootFrame());
    while (!result->paragraphs.empty() && result->paragraphs.back().text.trimmed().isEmpty()) {
        result->paragraphs.pop_back();
    }
    // The page title as the first paragraph.
    EntryParagraph heading;
    heading.text = result->title;
    QTextCharFormat bold;
    bold.setFont(style.font);
    bold.setFontWeight(QFont::Bold);
    bold.setForeground(style.text);
    heading.formats.append({0, int(heading.text.size()), bold});
    heading.bottomMargin = result->margin / 2;
    result->paragraphs.insert(result->paragraphs.begin(), std::move(heading));
    for (EntryDocument::Link &link : result->links) {
        ++link.paragraph;
    }
    return result;
}

}
