#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace bench {

/*
 * Hardware tiers from the responsiveness spec, emulated on a faster machine:
 * the process is pinned to `cpus` (uniform efficiency cores, so threads do
 * not change speed when migrating), every thread gets its own CPU quota so
 * each runs as fast as one core of the tier CPU, and the scope's slice caps
 * memory. Single-thread scores are Geekbench 6 averages; the slower CPU of a
 * tier's class sets its target.
 */
struct Tier {
    QString name;
    QString cpuClass;
    double singleThreadScore;
    QString scoreSource;
    QList<int> cpus;
    qint64 memoryMaxBytes;
    int periodUs; // cpu.max period; the kernel's minimum quota is 1000 us
};

const QList<Tier> &tiers();
const Tier *findTier(const QString &name);

struct HostCpu {
    QString model;
    double singleThreadScore = 0; // 0 when the model is not in the table
    QString scoreSource;
    int fastestCpu = 0; // the core published single-thread scores reflect
};

HostCpu hostCpu();

struct Throttle {
    int quotaUs = 0;
    int periodUs = 0;
    bool enabled() const
    {
        return quotaUs > 0 && periodUs > 0;
    }
};

// Environment variable that tells a measurement child to throttle its threads.
inline constexpr const char *ThrottleEnv = "CALD_BENCH_THROTTLE";
// Set inside the systemd scope created for a tier.
inline constexpr const char *ScopeEnv = "CALD_BENCH_SCOPE";

// Re-executes this program inside a delegated systemd user scope whose slice
// carries the tier's memory limit. Returns only on failure, with a message.
QString execInTierScope(const Tier &tier, const QStringList &arguments);

// In the tier scope: makes the scope a threaded domain with the cpu
// controller enabled, so threads can be moved into throttled child groups.
bool prepareThreadedScope(QString *error);
// Removes the per-thread groups left by exited measurement children.
void cleanThreadedScope();

// In a measurement child: moves every thread of this process, present and
// future, into its own cgroup limited to quota/period.
void startThrottler(const Throttle &throttle);
Throttle throttleFromEnvironment();

void setAffinity(const QList<int> &cpus);
void dropPageCache(const QStringList &files);

struct Calibration {
    QJsonObject json;
    Throttle throttle;
    QString error;
};

// Finds the per-thread quota that slows the calibration workload on the
// tier's cores to host time × (host score / tier score). `measure` runs one
// workload sample in a child with the given affinity and throttle and
// returns milliseconds, or a negative value on failure.
using MeasureWorkload = std::function<double(const QList<int> &cpus, const Throttle &throttle)>;
Calibration calibrate(const Tier &tier, const HostCpu &host, const MeasureWorkload &measure);

}
