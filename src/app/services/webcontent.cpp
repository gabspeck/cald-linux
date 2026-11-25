#include "webcontent.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QRegularExpression>
#include <QFile>
#include <QMimeDatabase>
#include <QPointer>
#include <QQmlEngine>
#include <QThreadPool>
#include <QUrlQuery>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>
#include <QWebEngineUrlSchemeHandler>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <mutex>

#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"
#include "exercises.h"
#include "residentmemory.h"
#include "virtualfiles.h"

namespace {

const QStringList &assetNames()
{
    static const QStringList names{QStringLiteral("exercise-shim.js"), QStringLiteral("selection.js")};
    return names;
}

const QStringList &nativeTopics()
{
    static const QStringList topics{QStringLiteral("linux"), QStringLiteral("keyboard"), QStringLiteral("desktop"), QStringLiteral("pronunciation"),
                                    QStringLiteral("recovery"), QStringLiteral("colours")};
    return topics;
}

QByteArray chromeLinks(QByteArray payload)
{
    return payload.replace("chrome://cald3/", "cald://chrome/cald3/").replace("chrome://plugs/", "cald://chrome/plugs/");
}

// A native help page in a minimal document; its links use the hosts above.
QByteArray nativePage(const QString &topic)
{
    QFile file(QStringLiteral(":/assets/help/") + topic + QStringLiteral(".html"));
    if (!file.open(QIODevice::ReadOnly)) {
        throw cald::CorpusError(QStringLiteral("Unknown help topic %1").arg(topic));
    }
    QString body = QString::fromUtf8(file.readAll());
    body.replace(QStringLiteral("cald://content/help?path="), QStringLiteral("cald://help/"));
    static const QRegularExpression native(QStringLiteral(R"re(cald://action/help\?topic=([a-z]+))re"));
    body.replace(native, QStringLiteral("cald://native/\\1.html"));
    return QStringLiteral("<!doctype html><html><head><meta charset=\"utf-8\"><link rel=\"stylesheet\" href=\"cald://help/default_ns.css\">"
                          "<style>body{font-family:sans-serif;margin:1em 1.5em;max-width:45em;line-height:1.4}code{white-space:nowrap}</style>"
                          "</head><body>%1</body></html>")
        .arg(body)
        .toUtf8();
}

// Serves a cald: URL, or throws CorpusError for anything malformed or absent.
std::pair<QByteArray, QByteArray> resource(const cald::Corpus &corpus, const QUrl &url)
{
    if (url.scheme() != u"cald" || !url.userInfo().isEmpty() || url.port() != -1 || url.hasQuery()) {
        throw cald::CorpusError(QStringLiteral("Invalid local resource URL"));
    }
    const QString host = url.host();
    const QString path = url.path(QUrl::FullyDecoded).mid(1);
    QByteArray payload;
    QString name = path;
    if (host == u"asset") {
        if (!assetNames().contains(path)) {
            throw cald::CorpusError(QStringLiteral("Unknown application asset"));
        }
        QFile file(QStringLiteral(":/assets/") + path);
        if (!file.open(QIODevice::ReadOnly)) {
            throw cald::CorpusError(QStringLiteral("Missing application asset %1").arg(path));
        }
        payload = file.readAll();
    } else if (host == u"native") {
        const QString topic = path.section(u'.', 0, 0);
        if (!nativeTopics().contains(topic) || path != topic + QStringLiteral(".html")) {
            throw cald::CorpusError(QStringLiteral("Unknown help topic"));
        }
        payload = nativePage(topic);
    } else if (host == u"help") {
        name = cald::cleanPath(path);
        payload = corpus.read(QStringLiteral("help"), name);
    } else if (host == u"exercise") {
        name = cald::cleanPath(path);
        payload = corpus.read(QStringLiteral("exercises"), name);
        if (name.endsWith(u".htm", Qt::CaseInsensitive) || name.endsWith(u".html", Qt::CaseInsensitive)) {
            payload = cald::adaptExercisePage(payload);
        }
    } else if (host == u"chrome") {
        const QString package = path.section(u'/', 0, 0);
        const QString member = path.section(u'/', 1);
        if (package != u"cald3" && package != u"plugs") {
            throw cald::CorpusError(QStringLiteral("Invalid chrome resource request"));
        }
        payload = corpus.chromeMember(package, member);
        if (member.endsWith(u".js", Qt::CaseInsensitive) || member.endsWith(u".css", Qt::CaseInsensitive)) {
            // Scripts and styles build chrome:// URLs (marker images, backgrounds).
            payload = chromeLinks(payload);
        }
        if (package == u"cald3" && member == u"content/js/exercise.js") {
            payload = cald::adaptExerciseEngine(payload);
        }
    } else {
        throw cald::CorpusError(QStringLiteral("Unknown resource host"));
    }
    QByteArray mime = QMimeDatabase().mimeTypeForFile(name, QMimeDatabase::MatchExtension).name().toLatin1();
    if (name.endsWith(u".js")) {
        mime = "text/javascript";
    } else if (host == u"native" || (host == u"exercise" && mime.startsWith("text/html"))) {
        mime = "text/html;charset=utf-8";
    }
    return {payload, mime};
}

class Handler final : public QWebEngineUrlSchemeHandler
{
public:
    using QWebEngineUrlSchemeHandler::QWebEngineUrlSchemeHandler;

