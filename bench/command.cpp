#include "command.h"

#include <KDBusService>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QTextStream>

#include "activation.h"
#include "application.h"
#include "desktopcontrol.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entryview.h"
#include "framemeter.h"
#include "system.h"

namespace bench {
int runCommandChild(const QString &corpus, const QString &index, int samples)
{
    // Called inside dbus-run-session; never activate a user's dictionary.
    KDBusService service(KDBusService::Unique);
    cald::app::Activation activation(service);
    Dictionary dictionary(nullptr);
    if (!dictionary.openCorpusWithIndex(corpus, index)) return 3;
    QQmlApplicationEngine engine;
    auto *window = cald::app::loadMainWindow(engine);
    if (!window) return 4;
    auto *desktop = window->findChild<DesktopControl *>(QStringLiteral("desktopControl"));
    auto *controller = window->findChild<EntryController *>(QStringLiteral("entryController"));
    auto *view = window->findChild<EntryView *>(QStringLiteral("entryView"));
    if (!desktop || !controller || !view) return 5;
    activation.setDesktop(desktop);
    FrameMeter meter(window);
    if (meter.waitForFrameShowing([&] { return window->isExposed() && dictionary.isReady(); }) < 0) return 6;
    QJsonArray measurements;
    const QStringList queries{QStringLiteral("cat"), QStringLiteral("dictionary"), QStringLiteral("get"), QStringLiteral("set"), QStringLiteral("dog")};
    for (int i = 0; i < samples; ++i) {
        const QString query = queries.at(i % queries.size());
        QProcess client;
        const qint64 started = bootTimeNs();
        client.start(QStringLiteral(CALD_EXECUTABLE), {QStringLiteral("--lookup"), query});
        const qint64 shown = meter.waitForFrameShowing([&] {
            return controller->title() == query && !controller->isLoading() && view->entryId() == controller->entryId();
        }, 15000);
        if (shown < 0 || (client.state() != QProcess::NotRunning && !client.waitForFinished(5000)) || client.exitCode() != 0) return 7;
        measurements.append(double(shown - started) / 1e6);
    }
    QTextStream(stdout) << QJsonDocument(QJsonObject{{QStringLiteral("command_ms"), measurements}}).toJson(QJsonDocument::Compact) << '\n';
    return 0;
}
}
