#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace cald {

// The canonical CALD3 folder for `path`, or throws CorpusError explaining
// what is missing. A CALD3 folder has cald3.data/headwd.skn/config.cft and
// chrome/cald3.jar inside it (after symlink resolution).
QString corpusRoot(const QString &path);

struct CorpusDiscovery {
    enum class Source { Explicit, Environment, Saved, None };
    Source source = Source::None;
    QString root;     // canonical folder; empty when the user must choose one
    QString problem;  // why a requested folder is unusable, or why a saved one was skipped
};

/*
 * Chooses the corpus folder: `explicitPath` (--corpus), then the CALD_CORPUS
 * environment variable, then the saved folder. An unusable explicit or
 * environment folder is an error the user asked for, so discovery stops there
 * with `problem` set; an unusable saved folder (moved, unmounted) is skipped
 * and the user is asked to choose again.
 */
CorpusDiscovery discoverCorpus(const QString &explicitPath, const QString &savedPath);

struct OriginalFile {
    QString relativePath;
    qint64 size;
    qint64 modifiedNs;
};

// Every regular file under the corpus root, sorted by relative path, from
// directory listings and stat only (no file is opened). Symbolic links are
// refused, so the identity cannot depend on files outside the root.
QList<OriginalFile> originalFiles(const QString &root);

// Hex SHA-256 over the sorted (path, size, mtime) of every original file.
QByteArray metadataIdentity(const QList<OriginalFile> &files);
QByteArray metadataIdentity(const QString &root);

}
