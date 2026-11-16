#pragma once

#include <QColor>
#include <QHash>
#include <QImage>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <atomic>

#include "entrydocument.h"

/*
 * Shows a laid-out EntryDocument. Only paragraphs that intersect the viewport
 * (plus one screen above and below) become scene-graph text nodes, so the
 * first frame of a long entry costs the same as a short one. The item is as
 * tall as the document; put it in a Flickable and bind viewportTop and
 * viewportHeight to the Flickable's contentY and height.
 */
class EntryView : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(qreal viewportTop READ viewportTop WRITE setViewportTop NOTIFY viewportChanged FINAL)
    Q_PROPERTY(qreal viewportHeight READ viewportHeight WRITE setViewportHeight NOTIFY viewportChanged FINAL)
    Q_PROPERTY(QColor textColor READ textColor WRITE setTextColor NOTIFY textColorChanged FINAL)
    Q_PROPERTY(QString entryId READ entryId NOTIFY documentChanged FINAL)
    Q_PROPERTY(QColor contextColor READ contextColor WRITE setContextColor NOTIFY highlightChanged FINAL)
    Q_PROPERTY(QColor focusColor READ focusColor WRITE setFocusColor NOTIFY highlightChanged FINAL)
    Q_PROPERTY(QColor selectionColor MEMBER m_selectionColor NOTIFY selectionChanged FINAL)
    Q_PROPERTY(QColor selectedTextColor MEMBER m_selectedTextColor NOTIFY selectionChanged FINAL)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged FINAL)

public:
    explicit EntryView(QQuickItem *parent = nullptr);
    ~EntryView() override;

    qreal viewportTop() const
    {
        return m_viewportTop;
    }
    void setViewportTop(qreal top);
    qreal viewportHeight() const
    {
        return m_viewportHeight;
    }
    void setViewportHeight(qreal height);
    QColor textColor() const
    {
        return m_textColor;
    }
    void setTextColor(const QColor &color);
    QString entryId() const;

    // Shows a document built on the lookup thread. Its laid-out part is
    // shown at once; call documentGrew() after attaching more layouts.
    void setDocument(std::shared_ptr<cald::EntryDocument> document);
    // Rasterizes the theme icons entries use, one per event-loop turn, for
    // text in `font`. Called after the first frame: loading an icon theme
    // can take many milliseconds per icon, which must not delay an entry.
    static void preloadIcons(const QFont &font, qreal devicePixelRatio);
    void documentGrew();

    // The original result selection: the context element gets a filled box,
    // the focus element an outline (selectDictItemResult in the source).
    void setHighlights(const QString &focusId, const QString &contextId);
    QColor contextColor() const
    {
        return m_contextColor;
    }
    void setContextColor(const QColor &color);
    QColor focusColor() const
    {
        return m_focusColor;
    }
    void setFocusColor(const QColor &color);
    // Document rectangle covering the element with this id, or a null rect
    // while it is not laid out.
    QRectF elementRect(const QString &id) const;

    // A place in the text: paragraph and offset in its text.
    struct Position {
        int paragraph = -1;
        int offset = 0;
        bool isValid() const
        {
            return paragraph >= 0;
        }
        auto operator<=>(const Position &) const = default;
    };
    // The text position at a point in item coordinates (invalid outside text).
    Position positionAt(QPointF point) const;
    // The link under a point, or -1.
    int linkAt(QPointF point) const;

    bool hasSelection() const
    {
        return m_selectionStart.isValid() && m_selectionStart != m_selectionEnd;
    }
    Q_INVOKABLE QString selectedText() const;
    Q_INVOKABLE void copySelection() const;
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    void select(Position from, Position to);
    // Moves keyboard focus to the next or previous link; false when there is
    // none in that direction (focus then leaves the view).
    Q_INVOKABLE bool focusNextLink(bool forward);
    void focusLink(int link);
    void activateLink(int link);
    Position selectionStart() const
    {
        return m_selectionStart;
    }
    Position selectionEnd() const
    {
        return m_selectionEnd;
    }
    int focusedLink() const
    {
        return m_focusedLink;
    }
    // Item rectangle of a link (its first line), or a null rect.
    QRectF linkRect(int link) const;
    // The word at a point (double-click lookup), or an empty string.
    QString wordAt(QPointF point) const;
    const cald::EntryDocument *document() const
    {
        return m_document.get();
    }
    // The document whose content the scene graph shows (after the next sync).
    QString renderedEntryId() const
    {
        return m_renderedEntryId;
    }
    // Blocks turned into nodes at the last sync.
    int renderedBlocks() const
    {
        return m_renderedBlocks;
    }
    quint64 paragraphBuildCount() const { return m_paragraphBuilds.load(std::memory_order_relaxed); }

Q_SIGNALS:
    void viewportChanged();
    void textColorChanged();
    void documentChanged();
    void highlightChanged();
    void selectionChanged();
    // A link or control was activated by click or Enter.
    void linkActivated(const QString &href);
    // Double-click on a word, or Look up from the context menu.
    void lookupRequested(const QString &text);
    void contextMenuRequested(QPointF position);
    // The view wants this item rectangle scrolled into view (keyboard focus).
    void ensureVisible(QRectF rect);

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    std::shared_ptr<cald::EntryDocument> m_document;
    qreal m_viewportTop = 0;
    qreal m_viewportHeight = 0;
    QColor m_textColor = Qt::black;
    // Range of paragraphs in the current nodes, to rebuild only when it changes.
    int m_firstBlock = -1;
    int m_lastBlock = -1;
    bool m_documentDirty = false;
    void loadPendingIcon();
    // Icons of the current document are looked up in a cache shared by all
    // views, at this size; missing ones are loaded after the entry is shown.
    int m_iconSize = 0;
    qreal m_iconRatio = 1.0;
    QStringList m_pendingIcons;
    QString m_focusId;
    QString m_contextId;
    QColor m_contextColor = QColor(0xfd, 0xfe, 0xec);
    QColor m_focusColor = QColor(0x2f, 0x8a, 0x3a);
    QColor m_selectionColor = QColor(0x30, 0x8c, 0xc6);
    QColor m_selectedTextColor = Qt::white;
    Position m_selectionStart;
    Position m_selectionEnd;
    Position m_pressPosition;
    int m_pressLink = -1;
    bool m_dragging = false;
    int m_focusedLink = -1;
    QString m_renderedEntryId;
    int m_renderedBlocks = 0;
    std::atomic<quint64> m_paragraphBuilds{0};
};
