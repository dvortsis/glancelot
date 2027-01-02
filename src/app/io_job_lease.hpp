#pragma once
#include "glancelot/io_scheduler.hpp"
#include "glancelot/resource_ledger.hpp"
#include <QProcess>
#include <QPointer>
#include <QTimer>
#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

namespace glancelot::detail {
struct IoJobLease {
    quint64 id{};
    resource::Reservation beside; // what the job turned out to take beyond its booking. Counted in the ledger, and it keeps no other job waiting
    ~IoJobLease(){if(id)IoScheduler::instance().release(id);}
};
// Stays free for small jobs beside a large photo, so that a thumbnail or a read of tags doesn't keep that photo waiting. Two
// large photos still don't fit together.
inline constexpr qint64 kRoomForSmallJobs=16LL*1024*1024;
// What a decode books of the memory that all reads share: its picture and what the codec keeps, but never that room.
// Whether the PC has the memory for all of it is asked before (DecodeClient::memoryAllowance).
inline qint64 bookedBytes(qint64 bytes,qint64 held) {
    const qint64 limit=IoScheduler::instance().memoryLimit();
    return limit<=kRoomForSmallJobs?bytes+held:(std::min)(bytes+held,limit-kRoomForSmallJobs);
}
inline std::shared_ptr<IoJobLease> admitIoJob(JobPriority priority,qint64 bytes,const QString& path) {
    const auto id=allocateIoJobId();if(!id)return {};
    auto lease=std::make_shared<IoJobLease>();
    if(!IoScheduler::instance().tryAdmit(id,priority,bytes,path))return {};
    lease->id=id;return lease;
}
// Keep the reservation, and whatever the process shares with this one (`shared`), until the
// killed process has actually stopped. System V removes a segment only if the last detach
// finds nobody attached, so a segment let go while a killed worker is still on its way out
// would outlive both processes. The release connections belong to the process and survive
// its UI owner's exit.
inline void retireIoProcess(QProcess* process,std::shared_ptr<IoJobLease> lease,QObject* owner,
                            std::function<void()> released={},std::shared_ptr<void> shared={}) {
    if(!process){lease.reset();if(released)QTimer::singleShot(0,owner,std::move(released));return;}
    process->disconnect(owner);process->setParent(nullptr);
    struct Retirement {std::shared_ptr<IoJobLease> lease;std::shared_ptr<void> shared;bool disposed{};};
    auto retirement=std::make_shared<Retirement>();retirement->lease=std::move(lease);retirement->shared=std::move(shared);
    auto dispose=[process,retirement,guard=QPointer<QObject>(owner),released=std::move(released)]() mutable {
        if(std::exchange(retirement->disposed,true))return;
        retirement->lease.reset();retirement->shared.reset();process->deleteLater();
        if(guard&&released)QTimer::singleShot(0,guard,std::move(released));
    };
    if(process->state()==QProcess::NotRunning) {
        dispose();return;
    }
    QObject::connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),process,dispose);
    // A cancelled Starting process can fail to exec and never emit finished.
    // Release only once it actually reaches NotRunning, regardless of signal order.
    QObject::connect(process,&QProcess::stateChanged,process,[dispose](QProcess::ProcessState state) mutable {
        if(state==QProcess::NotRunning)dispose();
    });
    QObject::connect(process,&QProcess::errorOccurred,process,[process,dispose](QProcess::ProcessError) mutable {
        if(process->state()==QProcess::NotRunning)dispose();
    });
    process->closeWriteChannel();process->kill();
}
}
