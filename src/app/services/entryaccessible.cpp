#include "entryaccessible.h"

#include <QAccessible>
#include <QAccessibleObject>
#include <QQuickWindow>
#include <QTextBoundaryFinder>

#include <mutex>

#include "entryview.h"

namespace {

// The entry's text as screen readers see it: paragraphs joined by newlines,
// icon slots as spaces. Offsets map to (paragraph, offset) through `starts`.
struct Text {
    QString text;
    std::vector<int> starts;
};

Text documentText(const cald::EntryDocument *document)
{
    Text result;
    if (!document) {
        return result;
    }
    for (int i = 0; i < document->laidOut; ++i) {
        if (!result.text.isEmpty()) {
            result.text += u'\n';
        }
        result.starts.push_back(int(result.text.size()));
        result.text += QString(document->paragraphs[size_t(i)].text).replace(QChar(cald::EntryIconSlot), u' ').replace(QChar(cald::EntryIconGap), u' ');
    }
    return result;
}

class LinkAccessible : public QAccessibleInterface, public QAccessibleHyperlinkInterface, public QAccessibleActionInterface
{
public:
    LinkAccessible(EntryView *view, int link)
        : m_view(view)
        , m_link(link)
    {
    }

    bool isValid() const override
    {
        return m_view && m_view->document() && m_link < int(m_view->document()->links.size());
    }
    QObject *object() const override
    {
        return nullptr;
    }
    QWindow *window() const override
    {
        return m_view ? m_view->window() : nullptr;
    }
    QAccessibleInterface *parent() const override
    {
        return QAccessible::queryAccessibleInterface(m_view);
    }
    QAccessibleInterface *child(int) const override
    {
        return nullptr;
    }
    int childCount() const override
    {
        return 0;
    }
    int indexOfChild(const QAccessibleInterface *) const override
    {
        return -1;
    }
    QAccessibleInterface *childAt(int, int) const override
    {
        return nullptr;
    }
    QString text(QAccessible::Text t) const override
    {
        if (!isValid() || (t != QAccessible::Name && t != QAccessible::Value)) {
            return {};
        }
        const auto &link = m_view->document()->links[size_t(m_link)];
        return m_view->document()->paragraphs[size_t(link.paragraph)].text.mid(link.start, link.end - link.start).remove(QChar(cald::EntryIconSlot)).remove(QChar(cald::EntryIconGap)).trimmed();
    }
    void setText(QAccessible::Text, const QString &) override
    {
    }
    QRect rect() const override
    {
        if (!isValid()) {
            return {};
        }
        const QRectF r = m_view->linkRect(m_link);
        return QRectF(m_view->mapToGlobal(r.topLeft()), r.size()).toRect();
    }
    QAccessible::Role role() const override
    {
        return QAccessible::Link;
    }
    QAccessible::State state() const override
    {
        QAccessible::State s;
        s.focusable = true;
        s.linked = true;
        s.focused = m_view && m_view->hasActiveFocus() && m_view->focusedLink() == m_link;
        return s;
    }
    void *interface_cast(QAccessible::InterfaceType type) override
    {
        if (type == QAccessible::HyperlinkInterface) {
            return static_cast<QAccessibleHyperlinkInterface *>(this);
        }
        if (type == QAccessible::ActionInterface) {
            return static_cast<QAccessibleActionInterface *>(this);
        }
        return nullptr;
    }
    // Hyperlink
    QString anchor() const override
    {
        return text(QAccessible::Name);
    }
    QString anchorTarget() const override
    {
        return isValid() ? m_view->document()->links[size_t(m_link)].href : QString();
    }
    int startIndex() const override
    {
        if (!isValid()) {
            return -1;
        }
        const auto &link = m_view->document()->links[size_t(m_link)];
        const Text t = documentText(m_view->document());
        return link.paragraph < int(t.starts.size()) ? t.starts[size_t(link.paragraph)] + link.start : -1;
    }
    int endIndex() const override
    {
        const int start = startIndex();
        if (start < 0) {
            return -1;
        }
        const auto &link = m_view->document()->links[size_t(m_link)];
        return start + link.end - link.start;
    }
    // Action
    QStringList actionNames() const override
    {
        return {pressAction(), setFocusAction()};
    }
    void doAction(const QString &name) override
    {
        if (!isValid()) {
            return;
        }
        if (name == pressAction()) {
            m_view->activateLink(m_link);
        } else if (name == setFocusAction()) {
            m_view->forceActiveFocus(Qt::OtherFocusReason);
            m_view->focusLink(m_link);
        }
    }
    QStringList keyBindingsForAction(const QString &name) const override
    {
        return name == pressAction() ? QStringList{QStringLiteral("Return")} : QStringList();
    }

private:
    QPointer<EntryView> m_view;
    int m_link;
};

class EntryAccessible : public QAccessibleObject, public QAccessibleTextInterface
{
public:
    explicit EntryAccessible(EntryView *view)
        : QAccessibleObject(view)
    {
    }

