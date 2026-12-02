#include "entryview.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTextBoundaryFinder>
#include <QFontMetricsF>
#include <QIcon>
#include <QTimer>
#include <QSGImageNode>
#include <QSGRectangleNode>
#include <QSGTextNode>
#include <QTextLayout>

#include <algorithm>
#include <map>

#include "entryaccessible.h"

namespace {

constexpr int ParagraphBatch = 8;
class EntrySceneNode : public QSGNode
{
public:
    std::map<int, QSGNode *> batches;
};

// Theme icons rasterized for the scene graph, by name and pixel size. Used
// on the interface thread only (QIcon is for that thread).
QHash<QString, QImage> &iconCache()
{
    static QHash<QString, QImage> cache;
    return cache;
}

QString iconKey(const QString &name, int size, qreal ratio)
{
    return name + u'@' + QString::number(qRound(size * ratio));
}

int iconSize(const QFont &font)
{
    return qRound(QFontMetricsF(font).height() * 0.9);
}

void loadIcon(const QString &name, int size, qreal ratio)
{
    const QString key = iconKey(name, size, ratio);
    if (!iconCache().contains(key)) {
        QImage image = QIcon::fromTheme(name).pixmap(QSize(size, size), ratio).toImage();
        image.setDevicePixelRatio(ratio);
        iconCache().insert(key, image);
    }
}

// Every icon name the entry builder uses.
const QStringList &entryIconNames()
{
    static const QStringList names{QStringLiteral("audio-volume-high"), QStringLiteral("audio-input-microphone"), QStringLiteral("document-edit"),
                                   QStringLiteral("format-list-unordered"), QStringLiteral("go-next"), QStringLiteral("go-down")};
    return names;
}

void preloadNext(QStringList names, int size, qreal ratio)
{
    if (names.isEmpty()) {
        return;
    }
    loadIcon(names.takeFirst(), size, ratio);
    QTimer::singleShot(0, qApp, [names, size, ratio] { preloadNext(names, size, ratio); });
}

}

void EntryView::preloadIcons(const QFont &font, qreal devicePixelRatio)
{
    preloadNext(entryIconNames(), iconSize(font), devicePixelRatio);
}

EntryView::EntryView(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setFlag(ItemAcceptsInputMethod, false);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    installEntryAccessibility();
}

EntryView::~EntryView() = default;

void EntryView::setViewportTop(qreal top)
{
    if (!qFuzzyCompare(m_viewportTop, top)) {
        m_viewportTop = top;
        Q_EMIT viewportChanged();
        update();
    }
}

void EntryView::setViewportHeight(qreal height)
{
    if (!qFuzzyCompare(m_viewportHeight, height)) {
        m_viewportHeight = height;
        Q_EMIT viewportChanged();
        update();
    }
}

void EntryView::setTextColor(const QColor &color)
{
    if (m_textColor != color) {
        m_textColor = color;
        m_documentDirty = true;
        Q_EMIT textColorChanged();
        update();
    }
}

QString EntryView::entryId() const
{
    return m_document ? m_document->entryId : QString();
}

void EntryView::setDocument(std::shared_ptr<cald::EntryDocument> document)
{
    m_document = std::move(document);
    // Control icons from the desktop theme at the text's size. Icons not yet
    // rasterized are loaded after this entry is shown, one per event-loop
    // turn, and drawn as they arrive.
    m_pendingIcons.clear();
    if (m_document) {
        m_iconSize = iconSize(m_document->font);
        m_iconRatio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
        for (const auto &icon : m_document->icons) {
            if (!iconCache().contains(iconKey(icon.name, m_iconSize, m_iconRatio)) && !m_pendingIcons.contains(icon.name)) {
                m_pendingIcons.append(icon.name);
            }
        }
        if (!m_pendingIcons.isEmpty()) {
            QTimer::singleShot(0, this, &EntryView::loadPendingIcon);
        }
    }
    m_selectionStart = m_selectionEnd = Position();
    m_focusedLink = -1;
    Q_EMIT selectionChanged();
    if (QAccessible::isActive()) {
        QAccessibleEvent reorder(this, QAccessible::ObjectReorder);
        QAccessible::updateAccessibility(&reorder);
        QAccessibleEvent name(this, QAccessible::NameChanged);
        QAccessible::updateAccessibility(&name);
    }
    m_documentDirty = true;
    setImplicitHeight(m_document ? m_document->laidOutHeight() : 0);
    setImplicitWidth(m_document ? m_document->width : 0);
    Q_EMIT documentChanged();
    update();
}

