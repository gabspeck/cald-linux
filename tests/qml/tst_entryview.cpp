#include <QQuickWindow>
#include <QTest>
#include <QSignalSpy>

#include "entrydocument.h"
#include "entryview.h"

namespace {

// First image row at or below `from` containing a dark pixel, or -1.
int firstInkRow(const QImage &image, int from)
{
    for (int y = qMax(0, from); y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qGray(image.pixel(x, y)) < 128) {
                return y;
            }
        }
    }
    return -1;
}

std::shared_ptr<cald::EntryDocument> document(const QString &id, const QStringList &texts, qreal secondTopMargin = 0)
{
    auto entry = std::make_shared<cald::EntryDocument>();
    entry->entryId = id;
    entry->font.setPixelSize(30);
    entry->width = 400;
    entry->margin = 10;
    for (const QString &text : texts) {
        cald::EntryParagraph paragraph;
        paragraph.text = text;
        if (entry->paragraphs.size() == 1) {
            paragraph.topMargin = secondTopMargin;
        }
        entry->paragraphs.push_back(std::move(paragraph));
    }
    return entry;
}

}

class EntryViewTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void doubleClickReleaseDoesNotActivateLink()
    {
        QQuickWindow window;
        window.resize(400, 300);
        auto *view = new EntryView(window.contentItem());
        view->setWidth(400);
        view->setViewportHeight(300);
        auto entry = document(QStringLiteral("test"), {QStringLiteral("walking")});
        entry->links.push_back({0, 0, 7, QStringLiteral("cald:entry/000000001")});
        cald::layoutParagraphs(*entry, -1);
        view->setDocument(entry);
        view->setHeight(entry->laidOutHeight());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QPoint point = view->mapToScene(view->linkRect(0).center()).toPoint();
        QSignalSpy lookup(view, &EntryView::lookupRequested);
        QSignalSpy links(view, &EntryView::linkActivated);
        // The first click activates immediately. Once the second press is
        // recognized as a double-click, its release belongs to lookup only.
        connect(view, &EntryView::lookupRequested, &window, [&links] { links.clear(); });
        QTest::mouseDClick(&window, Qt::LeftButton, {}, point);
        // A release after the double-click must not follow the pressed link.
        QTest::mouseRelease(&window, Qt::LeftButton, {}, point);
        QCOMPARE(lookup.count(), 1);
        QCOMPARE(lookup.constFirst().constFirst().toString(), QStringLiteral("walking"));
        QCOMPARE(links.count(), 0);
    }

    void paragraphsDrawAtTheirLayoutPosition()
    {
        QQuickWindow window;
        window.resize(400, 600);
        window.setColor(Qt::white);
        auto *view = new EntryView(window.contentItem());
        view->setWidth(400);
        view->setViewportHeight(600);
        auto entry = document(QStringLiteral("test"), {QStringLiteral("HHHH"), QStringLiteral("HHHH")}, 300);
        cald::layoutParagraphs(*entry, -1);
        const qreal firstY = entry->paragraphs[0].y;
        const qreal secondY = entry->paragraphs[1].y;
        view->setDocument(entry);
        view->setHeight(entry->laidOutHeight());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QImage image = window.grabWindow();
        const int first = firstInkRow(image, 0);
        const int second = firstInkRow(image, int(firstY) + 40);
        qInfo("paragraphs at y %.1f and %.1f, ink from %d and %d", firstY, secondY, first, second);
        QVERIFY(first >= firstY && first < firstY + 30);
        QVERIFY(secondY > 300);
        QVERIFY(second >= secondY && second < secondY + 30); // once at its position, not offset twice
        QCOMPARE(view->renderedEntryId(), QStringLiteral("test"));
    }

    void cullsAndGrows()
    {
        QQuickWindow window;
        window.resize(400, 300);
        auto *view = new EntryView(window.contentItem());
        QStringList lines;
        for (int i = 0; i < 2000; ++i) {
            lines.append(QStringLiteral("Line %1").arg(i));
        }
        auto entry = document(QStringLiteral("long"), lines);
        // Show the first screen, then attach the rest as the lookup thread would.
        cald::layoutParagraphs(*entry, 600);
        QVERIFY(entry->laidOut < 100);
        view->setWidth(400);
        view->setViewportHeight(300);
        view->setDocument(entry);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(view->renderedEntryId(), QStringLiteral("long"));
        QVERIFY2(view->renderedBlocks() < 100, qPrintable(QString::number(view->renderedBlocks())));
        const qreal partial = view->implicitHeight();
        cald::attachLayouts(*entry, cald::layoutRange(*entry, entry->laidOut, int(entry->paragraphs.size())));
        view->documentGrew();
        QCOMPARE(entry->laidOut, 2000);
        QVERIFY(view->implicitHeight() > partial * 10);
        view->setViewportTop(view->implicitHeight() / 2);
        QTRY_VERIFY(view->renderedBlocks() > 0);
        QVERIFY(view->renderedBlocks() < 100);
        QSignalSpy frames(&window, &QQuickWindow::frameSwapped);
        window.update();
        QVERIFY(!frames.isEmpty() || frames.wait(2000));
        const quint64 built = view->paragraphBuildCount();
        const int resident = view->renderedBlocks();
        frames.clear();
        view->setViewportTop(view->viewportTop() + 20);
        window.update();
        QVERIFY(!frames.isEmpty() || frames.wait(2000));
        QVERIFY(view->paragraphBuildCount() - built < quint64(resident));
    }

    void focusBorderStaysBetweenParagraphs()
    {
        QQuickWindow window;
        window.resize(400, 300);
        window.setColor(Qt::white);
        auto *view = new EntryView(window.contentItem());
        view->setWidth(400);
        view->setViewportHeight(300);
        view->setFocusColor(Qt::red);
        auto entry = document(QStringLiteral("focus"), {QStringLiteral("HHHH"), QStringLiteral("HHHH"), QStringLiteral("HHHH")});
        entry->anchors.push_back({QStringLiteral("middle"), QStringLiteral("sense"), 1, 0, 1, 4});
        cald::layoutParagraphs(*entry, -1);
        view->setDocument(entry);
        view->setHighlights(QStringLiteral("middle"), QStringLiteral("middle"));
        view->setHeight(entry->laidOutHeight());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QImage image = window.grabWindow();
        // grabWindow() returns physical pixels without consistently tagging
        // the QImage's DPR on every scene-graph backend.
        const qreal ratio = qreal(image.width()) / window.width();
        int firstBorder = -1, lastBorder = -1;
        for (int y = 0; y < image.height(); ++y) {
            const QColor pixel = image.pixelColor(qRound(200 * ratio), y);
            if (pixel.red() > 200 && pixel.green() < 80 && pixel.blue() < 80) {
                if (firstBorder < 0) firstBorder = y;
                lastBorder = y;
            }
        }
        QVERIFY(firstBorder >= 0);
        QVERIFY(firstBorder / ratio >= entry->paragraphs[0].y + entry->paragraphs[0].height);
        QVERIFY(lastBorder / ratio < entry->paragraphs[2].y);
    }

    void outOfOrderLayoutsAreIgnored()
    {
        auto entry = document(QStringLiteral("order"), {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
        cald::ParagraphLayouts late = cald::layoutRange(*entry, 1, 3);
        cald::attachLayouts(*entry, std::move(late)); // paragraph 0 is not laid out yet
        QCOMPARE(entry->laidOut, 0);
        cald::layoutParagraphs(*entry, -1);
        QCOMPARE(entry->laidOut, 3);
        QVERIFY(entry->paragraphs[1].y > entry->paragraphs[0].y);
    }
};

int main(int argc, char *argv[])
{
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    EntryViewTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_entryview.moc"
