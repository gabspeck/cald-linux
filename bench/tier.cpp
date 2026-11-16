#include "tier.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QProcess>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <set>
#include <thread>

#include <dirent.h>
#include <fcntl.h>
#include <sched.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace bench {

namespace {

constexpr qint64 GiB = 1024LL * 1024 * 1024;

QString scopeCgroupPath()
{
    QFile file(QStringLiteral("/proc/self/cgroup"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    // cgroup v2: a single "0::/path" line.
    const QByteArray line = file.readAll().trimmed();
    const qsizetype separator = line.indexOf("::");
    return separator < 0 ? QString() : QStringLiteral("/sys/fs/cgroup") + QString::fromUtf8(line.mid(separator + 2));
}

bool writeFile(const QByteArray &path, const QByteArray &value)
{
    const int fd = ::open(path.constData(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    const bool ok = ::write(fd, value.constData(), size_t(value.size())) == value.size();
    ::close(fd);
    return ok;
}

double median(QList<double> values)
{
    std::sort(values.begin(), values.end());
    return values.isEmpty() ? -1 : values.at(values.size() / 2);
}

}

const QList<Tier> &tiers()
{
    // CPU indexes are this project's development machine (Core Ultra 7 356H):
    // 0-3 performance cores, 4-11 efficiency cores, 12-15 low-power cores.
    static const QList<Tier> all{
        {QStringLiteral("reference"), QStringLiteral("Intel Core i5-8250U (4 cores, 8 threads)"), 1127,
         QStringLiteral("Geekbench 6 single-core, CPU-Monkey ranking"), {4, 5, 6, 7, 8, 9, 10, 11}, 8 * GiB, 5000},
        {QStringLiteral("minimum"), QStringLiteral("Intel Core i5-2520M (2 cores, 4 threads); Raspberry Pi 5 scores 775"), 550,
         QStringLiteral("Geekbench 6 single-core, Geekbench Browser uploads"), {4, 5, 6, 7}, 4 * GiB, 5000},
    };
    return all;
}

const Tier *findTier(const QString &name)
{
    for (const Tier &tier : tiers()) {
        if (tier.name == name) {
            return &tier;
        }
    }
    return nullptr;
}

HostCpu hostCpu()
{
    HostCpu host;
    QFile cpuinfo(QStringLiteral("/proc/cpuinfo"));
    if (cpuinfo.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : cpuinfo.readAll().split('\n')) {
            if (line.startsWith("model name")) {
                host.model = QString::fromUtf8(line.mid(line.indexOf(':') + 1).trimmed());
                break;
            }
        }
    }
    static const QList<std::pair<QString, double>> known{
        {QStringLiteral("Intel(R) Core(TM) Ultra 7 356H"), 2765},
    };
    for (const auto &[model, score] : known) {
        if (host.model == model) {
            host.singleThreadScore = score;
            host.scoreSource = QStringLiteral("Geekbench 6 single-core, LaptopMedia average");
        }
    }
    qint64 best = -1;
    for (int cpu = 0; cpu < 1024; ++cpu) {
        QFile freq(QStringLiteral("/sys/devices/system/cpu/cpu%1/cpufreq/cpuinfo_max_freq").arg(cpu));
        if (!freq.open(QIODevice::ReadOnly)) {
            break;
        }
        const qint64 value = freq.readAll().trimmed().toLongLong();
        if (value > best) {
            best = value;
            host.fastestCpu = cpu;
        }
    }
    return host;
}

QString execInTierScope(const Tier &tier, const QStringList &arguments)
{
    const QString slice = QStringLiteral("cald-bench-%1.slice").arg(tier.name);
    // A memory limit on the scope itself would keep it from becoming a
    // threaded domain, so the limit goes on the enclosing slice.
    const int status = QProcess::execute(QStringLiteral("systemctl"),
                                         {QStringLiteral("--user"), QStringLiteral("set-property"), QStringLiteral("--runtime"), slice,
                                          QStringLiteral("MemoryMax=%1").arg(tier.memoryMaxBytes), QStringLiteral("MemorySwapMax=0")});
    if (status != 0) {
        return QStringLiteral("systemctl --user set-property %1 failed (%2)").arg(slice).arg(status);
    }
    qputenv(ScopeEnv, tier.name.toUtf8());
    QList<QByteArray> args{"systemd-run", "--user", "--scope", "--quiet", "--slice=" + slice.toUtf8(), "--property=Delegate=yes", "--"};
    for (const QString &argument : arguments) {
        args.append(argument.toLocal8Bit());
    }
    std::vector<char *> argv;
    for (QByteArray &arg : args) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);
    execvp(argv[0], argv.data());
    return QStringLiteral("cannot run systemd-run: %1").arg(QString::fromLocal8Bit(strerror(errno)));
}

bool prepareThreadedScope(QString *error)
{
    const QByteArray scope = scopeCgroupPath().toLocal8Bit();
    const QByteArray anchor = scope + "/anchor";
    // The first threaded child turns the scope into a threaded domain, which
    // may hold processes and still enable the (threaded) cpu controller.
    if ((::mkdir(anchor.constData(), 0755) != 0 && errno != EEXIST) || !writeFile(anchor + "/cgroup.type", "threaded")
        || !writeFile(scope + "/cgroup.subtree_control", "+cpu")) {
        *error = QStringLiteral("cannot prepare a threaded cgroup in %1: %2").arg(QString::fromLocal8Bit(scope),
                                                                                   QString::fromLocal8Bit(strerror(errno)));
        return false;
    }
    return true;
}

void cleanThreadedScope()
{
    const QDir scope(scopeCgroupPath());
    for (const QString &name : scope.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (name.startsWith(u't')) {
            ::rmdir(scope.filePath(name).toLocal8Bit().constData());
        }
    }
}

Throttle throttleFromEnvironment()
{
    const QList<QByteArray> parts = qgetenv(ThrottleEnv).split(' ');
    if (parts.size() != 2) {
        return {};
    }
    return {parts.at(0).toInt(), parts.at(1).toInt()};
}

void startThrottler(const Throttle &throttle)
{
    if (!throttle.enabled()) {
        return;
    }
    const QByteArray scope = scopeCgroupPath().toLocal8Bit();
    const QByteArray limit = QByteArray::number(throttle.quotaUs) + ' ' + QByteArray::number(throttle.periodUs);
    const pid_t pid = getpid();
    auto place = [scope, limit, pid](pid_t tid) {
        const QByteArray group = scope + "/t" + QByteArray::number(pid) + '-' + QByteArray::number(tid);
        ::mkdir(group.constData(), 0755);
        writeFile(group + "/cgroup.type", "threaded");
        writeFile(group + "/cpu.max", limit);
        writeFile(group + "/cgroup.threads", QByteArray::number(tid));
    };
    // The calling (main) thread is placed before it does any work; threads
    // started later are found by scanning /proc/self/task every millisecond.
    place(pid_t(syscall(SYS_gettid)));
    std::thread([place] {
        std::set<pid_t> placed;
        place(pid_t(syscall(SYS_gettid)));
        for (;;) {
            if (DIR *tasks = opendir("/proc/self/task")) {
                while (dirent *entry = readdir(tasks)) {
                    const pid_t tid = pid_t(atoi(entry->d_name));
                    if (tid > 0 && placed.insert(tid).second) {
                        place(tid);
                    }
                }
                closedir(tasks);
            }
            usleep(1000);
        }
    }).detach();
}

void setAffinity(const QList<int> &cpus)
{
    if (cpus.isEmpty()) {
        return;
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int cpu : cpus) {
        CPU_SET(cpu, &set);
    }
    sched_setaffinity(0, sizeof(set), &set);
}

void dropPageCache(const QStringList &files)
{
    for (const QString &path : files) {
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
            ::close(fd);
        }
    }
}

Calibration calibrate(const Tier &tier, const HostCpu &host, const MeasureWorkload &measure)
{
    Calibration result;
    if (host.singleThreadScore <= 0) {
        result.error = QStringLiteral("no published single-thread score for host CPU \"%1\"; add it to hostCpu()").arg(host.model);
        return result;
    }
    auto sample = [&](const QList<int> &cpus, const Throttle &throttle) {
        QList<double> values;
        for (int i = 0; i < 3; ++i) {
            values.append(measure(cpus, throttle));
        }
        return median(values);
    };
    const double hostMs = sample({host.fastestCpu}, {});
    const double factor = host.singleThreadScore / tier.singleThreadScore;
    const double targetMs = hostMs * factor;
    const QList<int> tierCpu{tier.cpus.constFirst()};
    const double freeMs = sample(tierCpu, {});
    if (hostMs <= 0 || freeMs <= 0) {
        result.error = QStringLiteral("calibration workload failed");
        return result;
    }

    // Progress rate is quota/period, so start from the proportional guess and
    // bisect on the measured time.
    int low = 1000;
    int high = tier.periodUs;
    int quota = std::clamp(int(tier.periodUs * freeMs / targetMs), low, high);
    double measuredMs = 0;
    for (int step = 0; step < 10; ++step) {
        measuredMs = sample(tierCpu, {quota, tier.periodUs});
        const double deviation = (measuredMs - targetMs) / targetMs;
        if (std::abs(deviation) < 0.03 || high - low < 20) {
            break;
        }
        if (deviation > 0) {
            low = quota; // too slow: more quota
        } else {
            high = quota;
        }
        quota = (low + high) / 2;
    }
    result.throttle = {quota, tier.periodUs};

    // Independent check of the chosen quota.
    QList<double> check;
    for (int i = 0; i < 5; ++i) {
        check.append(measure(tierCpu, result.throttle));
    }
    const double verifiedMs = median(check);
    const double deviation = (verifiedMs - targetMs) / targetMs;
    QJsonArray cpus;
    for (int cpu : tier.cpus) {
        cpus.append(cpu);
    }
    result.json = QJsonObject{
        {QStringLiteral("date"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {QStringLiteral("host_cpu"), host.model},
        {QStringLiteral("host_score"), host.singleThreadScore},
        {QStringLiteral("host_score_source"), host.scoreSource},
        {QStringLiteral("tier_cpu"), tier.cpuClass},
        {QStringLiteral("tier_score"), tier.singleThreadScore},
        {QStringLiteral("tier_score_source"), tier.scoreSource},
        {QStringLiteral("slowdown_vs_host"), factor},
        {QStringLiteral("workload_host_ms"), hostMs},
        {QStringLiteral("workload_tier_core_free_ms"), freeMs},
        {QStringLiteral("workload_target_ms"), targetMs},
        {QStringLiteral("workload_verified_ms"), verifiedMs},
        {QStringLiteral("deviation"), deviation},
        {QStringLiteral("quota_us"), quota},
        {QStringLiteral("period_us"), tier.periodUs},
        {QStringLiteral("cpus"), cpus},
        {QStringLiteral("memory_max_bytes"), tier.memoryMaxBytes},
    };
    if (std::abs(deviation) > 0.05) {
        result.error = QStringLiteral("calibrated workload time %1 ms is %2% from the target %3 ms")
                           .arg(verifiedMs, 0, 'f', 1)
                           .arg(deviation * 100, 0, 'f', 1)
                           .arg(targetMs, 0, 'f', 1);
    }
    return result;
}

}
