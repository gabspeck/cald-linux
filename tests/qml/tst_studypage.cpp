#include <QFile>
#include <QPdfDocument>
#include <QPdfLinkModel>
#include <QPdfSelection>
#include <QPrintPreviewDialog>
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
#include "studybrowser.h"

// The study pages in the main window, against the full corpus.
class StudyPageTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QTemporaryDir m_out;

    QQuickItem *page() const
    {
        return m_window->findChild<QQuickItem *>(QStringLiteral("studyPage"));
    }
    StudyBrowser *study() const
    {
        return page()->property("browser").value<StudyBrowser *>();
    }
    QObject *view() const
    {
        return page()->property("view").value<QObject *>();
    }
    QObject *pdf() const
    {
        return page()->property("pdf").value<QObject *>();
    }
    bool trigger(const char *name)
    {
        QObject *action = page()->findChild<QObject *>(QString::fromLatin1(name));
        return action && action->property("enabled").toBool() && QMetaObject::invokeMethod(action, "trigger");
    }
    // The topic's PDF is loaded in the view.
    bool showing(int row)
    {
        return QTest::qWaitFor([&] {
            return study()->currentRow() == row && pdf()->property("status").toInt() == int(QPdfDocument::Status::Ready)
                && pdf()->property("pageCount").toInt() > 0;
        }, 10000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for study page scenarios");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    // Read a study PDF: open a topic, move between pages, zoom, print.
    void readAStudyPdf()
    {
        QObject *action = m_window->findChild<QObject *>(QStringLiteral("study"));
        QVERIFY(action && action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(page() && page()->isVisible());
        QVERIFY(showing(0));
        QVERIFY(noModalDialogs(m_window));

        // A multi-page topic.
        int multi = -1;
        for (int row = 0; row < study()->rowCount() && multi < 0; ++row) {
            study()->openRow(row);
            QVERIFY(showing(row));
            if (pdf()->property("pageCount").toInt() > 2) {
                multi = row;
            }
        }
        QVERIFY(multi >= 0);
        QTRY_COMPARE(view()->property("currentPage").toInt(), 0);
        QVERIFY(trigger("studyNext"));
        QTRY_COMPARE(view()->property("currentPage").toInt(), 1);
        QVERIFY(trigger("studyNext"));
        QTRY_COMPARE(view()->property("currentPage").toInt(), 2);
        QVERIFY(trigger("studyPrevious"));
        QTRY_COMPARE(view()->property("currentPage").toInt(), 1);
        const qreal scale = view()->property("renderScale").toReal();
        QVERIFY(trigger("studyZoomIn"));
        QTRY_VERIFY(view()->property("renderScale").toReal() > scale);
        QVERIFY(trigger("studyZoomOut"));
        QTRY_COMPARE(view()->property("renderScale").toReal(), scale);

        // Print: every page, to a PDF.
        const QString output = m_out.filePath(QStringLiteral("study.pdf"));
        QVERIFY(StudyBrowser::printTo(study()->document().toLocalFile(), output, study()->title()));
        QPdfDocument printed;
        QCOMPARE(printed.load(output), QPdfDocument::Error::None);
        QCOMPARE(printed.pageCount(), pdf()->property("pageCount").toInt());
    }

    void previewCancellationPreservesTheTopic()
    {
        const int row = study()->currentRow();
        const QUrl source = study()->document();
        QVERIFY(study()->print());
        QPrintPreviewDialog *preview = nullptr;
        QTRY_VERIFY(([&] {
            for (auto *widget : QApplication::topLevelWidgets()) {
                if (widget->objectName() == u"studyPrintPreview") preview = qobject_cast<QPrintPreviewDialog *>(widget);
            }
            return preview && preview->isVisible();
        })());
        QPointer<QPrintPreviewDialog> guard(preview);
        preview->reject();
        QTRY_VERIFY(!guard);
        QCOMPARE(study()->currentRow(), row);
        QCOMPARE(study()->document(), source);
        const QString printed = m_out.filePath(QStringLiteral("study-with-source.pdf"));
        QVERIFY(StudyBrowser::printTo(source.toLocalFile(), printed, study()->title()));
        QPdfDocument document;
        QCOMPARE(document.load(printed), QPdfDocument::Error::None);
        QVERIFY(document.getAllText(0).text().contains(QStringLiteral("Cambridge University Press 2008")));
    }

    // Every source topic opens its document.
    void everyTopic()
    {
        if (!page()) {
            QVERIFY(QMetaObject::invokeMethod(m_window->findChild<QObject *>(QStringLiteral("study")), "trigger"));
            QTRY_VERIFY(page() && page()->isVisible());
            QVERIFY(showing(0));
        }
        QCOMPARE(study()->rowCount(), 32);
        for (int row = 0; row < study()->rowCount(); ++row) {
            study()->openRow(row);
            QVERIFY2(showing(row), qPrintable(study()->data(study()->index(row), StudyBrowser::TitleRole).toString()));
            QPdfDocument document;
            QCOMPARE(document.load(study()->document().toLocalFile()), QPdfDocument::Error::None);
            QPdfLinkModel links;
            links.setDocument(&document);
            for (int page = 0; page < document.pageCount(); ++page) {
                links.setPage(page);
                for (int link = 0; link < links.rowCount(QModelIndex()); ++link) {
                    const QModelIndex index = links.index(link);
                    // QtPdf detects web addresses and email-like phonetics
                    // in the source text. None is a dictionary reference.
                    const QUrl url = links.data(index, int(QPdfLinkModel::Role::Url)).toUrl();
                    QVERIFY2(url.scheme() == u"http" || url.scheme() == u"mailto", qPrintable(url.toString()));
                    QCOMPARE(links.data(index, int(QPdfLinkModel::Role::Page)).toInt(), -1);
                }
            }
        }
    }

    // A study link in an entry opens its topic; closing the page removes
    // the document's temporary copy.
    void fromAnEntryAndClose()
    {
        auto *entry = m_window->findChild<EntryController *>(QStringLiteral("entryController"));
        entry->activateLink(cald::actionLink(QStringLiteral("study"), {{QStringLiteral("group"), QStringLiteral("0")}, {QStringLiteral("row"), QStringLiteral("4")}}));
        int row = -1;
        for (int i = 0; i < study()->rowCount(); ++i) {
            if (study()->data(study()->index(i), StudyBrowser::GroupRole).toInt() == 0 && study()->data(study()->index(i), StudyBrowser::RowRole).toInt() == 4) {
                row = i;
            }
        }
        QVERIFY(showing(row));
        QCOMPARE(study()->title(), QStringLiteral("Irregular verbs"));
        const QString file = study()->document().toLocalFile();
        QVERIFY(QFile::exists(file));
        QMetaObject::invokeMethod(m_window, "closePages");
        QTRY_VERIFY(!page()->isVisible());
        QTRY_VERIFY(!QFile::exists(file));
        // Reopening reads the document again.
        QVERIFY(QMetaObject::invokeMethod(m_window->findChild<QObject *>(QStringLiteral("study")), "trigger"));
        QVERIFY(showing(row));
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    QTemporaryDir data;
    QTemporaryDir cache;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    qputenv("XDG_CACHE_HOME", cache.path().toLocal8Bit());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    StudyPageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_studypage.moc"