void EntryView::setHighlights(const QString &focusId, const QString &contextId)
{
    m_focusId = focusId;
    m_contextId = contextId;
    m_documentDirty = true;
    Q_EMIT highlightChanged();
    update();
}

void EntryView::setContextColor(const QColor &color)
{
    if (m_contextColor != color) {
        m_contextColor = color;
        m_documentDirty = true;
        Q_EMIT highlightChanged();
        update();
    }
}

void EntryView::setFocusColor(const QColor &color)
{
    if (m_focusColor != color) {
        m_focusColor = color;
        m_documentDirty = true;
        Q_EMIT highlightChanged();
        update();
    }
}

QRectF EntryView::elementRect(const QString &id) const
{
    if (!m_document || id.isEmpty()) {
        return {};
    }
    const cald::EntryDocument::Anchor *anchor = m_document->anchor(id);
    if (!anchor || anchor->paragraph < 0 || anchor->paragraph >= m_document->laidOut
        || anchor->endParagraph < anchor->paragraph || anchor->endParagraph >= m_document->laidOut) {
        return {};
    }
    const auto &paragraphs = m_document->paragraphs;
    const cald::EntryParagraph &first = paragraphs[size_t(anchor->paragraph)];
    if (anchor->paragraph == anchor->endParagraph && anchor->offset == anchor->endOffset && first.imagePath.isEmpty()) {
        return {}; // an empty source element has no visible area to highlight
    }
    // An element ending at the start of a paragraph does not cover it.
    int last = anchor->endParagraph;
    if (last > anchor->paragraph && anchor->endOffset == 0) {
        --last;
    }
    const cald::EntryParagraph &end = paragraphs[size_t(last)];
    qreal top = first.y;
    if (first.layout && anchor->offset > 0) {
        const QTextLine line = first.layout->lineForTextPosition(anchor->offset);
        if (line.isValid()) {
            top = first.y + line.y();
        }
    }
    const qreal margin = m_document->margin;
    return QRectF(margin / 2, top, m_document->width - margin, end.y + end.height - top);
}

void EntryView::documentGrew()
{
    setImplicitHeight(m_document ? m_document->laidOutHeight() : 0);
    m_documentDirty = true;
    update();
}

