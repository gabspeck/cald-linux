#include <KDBusService>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <vector>
#include <unistd.h>

#include "activation.h"
#include "cald3config.h"

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("cald3"));
    app.setApplicationVersion(QStringLiteral(CALD3_VERSION_STRING));
    QStringList domain = QStringLiteral(CALD3_APP_ID).split(u'.');
    domain.removeLast();
    std::reverse(domain.begin(), domain.end());
    app.setOrganizationDomain(domain.join(u'.'));
    QCommandLineParser parser;
    cald::app::addActivationOptions(parser);
    parser.process(app);
    if (!parser.positionalArguments().isEmpty() || (parser.isSet(QStringLiteral("clipboard")) && parser.isSet(QStringLiteral("lookup")))) {
        QTextStream(stderr) << "Use either --lookup TEXT or --clipboard, with optional --quickfind.\n";
        return 64;
    }
    // QtCore and KDBusService can forward without loading a GUI platform,
    // font database, QML engine, appearance settings or multimedia backend.
    const auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered(QStringLiteral(CALD3_APP_ID))) {
        KDBusService service(KDBusService::Unique);
        // The owner disappeared between discovery and activation. Hand the
        // unique name back and let the GUI repeat the race-safe check.
        service.unregister();
    }
    const QDir directory(QCoreApplication::applicationDirPath());
    QString executable = directory.filePath(QStringLiteral(CALD_GUI_RELATIVE_PATH));
    if (!QFileInfo::exists(executable)) executable = directory.filePath(QStringLiteral("cald-gui")); // build tree
    QList<QByteArray> encoded;
    encoded.append(QFile::encodeName(executable));
    for (const auto &argument : app.arguments().mid(1)) encoded.append(argument.toLocal8Bit());
    std::vector<char *> arguments;
    for (auto &argument : encoded) arguments.push_back(argument.data());
    arguments.push_back(nullptr);
    execv(encoded.first().constData(), arguments.data());
    QTextStream(stderr) << "Could not start " << executable << ": " << QString::fromLocal8Bit(strerror(errno)) << '\n';
    return 71;
}