    void requestStarted(QWebEngineUrlRequestJob *job) override
    {
        Dictionary *dictionary = Dictionary::instance();
        const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
        if (!corpus) {
            job->fail(QWebEngineUrlRequestJob::UrlNotFound);
            return;
        }
        // Reading may decompress; it runs on the thread pool, and the reply
        // goes back to the job on the interface thread if it still exists.
        QPointer<QWebEngineUrlRequestJob> pending(job);
        const QUrl url = job->requestUrl();
        QThreadPool::globalInstance()->start([pending, corpus, url] {
            std::pair<QByteArray, QByteArray> reply;
            bool failed = false;
            try {
                reply = resource(*corpus, url);
            } catch (const cald::CorpusError &) {
                failed = true;
            }
            QMetaObject::invokeMethod(QCoreApplication::instance(), [pending, reply, failed] {
                if (!pending) {
                    return;
                }
                if (failed) {
                    pending->fail(QWebEngineUrlRequestJob::UrlNotFound);
                    return;
                }
                auto *buffer = new QBuffer(pending);
                buffer->setData(reply.first);
                buffer->open(QIODevice::ReadOnly);
                // A policy on every response also covers transports which do
                // not pass through the URL request interceptor, and data:
                // subresources. The adapted exercise engine and shim use
                // external cald: scripts under the same policy.
                pending->setAdditionalResponseHeaders({{"Content-Security-Policy", cald::exercisePolicy().toUtf8()}});
                pending->reply(reply.second, buffer);
            }, Qt::QueuedConnection);
        });
    }
};

class Interceptor final : public QWebEngineUrlRequestInterceptor
{
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;

    void interceptRequest(QWebEngineUrlRequestInfo &info) override
    {
        // Every document and subresource comes from the cald: scheme; file,
        // data, HTTP and WebSocket requests are never content transports.
        const QUrl url = info.requestUrl();
        if (url.scheme() != u"cald") {
            info.block(true);
            std::lock_guard lock(m_mutex);
            if (m_blocked.size() < 200) {
                m_blocked.append(url.toString(QUrl::RemoveUserInfo).left(200));
            }
        }
    }

    QStringList blocked() const
    {
        std::lock_guard lock(m_mutex);
        return m_blocked;
    }

private:
    mutable std::mutex m_mutex;
    QStringList m_blocked;
};

}