QSGNode *EntryView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    if (!m_document) {
        delete old;
        m_renderedEntryId.clear();
        m_renderedBlocks = 0;
        return nullptr;
    }
    const auto &paragraphs = m_document->paragraphs;
    const int laidOut = m_document->laidOut;
    const qreal margin = qMax<qreal>(m_viewportHeight, 200);
    const qreal from = m_viewportTop - margin;
    const qreal to = m_viewportTop + m_viewportHeight + margin;
    // Paragraphs are laid out top to bottom, so their y values are sorted.
    auto byY = [](const cald::EntryParagraph &p, qreal y) { return p.y + p.height < y; };
    const int first = int(std::lower_bound(paragraphs.begin(), paragraphs.begin() + laidOut, from, byY) - paragraphs.begin()) / ParagraphBatch * ParagraphBatch;
    int last = first;
    while (last < laidOut && paragraphs[size_t(last)].y < to) {
        ++last;
    }
    --last;
    if (last >= first) last = qMin(laidOut - 1, (last / ParagraphBatch + 1) * ParagraphBatch - 1);
    if (old && !m_documentDirty && first == m_firstBlock && last == m_lastBlock) {
        return old;
    }
    auto *root = static_cast<EntrySceneNode *>(old);
    if (m_documentDirty) { delete root; root = nullptr; }
    const bool fresh = !root;
    if (!root) root = new EntrySceneNode;
    if (fresh) {
        const qreal pad = 6;
        if (const QRectF context = elementRect(m_contextId); !context.isNull()) {
            QSGRectangleNode *box = window()->createRectangleNode();
            box->setRect(context.adjusted(-pad, 0, pad, 0));
            box->setColor(m_contextColor);
            root->appendChildNode(box);
        }
        if (const QRectF focus = elementRect(m_focusId); !focus.isNull()) {
            const QRectF r = focus.adjusted(-pad - 3, 0, pad + 3, 0);
            for (const QRectF &edge : {QRectF(r.left(), r.top(), r.width(), 2), QRectF(r.left(), r.bottom() - 2, r.width(), 2),
                                       QRectF(r.left(), r.top(), 2, r.height()), QRectF(r.right() - 2, r.top(), 2, r.height())}) {
                QSGRectangleNode *line = window()->createRectangleNode();
                line->setRect(edge);
                line->setColor(m_focusColor);
                root->appendChildNode(line);
            }
        }
    }
    // Keep paragraph batches which still intersect the viewport buffer.
    // Scrolling only shapes/uploads newly exposed batches, retaining the
    // text, illustration and icon nodes of the rest of the viewport.
    for (auto it = root->batches.begin(); it != root->batches.end();) {
        if (it->first < first || it->first > last) {
            root->removeChildNode(it->second);
            delete it->second;
            it = root->batches.erase(it);
        } else ++it;
    }
    for (int batchFirst = first; batchFirst <= last; batchFirst += ParagraphBatch) {
        if (root->batches.contains(batchFirst)) continue;
        const int batchLast = qMin(last, batchFirst + ParagraphBatch - 1);
        m_paragraphBuilds.fetch_add(quint64(batchLast - batchFirst + 1), std::memory_order_relaxed);
        auto *batch = new QSGNode;
        root->appendChildNode(batch);
        root->batches[batchFirst] = batch;
        // Words of a full-text query, behind the text.
        const auto &highlights = m_document->highlights;
        auto highlight = std::lower_bound(highlights.begin(), highlights.end(), batchFirst,
            [](const cald::EntryDocument::Highlight &h, int paragraph) { return h.paragraph < paragraph; });
        for (; highlight != highlights.end() && highlight->paragraph <= batchLast; ++highlight) {
            const QTextLayout *layout = paragraphs[size_t(highlight->paragraph)].layout.get();
            const QTextLine line = layout ? layout->lineForTextPosition(highlight->start) : QTextLine();
            if (!line.isValid()) {
                continue;
            }
            const qreal x1 = line.cursorToX(highlight->start);
            const qreal x2 = line.cursorToX(qMin(highlight->end, line.textStart() + line.textLength()));
            QSGRectangleNode *mark = window()->createRectangleNode();
            mark->setRect(QRectF(layout->position().x() + x1 - 1, layout->position().y() + line.y(), x2 - x1 + 2, line.height()));
            mark->setColor(m_focusColor.isValid() ? QColor(m_focusColor.red(), m_focusColor.green(), m_focusColor.blue(), 70) : QColor(255, 200, 0, 90));
            batch->appendChildNode(mark);
        }
        QSGTextNode *node = window()->createTextNode();
        node->setColor(m_textColor);
        batch->appendChildNode(node);
        node->setSelectionColor(m_selectionColor);
        node->setSelectionTextColor(m_selectedTextColor);
        const Position selectedFrom = std::min(m_selectionStart, m_selectionEnd);
        const Position selectedTo = std::max(m_selectionStart, m_selectionEnd);
        for (int i = batchFirst; i <= batchLast; ++i) {
            // addTextLayout places lines relative to the given point and does not
            // add the layout's own position (where the paragraph belongs).
            QTextLayout *layout = paragraphs[size_t(i)].layout.get();
            if (!layout) { // image paragraphs have none
                continue;
            }
            int selectionStart = -1;
            int selectionCount = 0;
            if (hasSelection() && i >= selectedFrom.paragraph && i <= selectedTo.paragraph) {
                selectionStart = i == selectedFrom.paragraph ? selectedFrom.offset : 0;
                const int end = i == selectedTo.paragraph ? selectedTo.offset : int(paragraphs[size_t(i)].text.size());
                selectionCount = end - selectionStart;
            }
            // A selection range is passed only when there is one: an empty
            // range still highlights the first character.
            if (selectionCount > 0) {
                node->addTextLayout(layout->position(), layout, selectionStart, selectionCount);
            } else {
                node->addTextLayout(layout->position(), layout);
            }
        }
        // Illustrations and control icons, over the text node's paragraphs.
        for (int i = batchFirst; i <= batchLast; ++i) {
            const cald::EntryParagraph &p = paragraphs[size_t(i)];
            if (!p.image.isNull()) {
                QSGImageNode *image = window()->createImageNode();
                image->setTexture(window()->createTextureFromImage(p.image));
                image->setOwnsTexture(true);
                image->setRect(QRectF(QPointF(m_document->margin + p.indent, p.y), QSizeF(p.imageSize)));
                image->setFiltering(QSGTexture::Linear);
                batch->appendChildNode(image);
            }
        }
        const auto &icons = m_document->icons;
        auto iconAt = std::lower_bound(icons.begin(), icons.end(), batchFirst,
            [](const cald::EntryDocument::Icon &icon, int paragraph) { return icon.paragraph < paragraph; });
        for (; iconAt != icons.end() && iconAt->paragraph <= batchLast; ++iconAt) {
            const cald::EntryDocument::Icon &icon = *iconAt;
            const QTextLayout *layout = paragraphs[size_t(icon.paragraph)].layout.get();
            const QImage glyph = iconCache().value(iconKey(icon.name, m_iconSize, m_iconRatio));
            if (!layout || glyph.isNull()) {
                continue;
            }
            const QTextLine line = layout->lineForTextPosition(icon.offset);
            if (!line.isValid()) {
                continue;
            }
            const qreal size = glyph.width() / glyph.devicePixelRatio();
            QSGImageNode *image = window()->createImageNode();
            image->setTexture(window()->createTextureFromImage(glyph));
            image->setOwnsTexture(true);
            image->setRect(QRectF(layout->position() + QPointF(line.cursorToX(icon.offset), line.y() + (line.height() - size) / 2), QSizeF(size, size)));
            image->setFiltering(QSGTexture::Linear);
            batch->appendChildNode(image);
        }
    }
    if (fresh && m_focusedLink >= 0 && hasActiveFocus()) {
        const QRectF r = linkRect(m_focusedLink).adjusted(-3, -2, 3, 2);
        for (const QRectF &edge : {QRectF(r.left(), r.top(), r.width(), 2), QRectF(r.left(), r.bottom() - 2, r.width(), 2),
                                   QRectF(r.left(), r.top(), 2, r.height()), QRectF(r.right() - 2, r.top(), 2, r.height())}) {
            QSGRectangleNode *line = window()->createRectangleNode();
            line->setRect(edge);
            line->setColor(m_focusColor);
            root->appendChildNode(line);
        }
    }
    m_firstBlock = first;
    m_lastBlock = last;
    m_documentDirty = false;
    m_renderedEntryId = m_document->entryId;
    m_renderedBlocks = last - first + 1;
    return root;
}

