#include "virtualfiles.h"

#include "corpuserror.h"
#include "mappedfile.h"

namespace cald {

QString cleanPath(const QString &path)
{
    if (path.isEmpty() || path.contains(u'\\') || path.contains(QChar(0))) {
        throw CorpusError(QStringLiteral("Invalid virtual resource path: %1").arg(path));
    }
    for (QStringView part : QStringView(path).split(u'/')) {
        if (part.isEmpty() || part == u"." || part == u"..") {
            throw CorpusError(QStringLiteral("Unsafe virtual resource path: %1").arg(path));
        }
    }
    return path;
}

VirtualFiles::VirtualFiles(const QString &root, const QString &folder, const QString &name)
    : m_name(name)
    , m_folder(containedPath(root, folder))
{
    const IniFile spec = IniFile::read(containedPath(root, m_folder + QStringLiteral("/config.cff")));
    auto table = [&](QStringView section) {
        const QString url = spec.require(section, u"RSURL");
        if (!url.startsWith(u"native:")) {
            throw CorpusError(QStringLiteral("Unsupported file-system table %1 in %2").arg(url, m_folder));
        }
        return std::make_unique<Table>(root, m_folder + u'/' + url.mid(7) + QStringLiteral(".skn"));
    };
    m_files = table(u"FILETABLE");
    m_dirs = table(u"DIRTABLE");
    m_fileName = m_files->fieldIndex(spec.require(u"FILETABLE", u"NAMEFIELD"));
    m_fileParent = m_files->fieldIndex(spec.require(u"FILETABLE", u"PARENTFIELD"));
    m_contentField = m_files->fieldIndex(spec.require(u"FILETABLE", u"CONTENTFIELD"));

    // Directory paths: each directory's name joined to its parent's path,
    // resolved through parent rows up to row 0, the root (whose own name, if
    // any, is the first segment). Empty names add no segment. Cycles and
    // names containing '/' or equal to '.' or '..' are errors.
    const int dirName = m_dirs->fieldIndex(spec.require(u"DIRTABLE", u"NAMEFIELD"));
    const int dirParent = m_dirs->fieldIndex(spec.require(u"DIRTABLE", u"PARENTFIELD"));
    const qint64 count = m_dirs->count();
    if (count == 0) {
        throw CorpusError(QStringLiteral("Empty directory table in %1").arg(m_folder));
    }
    auto segment = [&](qint64 dir) {
        const QString name = m_dirs->text(dir, dirName);
        if (name.contains(u'/') || name == u"." || name == u"..") {
            throw CorpusError(QStringLiteral("Unsafe directory name in %1: %2").arg(m_folder, name));
        }
        return name;
    };
    auto join = [](const QString &prefix, const QString &name) {
        return prefix.isEmpty() ? name : name.isEmpty() ? prefix : prefix + u'/' + name;
    };
    m_directoryPaths.resize(count);
    QList<bool> resolved(count, false);
    m_directoryPaths[0] = segment(0);
    resolved[0] = true;
    for (qint64 row = 1; row < count; ++row) {
        QList<qint64> chain;
        qint64 current = row;
        while (!resolved.at(current)) {
            if (chain.contains(current) || chain.size() > 100) {
                throw CorpusError(QStringLiteral("Directory cycle in %1, row %2").arg(m_folder).arg(row));
            }
            chain.append(current);
            const qint64 parent = m_dirs->integer(current, dirParent);
            if (parent >= count) {
                throw CorpusError(QStringLiteral("Invalid parent directory %1 in %2, row %3").arg(parent).arg(m_folder).arg(current));
            }
            current = parent;
        }
        for (qsizetype i = chain.size() - 1; i >= 0; --i) {
            const qint64 dir = chain.at(i);
            m_directoryPaths[dir] = join(m_directoryPaths.at(m_dirs->integer(dir, dirParent)), segment(dir));
            resolved[dir] = true;
        }
    }
}

QString VirtualFiles::filePath(qint64 row) const
{
    const QString name = m_files->text(row, m_fileName);
    const qint64 parent = m_files->integer(row, m_fileParent);
    if (parent >= m_directoryPaths.size()) {
        throw CorpusError(QStringLiteral("Invalid parent directory %1 for file row %2 in %3").arg(parent).arg(row).arg(m_folder));
    }
    const QString &prefix = m_directoryPaths.at(parent);
    return prefix.isEmpty() ? name : name.isEmpty() ? prefix : prefix + u'/' + name;
}

std::pair<qint64, qint64> VirtualFiles::contentRange(qint64 row) const
{
    const auto [start, end] = m_files->dataRange(row, m_contentField);
    if (end == start) {
        throw CorpusError(QStringLiteral("Missing file separator in %1, row %2").arg(m_folder).arg(row));
    }
    return {start, end - 1};
}

QByteArray VirtualFiles::content(qint64 row) const
{
    const auto [start, end] = m_files->dataRange(row, m_contentField);
    QByteArray value = m_files->data(start, end, m_contentField);
    if (value.isEmpty() || value.back() != '\0') {
        throw CorpusError(QStringLiteral("Missing file separator in %1, row %2").arg(m_folder).arg(row));
    }
    value.chop(1);
    return value;
}

const QHash<QString, qint64> &VirtualFiles::pathMap() const
{
    std::call_once(m_pathsBuilt, [this] {
        QHash<QString, qint64> paths;
        paths.reserve(m_files->count());
        for (qint64 row = 0; row < m_files->count(); ++row) {
            const QString path = cleanPath(filePath(row));
            if (paths.contains(path)) {
                throw CorpusError(QStringLiteral("Duplicate virtual file %1 in %2").arg(path, m_folder));
            }
            paths.insert(path, row);
        }
        m_paths = std::move(paths);
    });
    return m_paths;
}

qint64 VirtualFiles::find(const QString &path) const
{
    return pathMap().value(cleanPath(path), -1);
}

QByteArray VirtualFiles::read(const QString &path) const
{
    const qint64 row = find(path);
    if (row < 0) {
        throw CorpusError(QStringLiteral("Missing resource %1 in %2").arg(path, m_name));
    }
    return content(row);
}

}
