#pragma once

#include <QString>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QtGlobal>

namespace bench {

// CLOCK_BOOTTIME in nanoseconds; the clock /proc uses for process start times.
qint64 bootTimeNs();

// When this process was started (exec), on the same clock as bootTimeNs().
qint64 processStartNs();

// Private_Clean + Private_Dirty + Private_Hugetlb from /proc/self/smaps_rollup.
qint64 privateMemoryKiB();

// Bytes this process has read from storage (read_bytes in /proc/self/io).
qint64 storageReadBytes();
qint64 readCallBytes();

// Complements process-wide /proc counters: cached reads and mmap also open
// the source file. Directory enumeration and stat do not count.
class OriginalFileMonitor
{
public:
    explicit OriginalFileMonitor(const QStringList &files);
    ~OriginalFileMonitor();
    OriginalFileMonitor(const OriginalFileMonitor &) = delete;
    OriginalFileMonitor &operator=(const OriginalFileMonitor &) = delete;
    QStringList openedFiles();
    QString error() const { return m_error; }
private:
    int m_fd = -1;
    QHash<int, QString> m_directories;
    QSet<QString> m_files;
    QSet<QString> m_opened;
    QString m_error;
};

}