EntryView::Position EntryView::positionAt(QPointF point) const
{
    if (!m_document || m_document->laidOut == 0) {
        return {};
    }
    const auto &paragraphs = m_document->paragraphs;
    const int laidOut = m_document->laidOut;
    // The paragraph whose lines contain y, or the nearest one above it.
    int index = int(std::upper_bound(paragraphs.begin(), paragraphs.begin() + laidOut, point.y(),
                                     [](qreal y, const cald::EntryParagraph &p) { return y < p.y; })
                    - paragraphs.begin())
        - 1;
    index = qBound(0, index, laidOut - 1);
    while (index > 0 && !paragraphs[size_t(index)].layout) {
        --index;
    }
    const cald::EntryParagraph &paragraph = paragraphs[size_t(index)];
    if (!paragraph.layout) {
        return {};
    }
    const QPointF local = point - paragraph.layout->position();
    for (int i = 0; i < paragraph.layout->lineCount(); ++i) {
        const QTextLine line = paragraph.layout->lineAt(i);
        if (local.y() < line.y() + line.height() || i == paragraph.layout->lineCount() - 1) {
            return {index, line.xToCursor(local.x())};
        }
    }
    return {index, 0};
}

int EntryView::linkAt(QPointF point) const
{
    if (!m_document) {
        return -1;
    }
    const Position at = positionAt(point);
    if (!at.isValid()) {
        return -1;
    }
    const cald::EntryParagraph &paragraph = m_document->paragraphs[size_t(at.paragraph)];
    // Only a point on the text of the link, not to its right on the same line.
    const QTextLine line = paragraph.layout->lineForTextPosition(at.offset);
    const qreal right = line.isValid() ? paragraph.layout->position().x() + line.naturalTextWidth() : 0;
    if (point.x() > right) {
        return -1;
    }
    const auto &links = m_document->links;
    for (size_t i = 0; i < links.size(); ++i) {
        if (links[i].paragraph == at.paragraph && at.offset >= links[i].start && at.offset < links[i].end) {
            return int(i);
        }
    }
    return -1;
}

