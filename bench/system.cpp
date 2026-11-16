#include "system.h"

#include <QFile>
#include <QList>
#include <QFileInfo>

#include <ctime>
#include <unistd.h>
#include <sys/inotify.h>
#include <cerrno>
#include <cstring>

namespace bench {

namespace {

QByteArray readProcFile(const char *path)
{
    // /proc files report size 0, so read until end instead of by size.
    QFile file(QString::fromLatin1(path));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

qint64 field(const QByteArray &text, QByteArrayView name)
{
    for (const QByteArray &line : text.split('\n')) {
        if (line.startsWith(name)) {
            return line.mid(name.size()).trimmed().split(' ').constFirst().toLongLong();
        }
    }
    return -1;
}

}

qint64 bootTimeNs()
{
    timespec now{};
    clock_gettime(CLOCK_BOOTTIME, &now);
    return qint64(now.tv_sec) * 1'000'000'000 + now.tv_nsec;
}

qint64 processStartNs()
{
    const QByteArray stat = readProcFile("/proc/self/stat");
    // The command name (field 2) may contain spaces; fields after it are
    // space-separated. starttime is field 22, the 20th after the name.
    const qsizetype close = stat.lastIndexOf(')');
    const QList<QByteArray> fields = stat.mid(close + 2).split(' ');
    if (close < 0 || fields.size() < 20) {
        return -1;
    }
    const qint64 ticks = fields.at(19).toLongLong();
    return ticks * (1'000'000'000 / sysconf(_SC_CLK_TCK));
}

qint64 privateMemoryKiB()
{
    const QByteArray rollup = readProcFile("/proc/self/smaps_rollup");
    qint64 total = 0;
    for (const char *name : {"Private_Clean:", "Private_Dirty:", "Private_Hugetlb:"}) {
        total += qMax<qint64>(0, field(rollup, name));
    }
    return total;
}

qint64 storageReadBytes()
{
    return field(readProcFile("/proc/self/io"), "read_bytes:");
}

qint64 readCallBytes()
{
    return field(readProcFile("/proc/self/io"), "rchar:");
}

OriginalFileMonitor::OriginalFileMonitor(const QStringList &files)
{
    m_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_fd < 0) {
        m_error = QString::fromLocal8Bit(std::strerror(errno));
        return;
    }
    QSet<QString> directories;
    for (const QString &file : files) {
        const QFileInfo info(file);
        m_files.insert(info.absoluteFilePath());
        directories.insert(info.absolutePath());
    }
    for (const QString &directory : directories) {
        const int watch = inotify_add_watch(m_fd, QFile::encodeName(directory).constData(), IN_OPEN | IN_ACCESS);
        if (watch < 0) {
            m_error = QStringLiteral("Cannot watch %1: %2").arg(directory, QString::fromLocal8Bit(std::strerror(errno)));
            break;
        }
        m_directories.insert(watch, directory);
    }
}

OriginalFileMonitor::~OriginalFileMonitor()
{
    if (m_fd >= 0) close(m_fd);
}

QStringList OriginalFileMonitor::openedFiles()
{
    alignas(inotify_event) char bytes[64 * 1024];
    while (m_fd >= 0) {
        const ssize_t size = read(m_fd, bytes, sizeof(bytes));
        if (size < 0) {
            if (errno == EINTR) continue;
            if (errno != EAGAIN) m_error = QString::fromLocal8Bit(std::strerror(errno));
            break;
        }
        if (size == 0) break;
        for (ssize_t offset = 0; offset < size;) {
            const auto *event = reinterpret_cast<const inotify_event *>(bytes + offset);
            if (event->mask & (IN_Q_OVERFLOW | IN_IGNORED | IN_UNMOUNT))
                m_error = QStringLiteral("Original-file monitoring lost events or a watched directory");
            if (!(event->mask & IN_ISDIR) && event->len && m_directories.contains(event->wd)) {
                const QString path = m_directories.value(event->wd) + u'/' + QFile::decodeName(event->name);
                if (m_files.contains(path)) m_opened.insert(path);
            }
            offset += sizeof(inotify_event) + event->len;
        }
    }
    QStringList result = m_opened.values();
    result.sort();
    return result;
}

}
