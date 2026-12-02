#include "activation.h"
#include <QCommandLineParser>

namespace cald::app {
void addActivationOptions(QCommandLineParser &parser)
{
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions({
        {QStringLiteral("corpus"), QStringLiteral("The original CALD3 folder"), QStringLiteral("dir")},
        {QStringLiteral("oed"), QStringLiteral("The OED2 disc image, mounted disc or OED2.DAT, active for this run"), QStringLiteral("path")},
        {QStringLiteral("lookup"), QStringLiteral("Look up a word or phrase"), QStringLiteral("text")},
        {QStringLiteral("clipboard"), QStringLiteral("Look up the clipboard (only when explicitly invoked)")},
        {QStringLiteral("quickfind"), QStringLiteral("Show the compact QUICKfind window")}
    });
}
}
