#include <QTest>

#include "corpus.h"
#include "corpuserror.h"
#include "pictures.h"
#include "searchindex.h"
#include "testindex.h"
#include "validation.h"

// The picture dictionary's catalog and pages.
class PicturesTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // Every listed picture opens: its image exists and every hotspot names
    // a sense of the named entry.
    void everyPicture()
    {
        const QString root = qEnvironmentVariable("CALD_TEST_CORPUS");
        const auto index = openTestIndex();
        if (root.isEmpty() || !index) QSKIP("Set CALD_TEST_CORPUS");
        cald::Corpus corpus(root);
        corpus.setIndex(index);
        const auto topics = cald::pictureTopics(corpus);
        QCOMPARE(topics.size(), size_t(677));
        QCOMPARE(topics.front().title, QStringLiteral("A-frame"));
        QCOMPARE(topics.front().row, 1);
        int targets = 0;
        int inert = 0;
        int thumbnails = 0;
        int senseOnly = 0;
        int inertPictures = 0; // pictures whose own click names no target
        for (const cald::PictureTopic &topic : topics) {
            const cald::PicturePage page = cald::parsePicturePage(corpus.read(QStringLiteral("pict"), topic.page), topic.page);
            QVERIFY2(corpus.find(QStringLiteral("pict"), page.image) >= 0, qPrintable(page.image));
            thumbnails += cald::pictureThumbnail(corpus, topic.page).first == u"thumb";
            inertPictures += page.inertClick;
            if (!page.senseId.isEmpty()) {
                ++targets; // the picture itself looks up a word
                QVERIFY(index->findAnchor(page.senseId.toLatin1()) != cald::index::NoEntry);
            }
            for (const cald::PictureArea &area : page.areas) {
                QVERIFY2(!area.bounds().isEmpty(), qPrintable(topic.page + u' ' + area.id));
                if (area.senseId.isEmpty()) {
                    ++inert; // an area without a click
                    continue;
                }
                ++targets;
                // The sense's record belongs to the named entry.
                const quint32 anchor = index->findAnchor(area.senseId.toLatin1());
                QVERIFY2(anchor != cald::index::NoEntry, qPrintable(area.senseId));
                // Some areas name only the sense; its entry comes from the index.
                const QString entry = index->string(index->entries()[index->anchors()[size_t(anchor)].entry].id);
                if (area.entryId.isEmpty()) {
                    ++senseOnly;
                } else {
                    QCOMPARE(entry, area.entryId);
                }
            }
        }
        QCOMPARE(targets, 1904);
        QCOMPARE(inertPictures, 5);
        QCOMPARE(inert, 2);
        QCOMPARE(thumbnails, 476);
        qInfo() << senseOnly << "areas name only a sense";
    }

    void shapes()
    {
        const QByteArray html = R"html(<html><title> Feet </title><body><IMG SRC="foot.jpg" WIDTH=200 HEIGHT=100>
            <AREA SHAPE=RECT COORDS="0,0,50,50" id="1" TITLE="toe" area_click="window.parent.areaClick('000000002', '000000001')">
            <AREA SHAPE=circle COORDS="100,50,10" id="2" title='heel' area_click="window.parent.areaClick('000000003', '000000001');">
            <AREA SHAPE=POLY COORDS="150,0,200,0,175,50" id="3" TITLE="ankle">
            <AREA SHAPE=POLY COORDS="1,2,x" id="4" TITLE="bad">
            <AREA SHAPE=RECT COORDS="0,0,9,9" id="5" area_click="alert(1)"></html>)html";
        const cald::PicturePage page = cald::parsePicturePage(html, QStringLiteral("dir/feet.htm"));
        QCOMPARE(page.title, QStringLiteral("Feet"));
        QCOMPARE(page.image, QStringLiteral("dir/foot.jpg"));
        QCOMPARE(page.size, QSize(200, 100));
        QCOMPARE(page.areas.size(), size_t(3)); // malformed coordinates and scripts are dropped
        QCOMPARE(page.areaAt(QPointF(10, 10))->title, QStringLiteral("toe"));
        QCOMPARE(page.areaAt(QPointF(105, 52))->senseId, QStringLiteral("000000003"));
        QCOMPARE(page.areaAt(QPointF(175, 10))->id, QStringLiteral("3"));
        QVERIFY(!page.areaAt(QPointF(155, 45)));
        QVERIFY(!page.areaAt(QPointF(80, 80)));
        QCOMPARE(page.area(QStringLiteral("2"))->bounds(), (QList<qreal>{90, 40, 20, 20}));
        QVERIFY_THROWS_EXCEPTION(cald::CorpusError, cald::parsePicturePage("<html><area shape=rect coords='0,0,1,1'></html>", QStringLiteral("x.htm")));
    }
};

QTEST_GUILESS_MAIN(PicturesTest)
#include "tst_pictures.moc"