QRectF EntryView::linkRect(int link) const
{
    if (!m_document || link < 0 || link >= int(m_document->links.size())) {
        return {};
    }
    const auto &l = m_document->links[size_t(link)];
    if (l.paragraph >= m_document->laidOut) {
        return {};
    }
    const QTextLayout *layout = m_document->paragraphs[size_t(l.paragraph)].layout.get();
    if (!layout) {
        return {};
    }
    const QTextLine line = layout->lineForTextPosition(l.start);
    if (!line.isValid()) {
        return {};
    }
    const qreal x1 = line.cursorToX(l.start);
    const int lineEnd = line.textStart() + line.textLength();
    const qreal x2 = line.cursorToX(qMin(l.end, lineEnd));
    return QRectF(layout->position().x() + x1, layout->position().y() + line.y(), x2 - x1, line.height());
}

QString EntryView::selectedText() const
{
    if (!hasSelection()) {
        return {};
    }
    const Position from = std::min(m_selectionStart, m_selectionEnd);
    const Position to = std::max(m_selectionStart, m_selectionEnd);
    QStringList parts;
    for (int i = from.paragraph; i <= to.paragraph; ++i) {
        const QString &text = m_document->paragraphs[size_t(i)].text;
        const int start = i == from.paragraph ? from.offset : 0;
        const int end = i == to.paragraph ? to.offset : int(text.size());
        parts.append(text.mid(start, end - start).remove(QChar(cald::EntryIconSlot)).remove(QChar(cald::EntryIconGap)).trimmed());
    }
    parts.removeAll(QString());
    return parts.join(u'\n');
}

void EntryView::copySelection() const
{
    if (hasSelection()) {
        QGuiApplication::clipboard()->setText(selectedText());
    }
}

void EntryView::select(Position from, Position to)
{
    m_selectionStart = from;
    m_selectionEnd = to;
    m_documentDirty = true;
    Q_EMIT selectionChanged();
    update();
}

void EntryView::selectAll()
{
    if (m_document && m_document->laidOut > 0) {
        const int last = m_document->laidOut - 1;
        select({0, 0}, {last, int(m_document->paragraphs[size_t(last)].text.size())});
    }
}

void EntryView::clearSelection()
{
    if (m_selectionStart.isValid()) {
        select({}, {});
    }
}

QString EntryView::wordAt(QPointF point) const
{
    const Position at = positionAt(point);
    if (!at.isValid()) {
        return {};
    }
    const QString &text = m_document->paragraphs[size_t(at.paragraph)].text;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Word, text);
    finder.setPosition(qBound(0, at.offset, int(text.size())));
    // Within a word: from its start boundary to its end boundary.
    if (!finder.isAtBoundary() || (finder.boundaryReasons() & QTextBoundaryFinder::StartOfItem) == 0) {
        finder.toPreviousBoundary();
    }
    const qsizetype start = finder.position();
    finder.toNextBoundary();
    const QString word = text.mid(start, finder.position() - start).trimmed();
    return word.size() <= 256 && !word.isEmpty() && word.at(0).isLetterOrNumber() ? word : QString();
}

bool EntryView::focusNextLink(bool forward)
{
    if (!m_document) {
        return false;
    }
    const int count = int(m_document->links.size());
    int next = m_focusedLink < 0 ? (forward ? 0 : count - 1) : m_focusedLink + (forward ? 1 : -1);
    // Only links that are laid out can be shown.
    while (next >= 0 && next < count && m_document->links[size_t(next)].paragraph >= m_document->laidOut) {
        next += forward ? 1 : -1;
    }
    if (next < 0 || next >= count) {
        m_focusedLink = -1;
        m_documentDirty = true;
        update();
        return false;
    }
    focusLink(next);
    return true;
}

