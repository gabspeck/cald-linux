#pragma once

#include <QByteArray>
#include <QtGlobal>

namespace cald {

/*
 * Per-thread LRU of decoded blocks, shared by every block-compressed source
 * (CALD3 compressed columns, OED2 text blocks) so one byte budget per thread
 * covers all of them. Threads never contend: each has its own cache.
 */
namespace BlockCache {

// A key namespace for one source object. Ids are never reused, so entries of
// a destroyed source are never hit again and age out.
quint64 newSourceId();

// A null QByteArray when absent.
QByteArray find(quint64 source, qsizetype block);
// Values larger than the budget are not kept.
void insert(quint64 source, qsizetype block, const QByteArray &value);

// Byte budget of the calling thread's cache (default 4 MiB; the lookup
// thread raises it).
void setThreadBudget(qint64 bytes);
qint64 threadBudget();
void clearThread();

}

}