void WebContent::registerScheme()
{
    if (QWebEngineUrlScheme::schemeByName("cald").name().isEmpty()) {
        QWebEngineUrlScheme scheme("cald");
        scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
        scheme.setFlags(QWebEngineUrlScheme::SecureScheme | QWebEngineUrlScheme::LocalAccessAllowed);
        QWebEngineUrlScheme::registerScheme(scheme);
    }
}

WebContent::WebContent(QObject *parent)
    : QObject(parent)
    , m_profile(new QQuickWebEngineProfile(this)) // no storage name: off the record
{
    m_handler = new Handler(this);
    m_interceptor = new Interceptor(this);
    m_profile->installUrlSchemeHandler("cald", m_handler);
    m_profile->setUrlRequestInterceptor(m_interceptor);
    m_profile->setHttpCacheType(QQuickWebEngineProfile::MemoryHttpCache);
    m_profile->setPersistentCookiesPolicy(QQuickWebEngineProfile::NoPersistentCookies);
}

WebContent::~WebContent()
{
    m_profile->setUrlRequestInterceptor(nullptr);
    m_profile->removeAllUrlSchemeHandlers();
    // Help or an exercise closed: the web engine leaves freed heap behind.
    cald::releaseIdleMemoryLater();
}

QStringList WebContent::blockedRequests() const
{
    return static_cast<Interceptor *>(m_interceptor)->blocked();
}

void WebContent::runScript(QObject *view, const QString &script, const QString &token)
{
    if (!view) return;
    auto *engine = qmlEngine(view);
    if (!engine) return;
    QJSValue factory = engine->evaluate(QStringLiteral(
        "(function(receiver,token){return function(value){try{receiver.deliverScriptResult(token,"
        "typeof value==='string'?value:'');}catch(e){}};})"));
    const QJSValue callback = factory.call({engine->newQObject(this), QJSValue(token)});
    QMetaObject::invokeMethod(view, "runJavaScript", Q_ARG(QString, script), Q_ARG(QJSValue, callback));
}

void WebContent::deliverScriptResult(const QString &token, const QString &result)
{
    Q_EMIT scriptResult(token, result);
}

void WebContent::handleNavigation(QWebEngineNavigationRequest *request, bool allowExercises)
{
    if (!request) {
        return;
    }
    // External addresses in acknowledgements leave the dictionary only
    // after a link click. Redirects and subresource requests stay blocked.
    const QUrl url = request->url();
    if (request->isMainFrame() && request->navigationType() == QWebEngineNavigationRequest::LinkClickedNavigation
        && (url.scheme() == u"http" || url.scheme() == u"https")) {
        request->reject();
        QDesktopServices::openUrl(url);
        return;
    }
    if (acceptNavigation(request->url(), request->isMainFrame(), allowExercises)) {
        request->accept();
    } else {
        request->reject();
    }
}

bool WebContent::acceptNavigation(const QUrl &url, bool mainFrame, bool allowExercises)
{
    if (url.toString() == u"about:blank") {
        return true;
    }
    if (url.scheme() != u"cald") {
        return false; // external navigation is unavailable in dictionary content
    }
    const QString host = url.host();
    if (host == u"action") {
        const QString action = url.path().mid(1);
        const QUrlQuery query(url);
        if (action == u"lookup") {
            const QString text = query.queryItemValue(QStringLiteral("text"), QUrl::FullyDecoded).trimmed();
            if (!text.isEmpty() && text.size() <= 256) {
                Q_EMIT actionRequested(action, text);
            }
        } else if (action == u"help") {
            Q_EMIT actionRequested(action, query.queryItemValue(QStringLiteral("topic")));
        }
        return false;
    }
    if (host == u"help" || host == u"native") {
        return !allowExercises || !mainFrame;
    }
    if (host == u"exercise") {
        return allowExercises || !mainFrame;
    }
    // Scripts, styles and images are subresources, never pages.
    return !mainFrame;
}