void EntryView::focusLink(int link)
{
    if (!m_document || link < 0 || link >= int(m_document->links.size())) {
        return;
    }
    m_focusedLink = link;
    m_documentDirty = true;
    update();
    Q_EMIT ensureVisible(linkRect(link));
    if (QAccessible::isActive()) {
        // Children are the laid-out links, in order, so the index matches.
        QAccessibleEvent focus(this, QAccessible::Focus);
        focus.setChild(link);
        QAccessible::updateAccessibility(&focus);
    }
}

void EntryView::activateLink(int link)
{
    if (m_document && link >= 0 && link < int(m_document->links.size())) {
        Q_EMIT linkActivated(m_document->links[size_t(link)].href);
    }
}

void EntryView::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::RightButton) {
        Q_EMIT contextMenuRequested(event->position());
        event->accept();
        return;
    }
    m_pressLink = linkAt(event->position());
    m_pressPosition = positionAt(event->position());
    m_dragging = false;
    if (event->modifiers() & Qt::ShiftModifier && m_selectionStart.isValid()) {
        select(m_selectionStart, m_pressPosition);
    } else {
        clearSelection();
    }
    event->accept();
}

void EntryView::mouseMoveEvent(QMouseEvent *event)
{
    const Position at = positionAt(event->position());
    if (at.isValid() && m_pressPosition.isValid() && (m_dragging || at != m_pressPosition)) {
        m_dragging = true;
        m_pressLink = -1;
        select(m_pressPosition, at);
    }
    event->accept();
}

void EntryView::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_dragging && m_pressLink >= 0 && m_pressLink == linkAt(event->position())) {
        Q_EMIT linkActivated(m_document->links[size_t(m_pressLink)].href);
    }
    m_pressLink = -1;
    m_dragging = false;
    event->accept();
}

void EntryView::mouseDoubleClickEvent(QMouseEvent *event)
{
    // The release following a double-click belongs to the word lookup, not
    // to the link recorded by its press.
    m_pressLink = -1;
    m_dragging = false;
    // As in the original: a double-clicked word is looked up.
    const QString word = wordAt(event->position());
    if (!word.isEmpty()) {
        Q_EMIT lookupRequested(word);
    }
    event->accept();
}

void EntryView::hoverMoveEvent(QHoverEvent *event)
{
    setCursor(linkAt(event->position()) >= 0 ? Qt::PointingHandCursor : Qt::IBeamCursor);
}

void EntryView::keyPressEvent(QKeyEvent *event)
{
    if (event == QKeySequence::Copy) {
        copySelection();
        event->accept();
        return;
    }
    if (event == QKeySequence::SelectAll) {
        selectAll();
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) && m_focusedLink >= 0) {
        Q_EMIT linkActivated(m_document->links[size_t(m_focusedLink)].href);
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Menu) {
        Q_EMIT contextMenuRequested(m_focusedLink >= 0 ? linkRect(m_focusedLink).center() : QPointF(width() / 2, m_viewportTop + 20));
        event->accept();
        return;
    }
    // Tab moves between links; past the last (or before the first) link it
    // is ignored, so focus moves on to the next control. F6 is never taken.
    if ((event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab) && !(event->modifiers() & Qt::ControlModifier)) {
        const bool forward = event->key() == Qt::Key_Tab && !(event->modifiers() & Qt::ShiftModifier);
        if (focusNextLink(forward)) {
            event->accept();
            return;
        }
    }
    event->ignore();
}

void EntryView::focusInEvent(QFocusEvent *event)
{
    // Entering backwards starts at the last link.
    if (event->reason() == Qt::BacktabFocusReason) {
        m_focusedLink = -1;
        focusNextLink(false);
    } else if (event->reason() == Qt::TabFocusReason) {
        m_focusedLink = -1;
        focusNextLink(true);
    }
    m_documentDirty = true;
    update();
    QQuickItem::focusInEvent(event);
}

void EntryView::focusOutEvent(QFocusEvent *event)
{
    m_documentDirty = true;
    update();
    QQuickItem::focusOutEvent(event);
}

void EntryView::loadPendingIcon()
{
    if (m_pendingIcons.isEmpty()) {
        return;
    }
    loadIcon(m_pendingIcons.takeFirst(), m_iconSize, m_iconRatio);
    m_documentDirty = true;
    update();
    if (!m_pendingIcons.isEmpty()) {
        QTimer::singleShot(0, this, &EntryView::loadPendingIcon);
    }
}
