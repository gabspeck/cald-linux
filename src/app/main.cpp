#include <QCommandLineParser>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <KDBusService>

#include "application.h"
#include "cald3settings.h"
#include "dictionary.h"
#include "desktopcontrol.h"
#include "activation.h"

int main(int argc, char *argv[])
{
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupIdentity(app);

    QCommandLineParser parser;
    cald::app::addActivationOptions(parser);
    parser.process(app);
    KDBusService service(KDBusService::Unique);
    cald::app::Activation activation(service);
    if (!activation.request(app.arguments())) return 64;
    cald::app::setupApplication(app);

    // The dictionary exists before QML, which reaches it as a singleton.
    Dictionary dictionary(nullptr);
    cald::app::openDictionaries(dictionary, parser.value(QStringLiteral("corpus")), parser.value(QStringLiteral("oed")));

    QQmlApplicationEngine engine;
    auto *window = cald::app::loadMainWindow(engine);
    if (!window) {
        return 1;
    }
    activation.setDesktop(window->findChild<DesktopControl *>(QStringLiteral("desktopControl")));
    return app.exec();
}
