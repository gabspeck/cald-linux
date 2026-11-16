#include <QDir>
#include <QDesktopServices>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <unistd.h>

#include "application.h"
#include "corpus.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "helpbrowser.h"
#include "nomodal.h"
#include "webcontent.h"

namespace {

// Child processes of this one that are web engine processes.
int webEngineChildren()
{
    int count = 0;
    const QString self = QString::number(getpid());
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
        if (!stat.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QString line = QString::fromLatin1(stat.readAll());
        const qsizetype close = line.lastIndexOf(u')');
        const QString name = line.mid(line.indexOf(u'(') + 1, close - line.indexOf(u'(') - 1);
        const QStringList fields = line.mid(close + 2).split(u' ');
        if (fields.size() > 1 && fields.at(1) == self && name.startsWith(QStringLiteral("QtWebEngine"))) {
            ++count;
        }
    }
    return count;
}

}

// Help and the web content it runs in, against the full corpus.
class HelpPageTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QList<QUrl> m_externalLinks;

public:
    Q_INVOKABLE void openExternalLink(const QUrl &url)
    {
        m_externalLinks.append(url);
    }

private:

    QQuickItem *page() const
    {
        return m_window->findChild<QQuickItem *>(QStringLiteral("helpPage"));
    }
    HelpBrowser *contents() const
    {
        return page()->property("contents").value<HelpBrowser *>();
    }
    // Shows a topic and waits until it has loaded.
    bool show(const QUrl &url)
    {
        const int failures = page()->property("failedLoads").toInt();
        page()->setProperty("requested", url);
        return QTest::qWaitFor([&] {
            return (page()->property("loadedUrl").toUrl() == url && !page()->property("loading").toBool())
                || page()->property("failedLoads").toInt() > failures;
        }, 10000) && page()->property("failedLoads").toInt() == failures;
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for help scenarios");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    // No web engine process exists until help is opened.
    void noWebEngineBeforeHelp()
    {
        QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("run")));
        auto *entry = m_window->findChild<EntryController *>(QStringLiteral("entryController"));
        QTRY_VERIFY_WITH_TIMEOUT(entry->title() == u"run" && !entry->isLoading(), 10000);
        QMetaObject::invokeMethod(m_window, "showThesaurus", Q_ARG(QString, QStringLiteral("KJA")), Q_ARG(QStringList, {}));
        QTest::qWait(500);
        QCOMPARE(webEngineChildren(), 0);
        QVERIFY(!page());

        QObject *action = m_window->findChild<QObject *>(QStringLiteral("help"));
        QVERIFY(action && action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(page() && page()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(webEngineChildren() > 0, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(page()->property("shown").toUrl() == HelpBrowser::topic(QString()) && !page()->property("loading").toBool(), 15000);
        QVERIFY(noModalDialogs(m_window));
    }

    // Every topic of the contents, original and native, opens.
    void everyTopicOpens()
    {
        QTRY_VERIFY_WITH_TIMEOUT(contents()->isReady(), 10000);
        const QList<QUrl> topics = contents()->topics();
        QCOMPARE(topics.size(), 69); // 63 source topics and six native topics
        for (const QUrl &topic : topics) {
            QVERIFY2(show(topic), qPrintable(topic.toString() + u' ' + page()->property("lastFailed").toUrl().toString()));
        }
    }

    void searchesTopicTextWithAllWords()
    {
        QObject *field = page()->findChild<QObject *>(QStringLiteral("helpFilter"));
        QVERIFY(field);
        QVERIFY(field->setProperty("text", QStringLiteral("PERSONAL.SQLITE xdg_cache_home")));
        QTRY_COMPARE(contents()->rowCount(), 2); // book and Linux topic
        QCOMPARE(contents()->urlAt(1), HelpBrowser::topic(QStringLiteral("linux")));
        QVERIFY(field->setProperty("text", QStringLiteral("personal.sqlite missing-no-such-word")));
        QTRY_COMPARE(contents()->rowCount(), 0);
        QVERIFY(field->setProperty("text", QString()));
        QTRY_COMPARE(contents()->topicCount(), 69);
        QVERIFY(contents()->rowCount() > 69);
    }

    void localLinksAndImagesResolve()
    {
        const auto corpus = m_dictionary->sharedCorpus();
        const QRegularExpression scripts(QStringLiteral("<script\\b.*?</script>"),
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
        const QRegularExpression attributes(QStringLiteral("(?:href|src)\\s*=\\s*[\"']([^\"']+)[\"']"),
            QRegularExpression::CaseInsensitiveOption);
        int checked = 0;
        for (const QUrl &topic : contents()->topics()) {
            QString html;
            if (topic.host() == u"native") {
                QFile file(QStringLiteral(":/assets/help") + topic.path());
                QVERIFY(file.open(QIODevice::ReadOnly));
                html = QString::fromUtf8(file.readAll());
                QVERIFY(!html.contains(QStringLiteral("cald-native")));
                QVERIFY(!html.contains(QStringLiteral("Import original profile")));
                html.replace(QStringLiteral("cald://content/help?path="), QStringLiteral("cald://help/"));
                html.replace(QRegularExpression(QStringLiteral("cald://action/help\\?topic=([a-z]+)")), QStringLiteral("cald://native/\\1.html"));
            } else {
                html = QString::fromLatin1(corpus->read(QStringLiteral("help"), topic.path().mid(1)));
            }
            html.remove(scripts);
            for (const auto &match : attributes.globalMatch(html)) {
                const QUrl target = topic.resolved(QUrl(match.captured(1).replace(QStringLiteral("&amp;"), QStringLiteral("&"))));
                if (target.scheme() != u"cald") {
                    continue;
                }
                if (target.host() == u"help") {
                    QVERIFY2(corpus->find(QStringLiteral("help"), target.path().mid(1)) >= 0, qPrintable(target.toString()));
                } else if (target.host() == u"native") {
                    QVERIFY2(QFile::exists(QStringLiteral(":/assets/help") + target.path()), qPrintable(target.toString()));
                } else {
                    QFAIL(qPrintable(target.toString()));
                }
                ++checked;
            }
        }
        QVERIFY(checked > 100);
    }

    void clickedLinksNavigateAndOpenExternalBrowser()
    {
        QVERIFY(show(HelpBrowser::topic(QStringLiteral("linux"))));
        QObject *view = page()->findChild<QObject *>(QStringLiteral("helpView"));
        QVERIFY(view);
        // Use script only to drive the native topic's real anchors. Normal
        // help rendering keeps original RoboHelp scripts disabled.
        QObject *settings = view->property("settings").value<QObject *>();
        QVERIFY(settings && settings->setProperty("javascriptEnabled", true));
        const auto restore = qScopeGuard([settings] {
            settings->setProperty("javascriptEnabled", false);
            QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
        });
        page()->setProperty("loadedUrl", QUrl());
        QVERIFY(QMetaObject::invokeMethod(view, "reload"));
        QTRY_COMPARE(page()->property("loadedUrl").toUrl(), HelpBrowser::topic(QStringLiteral("linux")));
        QVERIFY(QMetaObject::invokeMethod(view, "runJavaScript", Q_ARG(QString,
            QStringLiteral("document.querySelector('a[href*=keyboard]').click()"))));
        QTRY_COMPARE(page()->property("loadedUrl").toUrl(), HelpBrowser::topic(QStringLiteral("keyboard")));
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "openExternalLink");
        const bool invoked = QMetaObject::invokeMethod(view, "runJavaScript", Q_ARG(QString,
            QStringLiteral("var link=document.createElement('a');link.href='https://example.com/acknowledgement';document.body.appendChild(link);link.click()")));
        const bool opened = QTest::qWaitFor([this] { return !m_externalLinks.isEmpty(); }, 5000);
        QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
        QVERIFY(invoked);
        QVERIFY(opened);
        QCOMPARE(m_externalLinks.back(), QUrl(QStringLiteral("https://example.com/acknowledgement")));
        QCOMPARE(page()->property("shown").toUrl(), HelpBrowser::topic(QStringLiteral("keyboard")));
        settings->setProperty("javascriptEnabled", false);
    }

    // Links between topics work, Back and Forward follow them, and a
    // page's help route opens its topic.
    void navigation()
    {
        QVERIFY(show(HelpBrowser::topic(QStringLiteral("linux"))));
        QVERIFY(show(HelpBrowser::topic(QStringLiteral("smart"))));
        QTRY_VERIFY(page()->property("canGoBack").toBool());
        QVERIFY(QMetaObject::invokeMethod(page()->findChild<QObject *>(QStringLiteral("helpBack")), "trigger"));
        QTRY_COMPARE(page()->property("shown").toUrl(), HelpBrowser::topic(QStringLiteral("linux")));
        QVERIFY(QMetaObject::invokeMethod(page()->findChild<QObject *>(QStringLiteral("helpForward")), "trigger"));
        QTRY_COMPARE(page()->property("shown").toUrl(), HelpBrowser::topic(QStringLiteral("smart")));
        // The colour key and the Help menu's other routes.
        QMetaObject::invokeMethod(m_window->findChild<QObject *>(QStringLiteral("colourKey")), "trigger");
        QTRY_COMPARE(page()->property("shown").toUrl(), HelpBrowser::topic(QStringLiteral("colours")));
    }

    // Requests for anything but the cald: scheme are blocked.
    void otherSchemesAreBlocked()
    {
        QQmlComponent component(m_engine.get());
        component.setData(R"(
            import QtQuick
            import QtWebEngine
            import io.gabriels.cald3.services
            Window {
                width: 400; height: 300; visible: true
                property alias web: content
                property alias view: probe
                WebContent { id: content }
                WebEngineView {
                    id: probe
                    anchors.fill: parent
                    profile: content.profile
                }
            })", QUrl());
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *web = root->property("web").value<WebContent *>();
        QVERIFY(web->profile()->isOffTheRecord());
        QObject *view = root->property("view").value<QObject *>();
        // Navigate directly: loadHtml itself uses a blocked data: URL, so
        // a test that injects HTML would never issue its subrequests.
        for (const QString &target : {QStringLiteral("http://127.0.0.1:19761/"), QStringLiteral("https://127.0.0.1:19761/"),
                                      QStringLiteral("file:///etc/hostname"), QStringLiteral("data:text/html,blocked")}) {
            QVERIFY(view->setProperty("url", QUrl(target)));
            QTRY_VERIFY_WITH_TIMEOUT(web->blockedRequests().contains(target), 5000);
        }
        // data: and other external navigations are refused before loading.
        QVERIFY(!web->acceptNavigation(QUrl(QStringLiteral("data:text/html,<p>x</p>")), true, false));
        QVERIFY(!web->acceptNavigation(QUrl(QStringLiteral("https://example.com/")), true, false));
        QVERIFY(!web->acceptNavigation(QUrl(QStringLiteral("file:///etc/passwd")), true, false));
        QVERIFY(!web->acceptNavigation(QUrl(QStringLiteral("cald://asset/selection.js")), true, false));
        QVERIFY(web->acceptNavigation(QUrl(QStringLiteral("cald://help/welcome.htm")), true, false));
        QVERIFY(!web->acceptNavigation(QUrl(QStringLiteral("cald://exercise/x.htm")), true, false));
        QVERIFY(web->acceptNavigation(QUrl(QStringLiteral("cald://exercise/x.htm")), true, true));
    }

    // The served pages enforce a CSP as well: WebSockets and data: URLs
    // must be refused even if they bypass request interception.
    void servedContentBlocksExternalTransports()
    {
        QQmlComponent component(m_engine.get());
        component.loadUrl(QUrl::fromLocalFile(QFINDTESTDATA("data/WebContainmentProbe.qml")));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QObject *view = root->property("view").value<QObject *>();
        QTRY_VERIFY_WITH_TIMEOUT(view->property("title").toString().contains(QStringLiteral("wss://127.0.0.1:9/")), 15000);
        const QString violations = view->property("title").toString();
        QVERIFY2(violations.contains(QStringLiteral("ws://127.0.0.1:9/")), qPrintable(violations));
        QVERIFY(violations.contains(QStringLiteral("http://127.0.0.1:9/x.png")));
        QVERIFY(violations.contains(QStringLiteral("https://127.0.0.1:9/x.png")));
        QVERIFY(violations.contains(QStringLiteral("|data")));
        QVERIFY(violations.contains(QStringLiteral("|file")));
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
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    HelpPageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_helppage.moc"
