#pragma once

#include <QObject>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <QWebEngineNavigationRequest>
#include <QtWebEngineQuick/QQuickWebEngineProfile>
class QWebEngineUrlRequestInterceptor;
class QWebEngineUrlSchemeHandler;

/*
 * Web content for help and exercises, the two places that need a browser
 * engine. Each instance owns an off-the-record profile whose only transport
 * is the cald: scheme:
 *
 *   cald://help/<path>            original help topic (help.skn)
 *   cald://native/<topic>.html    native help page
 *   cald://exercise/<path>        original exercise page, adapted
 *   cald://chrome/<package>/<f>   original chrome resource (cald3, plugs)
 *   cald://asset/<name>           application script (exercise shim, selection)
 *
 * A request interceptor blocks every other scheme (file, data, http, https,
 * ws, ...). Nothing here exists until a help or exercise page is created, so
 * no web engine process starts before then.
 */
class WebContent : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickWebEngineProfile *profile READ profile CONSTANT FINAL)

public:
    explicit WebContent(QObject *parent = nullptr);
    ~WebContent() override;

    QQuickWebEngineProfile *profile() const
    {
        return m_profile;
    }

    // Whether a navigation may load in the view. Dictionary links (cald:
    // actions) are passed on as actionRequested and not loaded.
    Q_INVOKABLE bool acceptNavigation(const QUrl &url, bool mainFrame, bool allowExercises);
    // Accepts or rejects a view's navigation request by acceptNavigation().
    Q_INVOKABLE void handleNavigation(QWebEngineNavigationRequest *request, bool allowExercises);
    // Asynchronous script results as strings, without untyped QML callbacks.
    Q_INVOKABLE void runScript(QObject *view, const QString &script, const QString &token);
    Q_INVOKABLE void deliverScriptResult(const QString &token, const QString &result);

    // Registers the cald: scheme with the web engine; before the
    // application object exists.
    static void registerScheme();
    // Requests the interceptor blocked (tests).
    QStringList blockedRequests() const;

Q_SIGNALS:
    // A cald://action/<name>?... link: lookup, help.
    void actionRequested(const QString &action, const QString &argument);
    void scriptResult(const QString &token, const QString &result);

private:
    QQuickWebEngineProfile *m_profile = nullptr;
    QWebEngineUrlSchemeHandler *m_handler = nullptr;
    QWebEngineUrlRequestInterceptor *m_interceptor = nullptr;
};
