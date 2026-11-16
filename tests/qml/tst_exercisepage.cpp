#include <QApplication>
#include <QAudioOutput>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QQmlApplicationEngine>
#include <QQmlListReference>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

#include "application.h"
#include "audioplayer.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "exercisebrowser.h"
#include "helpbrowser.h"
#include "nomodal.h"
#include "webcontent.h"
#include "webprinter.h"

class ExercisePageTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    int m_script = 0;
    QString m_probes;

    QQuickItem *page() const { return m_window->findChild<QQuickItem *>(QStringLiteral("exercisePage")); }
    ExerciseBrowser *browser() const { return page()->property("browser").value<ExerciseBrowser *>(); }
    QObject *view() const { return page()->findChild<QObject *>(QStringLiteral("exerciseView")); }
    WebContent *web() const { return page()->findChild<WebContent *>(QStringLiteral("exerciseWeb")); }
    bool trigger(const char *name) {
        QObject *action = m_window->findChild<QObject *>(QString::fromLatin1(name));
        return action && action->property("enabled").toBool() && QMetaObject::invokeMethod(action, "trigger");
    }
    QVariant js(const QString &expression) {
        QSignalSpy results(web(), &WebContent::scriptResult);
        const QString token = QStringLiteral("test/%1").arg(++m_script);
        web()->runScript(view(), QStringLiteral("JSON.stringify([%1])").arg(expression), token);
        QVariant result;
        const bool finished = QTest::qWaitFor([&] {
            for (const auto &args : results) {
                if (args[0].toString() == token) {
                    const auto json = QJsonDocument::fromJson(args[1].toString().toUtf8()).array();
                    if (!json.isEmpty()) result = json.at(0).toVariant();
                    return true;
                }
            }
            return false;
        }, 5000);
        if (!finished) QTest::qFail("Script result timed out", __FILE__, __LINE__);
        return result;
    }
    bool open(const QString &path) {
        for (int row = 0; row < browser()->rowCount(); ++row) {
            const QStringList pages = browser()->pages(row);
            const int position = int(pages.indexOf(path));
            if (position < 0) continue;
            browser()->open(row, position);
            if (!QTest::qWaitFor([&] {
                return page()->property("contentReady").toBool() && view()->property("url").toUrl() == browser()->document();
            }, 15000)) return false;
            web()->runScript(view(), m_probes, QStringLiteral("probes"));
            return QTest::qWaitFor([&] { return js(QStringLiteral("typeof caldProbe")).toString() == u"object"; }, 5000);
        }
        return false;
    }
    bool ready() const {
        return QTest::qWaitFor([&] { return page()->property("contentReady").toBool(); }, 15000);
    }

