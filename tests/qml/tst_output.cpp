#include <QClipboard>
#include <QMimeData>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QPrintPreviewDialog>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "application.h"
#include "dictionary.h"
#include "outputcontrol.h"
#include "personallibrary.h"

class OutputTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    EntryController *m_entry = nullptr;
    OutputControl *m_output = nullptr;
    QTemporaryDir m_prints;
    QString pdfText(const QString &path)
    {
        QPdfDocument pdf;
        if (pdf.load(path) != QPdfDocument::Error::None) return {};
        QString text;
        for (int page = 0; page < pdf.pageCount(); ++page) text += pdf.getAllText(page).text();
        return text.simplified();
    }
    void checkPdf(const OutputContent &content, const QString &name, const QString &needle)
    {
        const QString path = m_prints.filePath(name + QStringLiteral(".pdf"));
        QVERIFY2(OutputControl::writePdf(content, path), qPrintable(name));
        const QString text = pdfText(path);
        QVERIFY2(text.contains(needle), qPrintable(name + u' ' + text.left(300)));
        QVERIFY2(text.contains(QStringLiteral("Cambridge University Press 2008")), qPrintable(name + u' ' + text.right(300)));
    }
private Q_SLOTS:
    void initTestCase()
    {
        if (qEnvironmentVariableIsEmpty("CALD_TEST_CORPUS")) QSKIP("Full corpus required");
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(qEnvironmentVariable("CALD_TEST_CORPUS"), qEnvironmentVariable("CALD_TEST_INDEX")));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_entry = m_window->findChild<EntryController *>(QStringLiteral("entryController"));
        m_output = m_window->findChild<OutputControl *>(QStringLiteral("outputControl"));
        QVERIFY(m_entry && m_output);
        QVERIFY(QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("run"))));
        QTRY_COMPARE(m_entry->title(), QStringLiteral("run"));
        QTRY_VERIFY(!m_entry->isLoading());
    }
    void entryAndSelection()
    {
        const auto history = m_entry->historyState();
        checkPdf(OutputControl::entry(m_entry), QStringLiteral("entry"), QStringLiteral("run"));
        m_entry->view()->select({0, 0}, {0, 3});
        const QString selected = m_entry->view()->selectedText();
        QVERIFY(!selected.isEmpty());
        checkPdf(OutputControl::selection(m_entry->view(), QStringLiteral("Selected words")), QStringLiteral("selection"), selected);
        QSignalSpy copied(m_output, &OutputControl::copied);
        auto *copy = m_window->findChild<QObject *>(QStringLiteral("copySelection"));
        QVERIFY(copy && QMetaObject::invokeMethod(copy, "trigger"));
        QTRY_COMPARE(copied.size(), 1);
        QCOMPARE(QGuiApplication::clipboard()->text(), selected);
        QVERIFY(QGuiApplication::clipboard()->mimeData()->hasHtml());
        QVERIFY(QGuiApplication::clipboard()->mimeData()->html().contains(QStringLiteral("Cambridge University Press 2008")));
        QCOMPARE(m_entry->historyState(), history);
        m_entry->view()->clearSelection();
    }
    void dictionaryAndDiscoveryResults()
    {
        for (const auto collection : {SearchModel::Collection::Dictionary, SearchModel::Collection::Advanced, SearchModel::Collection::Smart}) {
            SearchModel results;
            results.setProperty("collection", QVariant::fromValue(collection));
            const QString query = collection == SearchModel::Collection::Smart ? QStringLiteral("\"F+B*\"") : QStringLiteral("run");
            results.search(query);
            QTRY_VERIFY(!results.isSearching());
            QVERIFY2(results.rowCount() > 0, qPrintable(results.errorMessage()));
            const QString name = QStringLiteral("results-%1").arg(int(collection));
            checkPdf(OutputControl::results(&results), name, QStringLiteral("Results for"));
            checkPdf(OutputControl::results(&results, 0), name + QStringLiteral("-selection"), QStringLiteral("Results for"));
            QSignalSpy copied(m_output, &OutputControl::copied);
            m_output->copyResults(&results);
            QTRY_COMPARE(copied.size(), 1);
            QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("Cambridge University Press 2008")));
            QVERIFY(QGuiApplication::clipboard()->mimeData()->hasHtml());
            if (collection != SearchModel::Collection::Dictionary) {
                EntryView view;
                view.setWidth(700);
                EntryController expanded;
                expanded.setProperty("discovery", true);
                expanded.setView(&view);
                expanded.openResults(int(collection), query, QStringLiteral("Expanded meanings"));
                QTRY_VERIFY(expanded.document() && !expanded.isLoading());
                checkPdf(OutputControl::entry(&expanded), name + QStringLiteral("-expanded"), QStringLiteral("Expanded meanings"));
            }
        }
    }
    void pictureHasAnImageAndSourceAttribution()
    {
        PictureBrowser pictures;
        pictures.load();
        QTRY_VERIFY(pictures.isReady());
        pictures.open(1);
        QTRY_VERIFY(!pictures.image().isEmpty());
        const auto snapshot = OutputControl::picture(&pictures);
        checkPdf(snapshot, QStringLiteral("picture"), pictures.title());
        QPdfDocument pdf;
        QCOMPARE(pdf.load(m_prints.filePath(QStringLiteral("picture.pdf"))), QPdfDocument::Error::None);
        int illustrationPixels = 0;
        for (int page = 0; page < pdf.pageCount(); ++page) {
            const QImage image = pdf.render(page, QSize(600, 800)).convertToFormat(QImage::Format_RGB32);
            const QString artifacts = qEnvironmentVariable("CALD_OUTPUT_DIR");
            if (!artifacts.isEmpty()) image.save(artifacts + QStringLiteral("/picture-%1.png").arg(page));
            for (int y = 80; y < image.height() - 80; y += 2)
                for (int x = 30; x < image.width() - 30; x += 2) {
                    const QColor color(image.pixel(x, y));
                    if (color.lightness() < 220) ++illustrationPixels;
                }
        }
        // Some source illustrations are monochrome. Count printed image
        // detail in the interior rather than requiring colored pixels.
        QVERIFY2(illustrationPixels > 2000, qPrintable(QString::number(illustrationPixels)));
    }
    void cancellingPreviewPreservesNavigationSelectionAndPersonalData()
    {
        const auto history = m_entry->historyState();
        const auto scroll = m_entry->scrollPosition();
        m_entry->view()->select({0, 0}, {0, 3});
        const QString selected = m_entry->view()->selectedText();
        auto *library = PersonalLibrary::instance();
        QVERIFY(library);
        const int listCount = library->lists()->rowCount();
        const int noteCount = library->notes()->rowCount();
        auto *action = m_window->findChild<QObject *>(QStringLiteral("print"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        QPrintPreviewDialog *preview = nullptr;
        QTRY_VERIFY(([&] {
            for (auto *widget : QApplication::topLevelWidgets()) {
                if (widget->objectName() == u"contentPrintPreview") preview = qobject_cast<QPrintPreviewDialog *>(widget);
            }
            return preview && preview->isVisible();
        })());
        QPointer<QPrintPreviewDialog> guard(preview);
        preview->reject();
        QTRY_VERIFY(!guard);
        QCOMPARE(m_entry->historyState(), history);
        QCOMPARE(m_entry->scrollPosition(), scroll);
        QCOMPARE(m_entry->view()->selectedText(), selected);
        QCOMPARE(library->lists()->rowCount(), listCount);
        QCOMPARE(library->notes()->rowCount(), noteCount);
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir isolated;
    qputenv("XDG_CONFIG_HOME", isolated.filePath(QStringLiteral("config")).toLocal8Bit());
    qputenv("XDG_DATA_HOME", isolated.filePath(QStringLiteral("data")).toLocal8Bit());
    qputenv("XDG_STATE_HOME", isolated.filePath(QStringLiteral("state")).toLocal8Bit());
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    OutputTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_output.moc"
