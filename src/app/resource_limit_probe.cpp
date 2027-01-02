#include "resource_limit_probe.hpp"
#include <QFile>
#include <QStringList>
#include <algorithm>
#include <cstring>
#include <optional>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace glancelot::resource {
namespace {
constexpr quint64 kMostBytes = quint64(1) << 50;   // cgroup v1 writes a number near 2^63 for "no limit"

// "max", nothing, an unreadable number and 0 are all 0 here. The app can't even start in less than the safety reserve.
qint64 plausibleLimit(quint64 bytes) {
    return bytes >= quint64(kDefaultSafetyReserveBytes) && bytes <= kMostBytes ? qint64(bytes) : kUnknown;
}
// Nothing available is an answer too: that is when the limit matters most.
qint64 headroom(std::optional<quint64> available, std::optional<quint64> total, double fraction) {
    return available && total && *total > 0 && *available <= *total && *total <= kMostBytes ? qint64(double(*available) * fraction) : kUnknown;
}
qint64 smaller(qint64 a, qint64 b) { return a < 0 ? b : b < 0 ? a : std::min(a, b); }

QByteArray contentsOf(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(1 << 16) : QByteArray{};
}
std::optional<quint64> meminfoBytes(const QByteArray& meminfo, const char* name) {
    for (const auto& line : meminfo.split('\n')) {
        if (!line.startsWith(name)) continue;
        auto value = line.mid(qsizetype(std::strlen(name))).trimmed();
        if (value.endsWith("kB")) value.chop(2);
        bool number{};
        const quint64 kib = value.trimmed().toULongLong(&number);
        return number && kib <= kMostBytes / 1024 ? std::optional(kib * 1024) : std::nullopt;
    }
    return {};
}
// The smallest limit from the group at `path` up to the mount. A level that can't be read is passed over: inside a container
// the path can be the host's, and then only the mount itself is there.
qint64 smallestLimit(const QString& mount, const QByteArray& path, const QString& file) {
    QStringList groups;
    for (const auto& part : QString::fromUtf8(path).split('/', Qt::SkipEmptyParts))
        if (part != "." && part != ".." && groups.size() < 64) groups << part;
    qint64 least = kUnknown;
    for (;;) {
        least = smaller(least, plausibleLimit(contentsOf((QStringList{mount} + groups + QStringList{file}).join('/')).trimmed().toULongLong()));
        if (groups.isEmpty()) return least;
        groups.removeLast();
    }
}
LimitSources linuxLimits(const ProbeOptions& options) {
    LimitSources sources;
    const auto meminfo = contentsOf(options.procRoot + "/meminfo");
    sources.osHeadroomBytes = headroom(meminfoBytes(meminfo, "MemAvailable:"), meminfoBytes(meminfo, "MemTotal:"), options.osFraction);
    const QString v1 = options.cgroupRoot + "/memory", v1File = "memory.limit_in_bytes", v2File = "memory.max";
    qint64 least = smaller(smallestLimit(options.cgroupRoot, {}, v2File), smallestLimit(v1, {}, v1File));
    for (const auto& line : contentsOf(options.procRoot + "/self/cgroup").split('\n')) {   // <id>:<controllers>:<path>
        const auto first = line.indexOf(':'), second = line.indexOf(':', first + 1);
        if (first < 0 || second < 0) continue;
        const auto controllers = line.mid(first + 1, second - first - 1), path = line.mid(second + 1);
        if (controllers.isEmpty()) least = smaller(least, smallestLimit(options.cgroupRoot, path, v2File));
        else if (controllers.split(',').contains(QByteArray("memory"))) least = smaller(least, smallestLimit(v1, path, v1File));
    }
    sources.cgroupLimitBytes = least;
    return sources;
}
} // namespace

qint64 jobLimitBytes(quint32 limitFlags, quint64 processBytes, quint64 jobBytes) noexcept {
    // JOB_OBJECT_LIMIT_PROCESS_MEMORY and JOB_OBJECT_LIMIT_JOB_MEMORY
    return smaller(limitFlags & 0x100u ? plausibleLimit(processBytes) : kUnknown, limitFlags & 0x200u ? plausibleLimit(jobBytes) : kUnknown);
}

LimitSources probeSystemLimits(const ProbeOptions& options) {
#ifdef Q_OS_WIN
    if (options.procRoot == ProbeOptions{}.procRoot) {   // other roots are a test's files, on every system
        LimitSources sources;
        MEMORYSTATUSEX status{};
        status.dwLength = sizeof(status);
        if (GlobalMemoryStatusEx(&status)) sources.osHeadroomBytes = headroom(status.ullAvailPhys, status.ullTotalPhys, options.osFraction);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION job{};
        if (QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &job, sizeof(job), nullptr))   // fails outside a job
            sources.cgroupLimitBytes = jobLimitBytes(job.BasicLimitInformation.LimitFlags, job.ProcessMemoryLimit, job.JobMemoryLimit);
        return sources;
    }
#endif
    return linuxLimits(options);
}

LimitProbe::LimitProbe(ResourceLedger& target, Read reader) : ledger(target), read(std::move(reader)) {
    worker.setMaxThreadCount(1);
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, this, [this] { sample(); });
    sample();
}
LimitProbe::~LimitProbe() { worker.waitForDone(); }

void LimitProbe::sample() {
    if (std::exchange(reading, true)) return;
    timer.stop();
    worker.start([this, last = seen] {
        auto sources = read();
        const auto before = ledger.snapshot();
        // What the app holds already isn't free any more. Left out, its own photos would lower its limit.
        if (sources.osHeadroomBytes >= 0) sources.osHeadroomBytes += before.aggregate;
        LimitSources container;
        container.cgroupLimitBytes = sources.cgroupLimitBytes;
        containerBytes = sources.cgroupLimitBytes < 0 ? kUnknown : effectiveLimit(container);
        ledger.setLimitSources(sources);
        // setLimitSources() counts as one change. Any other since the last sample means that the ledger is in use.
        QMetaObject::invokeMethod(this, [this, active = before.revision != last, now = before.revision + 1] {
            reading = false;
            seen = now;
            timer.start(active ? kActiveMs : kIdleMs);
        }, Qt::QueuedConnection);
    });
}
}