private Q_SLOTS:
    void initTestCase() {
        if (qEnvironmentVariable("CALD_TEST_CORPUS").isEmpty()) QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX");
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(qEnvironmentVariable("CALD_TEST_CORPUS"), qEnvironmentVariable("CALD_TEST_INDEX")));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QFile probes(QFINDTESTDATA("data/exercise-probes.js"));
        QVERIFY(probes.open(QIODevice::ReadOnly));
        m_probes = QString::fromUtf8(probes.readAll());
        QVERIFY(trigger("exercises"));
        QTRY_VERIFY(page() && page()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(browser()->isReady(), 10000);
        QVERIFY(ready());
        auto *audio = AudioPlayer::instance();
        QVERIFY(audio);
        audio->warmUp();
        audio->output()->setMuted(true);
    }

    void catalogAndMenus() {
        QCOMPARE(browser()->rowCount(), 123);
        QMap<QString, int> sections;
        for (int row = 0; row < browser()->rowCount(); ++row)
            ++sections[browser()->data(browser()->index(row), ExerciseBrowser::SectionRole).toString().section(QStringLiteral(" / "), 0, 0)];
        QCOMPARE(sections.value(QStringLiteral("Grammar")), 8);
        QCOMPARE(sections.value(QStringLiteral("Vocabulary")), 8);
        QCOMPARE(sections.value(QStringLiteral("Pictures")), 58);
        QCOMPARE(sections.value(QStringLiteral("Exam practice")), 49);
        const QQmlListReference commands(m_window->findChild<QObject *>(QStringLiteral("exerciseActions")), "children");
        QCOMPARE(commands.count(), 7);
        for (qsizetype i = 0; i < commands.count(); ++i) QVERIFY(!commands.at(i)->objectName().isEmpty());
        QVERIFY(noModalDialogs(m_window));
    }

    void textFamilies_data() {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("family");
        QTest::newRow("select") << QStringLiteral("gram/adjadv.txt/e00.html") << QStringLiteral("select");
        QTest::newRow("radio") << QStringLiteral("exam/FCE/FCread29.htm") << QStringLiteral("radio");
        QTest::newRow("multi") << QStringLiteral("exam/CAE/CAEread5.htm") << QStringLiteral("multi");
        QTest::newRow("type-in-alternate") << QStringLiteral("exam/CAE/CAEenu9.htm") << QStringLiteral("type");
    }
    void textFamilies() {
        QFETCH(QString, path);
        QFETCH(QString, family);
        QVERIFY2(open(path), qPrintable(path));
        QVERIFY2(browser()->errorMessage().isEmpty(), qPrintable(browser()->errorMessage()));
        QVERIFY(js(QStringLiteral("caldProbe.answer('%1')").arg(family)).toBool());
        QVERIFY(trigger("exerciseCheck"));
        QTRY_COMPARE(browser()->correct(), 1);
        QTRY_COMPARE(browser()->wrong(), 1);
        QVERIFY(trigger("exerciseShowAnswers"));
        QTRY_COMPARE(browser()->correct(), 0);
        QTRY_COMPARE(browser()->wrong(), 0);
        QVERIFY(trigger("exerciseClear"));
        QCOMPARE(js(QStringLiteral("JSON.parse(Exercises.state()).correct")).toInt(), 0);
        if (family == u"select") QVERIFY(js(QStringLiteral("[...document.querySelectorAll('select')].every(s=>s.selectedIndex===0)")).toBool());
        if (family == u"type") QVERIFY(js(QStringLiteral("[...document.querySelectorAll('input[logic=inputReceiver]')].every(i=>!i.value)")).toBool());
    }

    void picturesAndShowMe() {
        QVERIFY(open(QStringLiteral("pict/html/amounts of food.htm")));
        QTRY_VERIFY(js(QStringLiteral("caldProbe.pictureReady()")).toBool());
        QVERIFY(js(QStringLiteral("caldProbe.choosePicture()")).toBool());
        QTRY_VERIFY(browser()->selected());
        QVERIFY(trigger("exerciseShowMe"));
        QTRY_COMPARE(js(QStringLiteral("caldProbe.outlines()")).toInt(), 1);
        QVERIFY(trigger("exerciseShowMe"));
        QTRY_COMPARE(js(QStringLiteral("caldProbe.outlines()")).toInt(), 0);
        QVERIFY(js(QStringLiteral("caldProbe.guessPicture('60009')")).toBool());
        QTRY_COMPARE(browser()->wrong(), 1);
        QTRY_COMPARE(AudioPlayer::instance()->path(), QStringLiteral("uk/ukwr/ukwri/ukwriti004.mp3"));
        QVERIFY(js(QStringLiteral("caldProbe.guessPicture('96542')")).toBool());
        QTRY_COMPARE(browser()->correct(), 1);
        QTRY_VERIFY(!browser()->selected());
        QTRY_COMPARE(AudioPlayer::instance()->path(), QStringLiteral("uk/ukco/ukcor/ukcorps008.mp3"));
        QVERIFY(trigger("exerciseClear"));
        QTRY_COMPARE(browser()->correct(), 0);
        QTRY_COMPARE(browser()->wrong(), 0);
    }

    void moreHelpAndLookup() {
        QVERIFY(open(QStringLiteral("voc/adj.txt/e04.html")));
        QVERIFY(trigger("exerciseMore"));
        QVERIFY(ready());
        QVERIFY(browser()->document().path().endsWith(u"/voc/adj.txt/e00.html"));
        QVERIFY(trigger("exerciseHelp"));
        QTRY_VERIFY(m_window->findChild<QQuickItem *>(QStringLiteral("helpPage"))->isVisible());
        // Returning from help preserves the exercise and its browser.
        auto *stack = m_window->property("pageStack").value<QObject *>();
        auto *layers = stack->property("layers").value<QObject *>();
        QVERIFY(QMetaObject::invokeMethod(layers, "popCurrentItem"));
        QTRY_VERIFY(page()->isVisible());
        QVERIFY(ready());
        QVERIFY(web());
        QVERIFY(open(QStringLiteral("gram/adjadv.txt/e00.html")));
        QVERIFY(js(QStringLiteral("caldProbe.lookup()")).toBool());
        auto *entry = m_window->findChild<EntryController *>(QStringLiteral("entryController"));
        QTRY_VERIFY_WITH_TIMEOUT(entry->title() == u"dictionary" && !entry->isLoading(), 10000);
        QTRY_VERIFY(!web());
        QVERIFY(trigger("exercises"));
        QTRY_VERIFY(page()->isVisible());
        QVERIFY(ready());
    }

    void printTextAndPicture_data() {
        QTest::addColumn<QString>("path");
        QTest::newRow("text") << QStringLiteral("gram/adjadv.txt/e00.html");
        QTest::newRow("picture") << QStringLiteral("pict/html/amounts of food.htm");
    }
    void printTextAndPicture() {
        QFETCH(QString, path);
        QVERIFY(open(path));
        QTemporaryDir output;
        const QString file = output.filePath(QStringLiteral("exercise.pdf"));
        auto *printer = page()->findChild<WebPrinter *>(QStringLiteral("exercisePrinter"));
        QVERIFY(printer);
        QSignalSpy exported(printer, &WebPrinter::exported);
        printer->exportPdf(view(), browser()->title(), file);
        QTRY_VERIFY_WITH_TIMEOUT(!exported.isEmpty(), 15000);
        QVERIFY(exported[0][1].toBool());
        QPdfDocument pdf;
        QCOMPARE(pdf.load(file), QPdfDocument::Error::None);
        QVERIFY(pdf.pageCount() > 0);
        QVERIFY(!pdf.render(0, QSize(400, 500)).isNull());
        QString printedText;
        for (int page = 0; page < pdf.pageCount(); ++page) printedText += pdf.getAllText(page).text();
        if (browser()->isPicture()) {
            QVERIFY2(printedText.contains(QStringLiteral("Amounts of food")), qPrintable(printedText));
            QVERIFY2(printedText.contains(QStringLiteral("a pinch of salt")), qPrintable(printedText));
        } else {
            QVERIFY2(printedText.contains(QStringLiteral("Adjectives")), qPrintable(printedText));
        }
        const QUrl before = browser()->document();
        QVERIFY(trigger("exercisePrint"));
        QVERIFY(QTest::qWaitFor([] {
            const auto widgets = QApplication::topLevelWidgets();
            return std::any_of(widgets.cbegin(), widgets.cend(), [](QWidget *widget) {
                return widget->objectName() == u"exercisePrintPreview";
            });
        }, 15000));
        for (QWidget *widget : QApplication::topLevelWidgets()) if (widget->objectName() == u"exercisePrintPreview") widget->close();
        QCOMPARE(browser()->document(), before);
    }

    void everyReachablePage() {
        int count = 0;
        QMap<QString, int> families;
        for (int row = 0; row < browser()->rowCount(); ++row) {
            for (const QString &path : browser()->pages(row)) {
                QVERIFY2(open(path), qPrintable(path));
                QVERIFY2(browser()->errorMessage().isEmpty(), qPrintable(path + u' ' + browser()->errorMessage()));
                if (browser()->isPicture()) {
                    QVERIFY(js(QStringLiteral("caldProbe.pictureReady()")).toBool());
                    ++families[QStringLiteral("picture")];
                } else {
                    QVERIFY2(js(QStringLiteral("Exercise.aQuestions.length")).toInt() > 0, qPrintable(path));
                    for (const QString &family : js(QStringLiteral("[...new Set([...document.querySelectorAll('[logic$=Question]')].map(n=>n.getAttribute('logic')))].join(',')")).toString().split(u','))
                        ++families[family];
                }
                ++count;
            }
        }
        QCOMPARE(count, 262);
        QCOMPARE(families.value(QStringLiteral("selectBoxQuestion")), 134);
        QCOMPARE(families.value(QStringLiteral("typeInQuestion")), 57);
        QCOMPARE(families.value(QStringLiteral("picture")), 58);
        QCOMPARE(families.value(QStringLiteral("radioQuestion")), 16);
        QCOMPARE(families.value(QStringLiteral("multiQuestion")), 4);
    }

    void unsupportedTypesAreReported() {
        QVERIFY(open(QStringLiteral("gram/adjadv.txt/e00.html")));
        const int before = js(QStringLiteral("Exercise.aQuestions.length")).toInt();
        QVERIFY(js(QStringLiteral("(()=>{const n=document.createElement('span');n.setAttribute('logic','anagramQuestion');"
            "document.body.appendChild(n);Exercise.visit(n,'anagramQuestion',document);return true;})()")).toBool());
        QTRY_VERIFY(browser()->errorMessage().contains(QStringLiteral("unsupported interaction type anagramQuestion")));
        QCOMPARE(js(QStringLiteral("Exercise.aQuestions.length")).toInt(), before);
        QVERIFY(noModalDialogs(m_window));
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config, data, cache;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    qputenv("XDG_CACHE_HOME", cache.path().toLocal8Bit());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    ExercisePageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_exercisepage.moc"
