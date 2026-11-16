#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

#include "application.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entrylinks.h"
#include "nomodal.h"
#include "picturebrowser.h"

// The picture dictionary in the main window, against the full corpus.
class PicturePageTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;

    QQuickItem *page() const
    {
        return m_window->findChild<QQuickItem *>(QStringLiteral("picturePage"));
    }
    QQuickItem *item(const char *name) const
    {
        return page()->findChild<QQuickItem *>(QString::fromLatin1(name));
    }
    PictureBrowser *browser() const
    {
        return page()->property("browser").value<PictureBrowser *>();
    }
    EntryController *lookup() const
    {
        return page()->property("lookupController").value<EntryController *>();
    }
    EntryController *entry() const
    {
        return m_window->findChild<EntryController *>(QStringLiteral("entryController"));
    }
    // Hotspot items: visual children of the canvas that take Tab focus.
    QList<QQuickItem *> hotspots() const
    {
        QList<QQuickItem *> found;
        for (QQuickItem *child : item("pictureCanvas")->childItems()) {
            if (child->activeFocusOnTab()) {
                found.append(child);
            }
        }
        return found;
    }
    // For the HIG review: CALD_SCREENSHOT_DIR=<dir> saves what the page shows.
    void screenshot(const QString &name)
    {
        const QString dir = qEnvironmentVariable("CALD_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QTest::qWait(1000); // past the page transition
            m_window->grabWindow().save(dir + u'/' + name + QStringLiteral(".png"));
        }
    }
    bool shown(int tocRow)
    {
        return QTest::qWaitFor([&] {
            QQuickItem *image = item("pictureImage");
            // The page layers take no input until their transition ends.
            QObject *layers = m_window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
            return browser()->tocRow() == tocRow && image && image->property("status").toInt() == 1 /* Image.Ready */ && page()->isVisible()
                && !layers->property("busy").toBool();
        }, 10000);
    }
    // A point (image pixels) inside the area and in no area before it.
    static bool pointIn(PictureBrowser *browser, int area, QPointF &point)
    {
        const auto &areas = browser->areas()->areas();
        const QList<qreal> b = areas[size_t(area)].bounds();
        for (qreal y = b[1]; y <= b[1] + b[3]; y += 1) {
            for (qreal x = b[0]; x <= b[0] + b[2]; x += 1) {
                if (browser->areaAt(x, y) == area) {
                    point = QPointF(x, y);
                    return true;
                }
            }
        }
        return false;
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for picture scenarios");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    // Look up a pictured object: open a picture, choose a labelled hotspot
    // with the keyboard and with the mouse, see its meaning, open it in the
    // dictionary, and come back to the picture.
    void lookUpAPicturedObject()
    {
        QObject *action = m_window->findChild<QObject *>(QStringLiteral("pictures"));
        QVERIFY(action && action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QVERIFY(shown(1));
        QCOMPARE(browser()->pictureCount(), 677);
        QCOMPARE(browser()->title(), QStringLiteral("A-frame"));

        // The list filters by title; choosing a picture shows it.
        browser()->setFilter(QStringLiteral("kitchen"));
        QVERIFY(browser()->rowCount() >= 1);
        const int kitchen = browser()->data(browser()->index(0), PictureBrowser::TocRowRole).toInt();
        browser()->openRow(0);
        QVERIFY(shown(kitchen));
        browser()->setFilter(QString());
        QVERIFY(browser()->areas()->rowCount() > 3);
        QVERIFY(noModalDialogs(m_window));

        // Keyboard: Tab reaches labelled hotspots; Enter looks one up.
        const QList<QQuickItem *> spots = hotspots();
        QCOMPARE(spots.size(), browser()->areas()->rowCount());
        QQuickItem *spot = spots.at(1);
        const int spotIndex = spot->property("index").toInt();
        QVERIFY(!spot->property("title").toString().isEmpty());
        spot->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(spot->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_Return);
        const auto &chosen = browser()->areas()->areas()[size_t(spotIndex)];
        QTRY_COMPARE(browser()->lookupSense(), chosen.senseId);
        QTRY_VERIFY(item("pictureLookup")->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(lookup()->document() && !lookup()->isLoading(), 10000);
        QCOMPARE(lookup()->title(), chosen.title);
        screenshot(QStringLiteral("picture-lookup"));
        QVERIFY(lookup()->document()->paragraphs.size() > 1);

        // Mouse: a click inside another hotspot's outline looks it up.
        QQuickItem *canvas = item("pictureCanvas");
        const qreal fit = canvas->width() / browser()->imageWidth();
        int clicked = -1;
        QPoint scene;
        for (int area = 0; area < browser()->areas()->rowCount() && clicked < 0; ++area) {
            QPointF point;
            const auto &candidate = browser()->areas()->areas()[size_t(area)];
            if (area == spotIndex || candidate.senseId.isEmpty() || candidate.senseId == chosen.senseId || !pointIn(browser(), area, point)) {
                continue;
            }
            scene = canvas->mapToScene(point * fit).toPoint();
            // Visible in the window and not under the look-up pane.
            if (QRect(QPoint(0, 0), m_window->size()).contains(scene) && m_window->contentItem()->childAt(scene.x(), scene.y())) {
                const QPointF inPane = item("pictureLookup")->mapFromScene(QPointF(scene));
                if (!item("pictureLookup")->contains(inPane)) {
                    clicked = area;
                }
            }
        }
        QVERIFY(clicked >= 0);
        QTest::mouseClick(m_window, Qt::LeftButton, {}, scene);
        QTRY_COMPARE(browser()->lookupSense(), browser()->areas()->areas()[size_t(clicked)].senseId);
        QCOMPARE(browser()->focusArea(), browser()->areas()->areas()[size_t(clicked)].id);

        // Show in Dictionary opens the meaning; the picture stays reachable.
        const QString entryId = browser()->lookupEntry();
        const QString senseId = browser()->lookupSense();
        QVERIFY(QMetaObject::invokeMethod(item("showInDictionary"), "clicked"));
        QTRY_VERIFY(!page()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(entry()->entryId() == entryId && entry()->focusId() == senseId && !entry()->isLoading(), 10000);
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QVERIFY(shown(kitchen));
        QCOMPARE(browser()->lookupSense(), senseId);
    }

    // An entry's picture link opens its picture with the linked part
    // outlined; Back and Forward move between the pictures viewed.
    void fromAnEntry()
    {
        QMetaObject::invokeMethod(m_window, "closePages");
        QTRY_VERIFY(!page()->isVisible());
        QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("Achilles tendon")));
        QTRY_VERIFY_WITH_TIMEOUT(entry()->title() == u"Achilles tendon" && !entry()->isLoading(), 10000);
        QString href;
        for (const auto &paragraph : entry()->document()->paragraphs) {
            if (paragraph.imageLink.startsWith(u"cald:action/picture")) {
                href = paragraph.imageLink;
            }
        }
        for (const auto &link : entry()->document()->links) {
            if (href.isEmpty() && link.href.startsWith(u"cald:action/picture")) {
                href = link.href;
            }
        }
        QVERIFY2(!href.isEmpty(), "Achilles tendon links to the foot picture");
        const cald::EntryLink link = cald::parseEntryLink(href);
        const int row = link.args.value(QStringLiteral("row")).toInt();
        entry()->activateLink(href);
        QVERIFY(shown(row));
        QCOMPARE(browser()->focusArea(), link.args.value(QStringLiteral("area")));
        QCOMPARE(entry()->title(), QStringLiteral("Achilles tendon")); // the entry is unchanged below

        browser()->openRow(0);
        QVERIFY(shown(1));
        QVERIFY(browser()->canGoBack());
        QVERIFY(QMetaObject::invokeMethod(page()->findChild<QObject *>(QStringLiteral("pictureBack")), "trigger"));
        QVERIFY(shown(row));
        QVERIFY(QMetaObject::invokeMethod(page()->findChild<QObject *>(QStringLiteral("pictureForward")), "trigger"));
        QVERIFY(shown(1));
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    QTemporaryDir data;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    PicturePageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_picturepage.moc"
