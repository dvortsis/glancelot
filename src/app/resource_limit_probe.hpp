#pragma once
#include "glancelot/resource_ledger.hpp"
#include <QThreadPool>
#include <QTimer>
#include <atomic>
#include <functional>

// E1B (RESOURCE-LEDGER, LimitProbe): keeps the ledger's limit at what the system, a container or a Windows job leaves to
// this process. app/main.cpp starts it. Tests pass their own `read` and never see the memory of the machine they run on.
namespace glancelot::resource {
// What a container or a Windows job leaves for pictures, or kUnknown if there is no such limit. Unlike little free memory,
// it is hard: the system ends a process that goes over it. Any thread.
inline std::atomic<qint64> containerBytes{kUnknown};

// The smaller of the memory limits that are set in a Windows job, or kUnknown.
qint64 jobLimitBytes(quint32 limitFlags, quint64 processBytes, quint64 jobBytes) noexcept;

class LimitProbe final : public QObject {
public:
    static constexpr int kActiveMs = 2000, kIdleMs = 10000;
    using Read = std::function<LimitSources()>;
    explicit LimitProbe(ResourceLedger& ledger = ResourceLedger::instance(), Read read = [] { return probeSystemLimits(); });
    ~LimitProbe() override;
    void sample();   // now, on a thread of its own, and then again after nextMs()
    int nextMs() const { return timer.interval(); }   // short while the ledger is in use
private:
    ResourceLedger& ledger;
    const Read read;
    bool reading{};
    quint64 seen{};   // the ledger's revision after the last sample
    QTimer timer;
    QThreadPool worker;
};
}
