#include "activation.h"
#include "desktopcontrol.h"
#include <KDBusService>
#include <QCommandLineParser>

namespace cald::app {
Activation::Activation(KDBusService &service, QObject *parent) : QObject(parent)
{
    connect(&service, &KDBusService::activateRequested, this, [this, &service](const QStringList &arguments) {
        service.setExitValue(request(arguments) ? 0 : 64);
    });
    connect(&service, &KDBusService::activateActionRequested, this, [this](const QString &action) {
        QStringList args{QStringLiteral("cald")};
        if (action == u"QUICKfind") args << QStringLiteral("--quickfind");
        else if (action == u"Clipboard") args << QStringLiteral("--clipboard");
        else return;
        request(args);
    });
}

bool Activation::request(const QStringList &arguments)
{
    QCommandLineParser parser;
    addActivationOptions(parser);
    const QStringList args = arguments.isEmpty() ? QStringList{QStringLiteral("cald")} : arguments;
    if (!parser.parse(args) || !parser.positionalArguments().isEmpty()
        || (parser.isSet(QStringLiteral("clipboard")) && parser.isSet(QStringLiteral("lookup")))) return false;
    if (!m_desktop) { m_pending = args; return true; }
    const QString text = parser.isSet(QStringLiteral("lookup")) ? parser.value(QStringLiteral("lookup")) : QString();
    m_desktop->activate(text, parser.isSet(QStringLiteral("clipboard")), parser.isSet(QStringLiteral("quickfind")));
    return true;
}

void Activation::setDesktop(DesktopControl *desktop)
{
    m_desktop = desktop;
    if (!m_pending.isEmpty()) {
        const auto pending = std::exchange(m_pending, {});
        request(pending);
    }
}
}
