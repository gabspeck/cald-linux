#include <QDir>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>
#include <QTemporaryDir>
#include <QtQml/QQmlExtensionPlugin>

#include "dictionary.h"
#include "entrycontroller.h"
#include "entryview.h"
#include "searchindex.h"

Q_IMPORT_QML_PLUGIN(io_gabriels_cald3_servicesPlugin)

/*
 * Renders a fixed sample of 50 entries in light and dark colors to PNG files
 * for visual review (docs/entry-rendering.md). Output goes to
 * CALD_GALLERY_DIR, or entry-gallery/ in the build tree.
 */
class EntryGalleryTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void renderGallery()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString indexFile = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || indexFile.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX to render the entry gallery");
        }
        QString out = qEnvironmentVariable("CALD_GALLERY_DIR");
        if (out.isEmpty()) {
            out = QStringLiteral(CALD_GALLERY_DEFAULT);
        }
        QVERIFY(QDir().mkpath(out));
        Dictionary dictionary(nullptr);
        QVERIFY(dictionary.openCorpusWithIndex(corpus, indexFile));
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import io.gabriels.cald3.services
            Window {
                width: 900; height: 1400; visible: true
                property alias background: page.color
                Rectangle { id: page; anchors.fill: parent; color: "white" }
                Flickable {
                    id: flick
                    anchors.fill: parent
                    contentWidth: width
                    EntryView { id: view; objectName: "view"; width: flick.width; height: implicitHeight
                                viewportTop: flick.contentY; viewportHeight: flick.height }
                }
                EntryController { objectName: "controller"; view: view; flickable: flick }
            })", QUrl());
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *view = root->findChild<EntryView *>(QStringLiteral("view"));
        auto *controller = root->findChild<EntryController *>(QStringLiteral("controller"));
        QVERIFY(QTest::qWaitForWindowExposed(window));

        // Every 737th entry: 50 entries spread over the alphabet.
        const auto entries = dictionary.index()->entries();
        QStringList ids;
        for (size_t i = 0; i < entries.size() && ids.size() < 50; i += entries.size() / 50) {
            ids.append(dictionary.index()->string(entries[i].id));
        }
        for (const QString &id : {QStringLiteral("000645710"), QStringLiteral("000000900")}) {
            if (!ids.contains(id)) {
                ids.append(id); // run and ability: pictures, panels, recordings
            }
        }
        struct Scheme {
            const char *name;
            QColor background, text, muted, accent, link, context, focus;
        };
        const Scheme schemes[] = {
            {"light", QColor(0xff, 0xfe, 0xfb), QColor(0x24, 0x38, 0x36), QColor(0x62, 0x72, 0x6c), QColor(0xac, 0x6b, 0x24), QColor(0x00, 0x6d, 0x62),
             QColor(0xfd, 0xfe, 0xec), QColor(0x2f, 0x8a, 0x3a)},
            {"dark", QColor(0x19, 0x23, 0x27), QColor(0xe2, 0xeb, 0xe6), QColor(0xad, 0xc0, 0xb6), QColor(0xe3, 0xb1, 0x5c), QColor(0x70, 0xd8, 0xbd),
             QColor(0x2c, 0x3a, 0x2c), QColor(0x6c, 0xc4, 0x7a)},
        };
        int written = 0;
        for (const Scheme &scheme : schemes) {
            window->setProperty("background", scheme.background);
            controller->setProperty("textColor", scheme.text);
            controller->setProperty("mutedColor", scheme.muted);
            controller->setProperty("accentColor", scheme.accent);
            controller->setProperty("linkColor", scheme.link);
            view->setProperty("textColor", scheme.text);
            view->setProperty("contextColor", scheme.context);
            view->setProperty("focusColor", scheme.focus);
            for (const QString &id : ids) {
                QSignalSpy opened(controller, &EntryController::opened);
                controller->open(id);
                QVERIFY(opened.count() > 0 || opened.wait(10000));
                QTest::qWait(20);
                const QImage image = window->grabWindow();
                QVERIFY(image.save(QStringLiteral("%1/%2-%3-%4.png").arg(out, QString::fromLatin1(scheme.name), id, controller->title().left(20))));
                ++written;
            }
        }
        qInfo("wrote %d images to %s", written, qPrintable(out));
        QCOMPARE(written, ids.size() * 2);
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    EntryGalleryTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_entrygallery.moc"
