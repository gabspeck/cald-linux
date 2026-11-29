#pragma once

#include <QString>

#include <memory>

#include "mappedfile.h"

namespace cald {

/*
 * Where the OED2 data file is: inside an ISO 9660 disc image, in a folder (a
 * mounted disc), or a path to the file itself. Nothing is extracted or
 * written; the data is read from its place in the image or folder.
 */
struct Oed2Location {
    enum class Form { DiscImage, Folder, DataFile };
    Form form = Form::DataFile;
    QString path;     // canonical file to map: the image or the data file
    qint64 offset = 0; // of the data file inside `path`
    qint64 size = 0;
    QString label;    // names the data file in messages, e.g. "OED2.DAT in /x/oed.iso"
};

// Resolves `path` to the OED2 data file, or throws CorpusError naming what is
// missing. A folder must hold OED2.DAT (any case, as Linux mounts of the disc
// show it in lower case) resolving inside the folder; an ISO 9660 image must
// hold OED2.DAT in its root directory as one extent inside the image. Any
// other regular file is taken as the data file itself; its header is checked
// when it is opened.
Oed2Location locateOed2(const QString &path);

// Maps the located data file read-only.
std::shared_ptr<const MappedRegion> mapOed2(const Oed2Location &location);

struct Oed2Discovery {
    enum class Source { Explicit, Environment, Saved, None };
    Source source = Source::None;
    Oed2Location location; // valid when `problem` is empty and source != None
    QString problem;       // why a requested path is unusable, or why a saved one was skipped
};

/*
 * Chooses the OED2 source: `explicitPath` (--oed), then the CALD_OED
 * environment variable, then the saved path. As for the CALD3 corpus, an
 * unusable explicit or environment path stops discovery with `problem` set,
 * and an unusable saved path (moved, unmounted) is skipped.
 */
Oed2Discovery discoverOed2(const QString &explicitPath, const QString &savedPath);

}