    EntryView *view() const
    {
        return static_cast<EntryView *>(object());
    }
    QWindow *window() const override
    {
        return view()->window();
    }
    QAccessibleInterface *parent() const override
    {
        QQuickItem *parent = view()->parentItem();
        return parent ? QAccessible::queryAccessibleInterface(parent) : nullptr;
    }
    int childCount() const override
    {
        const cald::EntryDocument *document = view()->document();
        if (!document) {
            return 0;
        }
        // Links that are laid out.
        int count = 0;
        for (const auto &link : document->links) {
            count += link.paragraph < document->laidOut;
        }
        return count;
    }
    QAccessibleInterface *child(int index) const override
    {
        if (index < 0 || index >= childCount()) {
            return nullptr;
        }
        return linkInterface(index);
    }
    int indexOfChild(const QAccessibleInterface *child) const override
    {
        for (int i = 0; i < childCount(); ++i) {
            if (linkInterface(i) == child) {
                return i;
            }
        }
        return -1;
    }
    QAccessibleInterface *childAt(int x, int y) const override
    {
        const int link = view()->linkAt(view()->mapFromGlobal(QPointF(x, y)));
        return link >= 0 ? linkInterface(link) : nullptr;
    }
    QString text(QAccessible::Text t) const override
    {
        const cald::EntryDocument *document = view()->document();
        if (t == QAccessible::Name) {
            // Named even before an entry opens, as screen readers list it.
            return document && !document->title.isEmpty() ? document->title : QStringLiteral("Dictionary entry");
        }
        if (t == QAccessible::Description) {
            return QStringLiteral("Dictionary entry");
        }
        return {};
    }
    QRect rect() const override
    {
        const QPointF topLeft = view()->mapToGlobal(QPointF(0, view()->viewportTop()));
        return QRectF(topLeft, QSizeF(view()->width(), view()->viewportHeight())).toRect();
    }
    QAccessible::Role role() const override
    {
        return QAccessible::Document;
    }
    QAccessible::State state() const override
    {
        QAccessible::State s;
        s.focusable = true;
        s.focused = view()->hasActiveFocus();
        s.readOnly = true;
        s.selectableText = true;
        s.multiLine = true;
        return s;
    }
    void *interface_cast(QAccessible::InterfaceType type) override
    {
        return type == QAccessible::TextInterface ? static_cast<QAccessibleTextInterface *>(this) : nullptr;
    }

    // Text
    void selection(int index, int *start, int *end) const override
    {
        *start = *end = 0;
        if (index != 0 || !view()->hasSelection()) {
            return;
        }
        const Text t = documentText(view()->document());
        const EntryView::Position from = std::min(view()->selectionStart(), view()->selectionEnd());
        const EntryView::Position to = std::max(view()->selectionStart(), view()->selectionEnd());
        *start = global(t, from);
        *end = global(t, to);
    }
    int selectionCount() const override
    {
        return view()->hasSelection() ? 1 : 0;
    }
    void addSelection(int start, int end) override
    {
        setSelection(0, start, end);
    }
    void removeSelection(int) override
    {
        view()->clearSelection();
    }
    void setSelection(int, int start, int end) override
    {
        const Text t = documentText(view()->document());
        view()->select(local(t, start), local(t, end));
    }
    int cursorPosition() const override
    {
        return 0;
    }
    void setCursorPosition(int) override
    {
    }
    QString text(int start, int end) const override
    {
        return documentText(view()->document()).text.mid(start, end - start);
    }
    int characterCount() const override
    {
        return int(documentText(view()->document()).text.size());
    }
    QRect characterRect(int offset) const override
    {
        const Text t = documentText(view()->document());
        const EntryView::Position at = local(t, offset);
        if (!at.isValid()) {
            return {};
        }
        const QTextLayout *layout = view()->document()->paragraphs[size_t(at.paragraph)].layout.get();
        if (!layout) {
            return {};
        }
        const QTextLine line = layout->lineForTextPosition(at.offset);
        if (!line.isValid()) {
            return {};
        }
        const qreal x = line.cursorToX(at.offset);
        const QPointF topLeft = view()->mapToGlobal(layout->position() + QPointF(x, line.y()));
        return QRectF(topLeft, QSizeF(qMax<qreal>(1, line.cursorToX(at.offset + 1) - x), line.height())).toRect();
    }
    int offsetAtPoint(const QPoint &point) const override
    {
        const EntryView::Position at = view()->positionAt(view()->mapFromGlobal(QPointF(point)));
        return at.isValid() ? global(documentText(view()->document()), at) : -1;
    }
    void scrollToSubstring(int start, int) override
    {
        const QRect r = characterRect(start);
        if (!r.isNull()) {
            Q_EMIT view()->ensureVisible(QRectF(view()->mapFromGlobal(QPointF(r.topLeft())), QSizeF(r.size())));
        }
    }
    QString attributes(int offset, int *start, int *end) const override
    {
        *start = *end = offset;
        return {};
    }

private:
    QAccessibleInterface *linkInterface(int index) const
    {
        // One interface per link, cached by Qt's accessibility cache.
        auto &cache = m_links[index];
        if (!cache) {
            cache = new LinkAccessible(view(), index);
            QAccessible::registerAccessibleInterface(cache);
        }
        return cache;
    }
    static int global(const Text &t, EntryView::Position p)
    {
        return p.paragraph >= 0 && p.paragraph < int(t.starts.size()) ? t.starts[size_t(p.paragraph)] + p.offset : 0;
    }
    static EntryView::Position local(const Text &t, int offset)
    {
        if (t.starts.empty()) {
            return {};
        }
        const auto it = std::upper_bound(t.starts.begin(), t.starts.end(), offset);
        const int paragraph = int(it - t.starts.begin()) - 1;
        return {qMax(0, paragraph), offset - t.starts[size_t(qMax(0, paragraph))]};
    }

    mutable QHash<int, QAccessibleInterface *> m_links;
};

QAccessibleInterface *factory(const QString &, QObject *object)
{
    if (auto *view = qobject_cast<EntryView *>(object)) {
        return new EntryAccessible(view);
    }
    return nullptr;
}

}

void installEntryAccessibility()
{
    static std::once_flag installed;
    std::call_once(installed, [] { QAccessible::installFactory(factory); });
}
