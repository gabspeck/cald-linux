#pragma once

#include <QString>
#include <QStringList>

namespace oed2tool {

// Values of the command-line options the OED2 commands read.
struct Options {
    QString oed;        // --oed
    QString block;      // --block
    QString record;     // --record
    QString words;      // --words A:B
    QString report;     // --report
    QString output;     // --output
    QString index;      // --index
    bool fullText = false; // --full-text
    bool render = false;   // --render
    bool unicode = false;
    bool force = false; // --force
};

// True for the commands this unit handles (they need no CALD3 corpus).
bool handles(const QString &command);

// Runs the OED2 commands. Exit statuses follow sysexits: 0 ok, 1 validation
// errors, 64 usage, 66 no OED2 source, 73 cannot create; unreadable data
// throws CorpusError (65 in main) and index failures IndexError (73).
int run(const QStringList &arguments, const Options &options);

}
