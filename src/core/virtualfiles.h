#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <memory>
#include <mutex>

#include "inifile.h"
#include "table.h"

namespace cald {

// Validates a virtual resource path: relative, '/'-separated, no empty, '.'
// or '..' segments, no backslash or NUL. Returns it unchanged or throws.
QString cleanPath(const QString &path);

/*
 * A source virtual file system (`*.skn` folder with config.cff): a directory
 * table (name, parent) and a file table (name, parent directory, content).
 * Directory row 0 is the root. Each file payload in the content column ends
 * with exactly one zero separator, which is removed; payloads are not split
 * at an earlier zero (binary files contain zeros).
 */
class VirtualFiles
{
public:
    VirtualFiles(const QString &root, const QString &folder, const QString &name);

    const QString &name() const
    {
        return m_name;
    }
    const Table &files() const
    {
        return *m_files;
    }
    const Table &dirs() const
    {
        return *m_dirs;
    }
    qint64 fileCount() const
    {
        return m_files->count();
    }
    int contentField() const
    {
        return m_contentField;
    }

    // Virtual path of a file row ("dir/sub/name").
    QString filePath(qint64 row) const;
    // Payload range [start, end) in the content column, without the separator.
    std::pair<qint64, qint64> contentRange(qint64 row) const;
    QByteArray content(qint64 row) const;

    // Path to file row for every file; built once on first use. Duplicate
    // or unsafe paths are errors.
    const QHash<QString, qint64> &pathMap() const;
    qint64 find(const QString &path) const; // -1 when absent
    QByteArray read(const QString &path) const;

private:
    QString m_name;
    QString m_folder;
    std::unique_ptr<Table> m_files;
    std::unique_ptr<Table> m_dirs;
    int m_fileName = 0;
    int m_fileParent = 0;
    int m_contentField = 0;
    QStringList m_directoryPaths;
    mutable std::once_flag m_pathsBuilt;
    mutable QHash<QString, qint64> m_paths;
};

}
