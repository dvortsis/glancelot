#pragma once
// DECODER-AHEAD: one decoder process that is started before it is needed, so that the next photo doesn't wait until a process has
// started and loaded its codecs (docs/contracts/DECODE-TIER.md, Amendment 3). It knows no file until a photo is opened, serves that
// one photo and ends. At most one waits in the whole app: windows are processes of their own, and only the one that holds the lock
// file has one. The system frees that lock when its holder ends, in whatever way.
#include "decode_client.hpp"
#include "file_lock.hpp"
#include "glancelot/resource_ledger.hpp"
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>

namespace glancelot::detail {
// Lives on the GUI thread and outlives the clients whose requests name it. It does nothing until enable().
class DecoderAhead {
public:
    static constexpr int kIdleMs=5*60*1000;             // nobody has opened a photo for so long: end it until somebody does
    static constexpr qint64 kCountedBytes=32LL*1024*1024; // an estimate of what the waiting process takes
    static constexpr int kAfterMs=100;                  // the photo is drawn first: starting a process holds up the window
    static constexpr int kMostLost=3;                   // so many in a row that ended without serving a photo: start no more
    DecoderAhead() {
        idle.setSingleShot(true);idle.setInterval(kIdleMs);
        QObject::connect(&idle,&QTimer::timeout,&context,[this]{wanted=false;drop();});
        soon.setSingleShot(true);soon.setInterval(kAfterMs);
        QObject::connect(&soon,&QTimer::timeout,&context,[this]{prepare();});
    }
    ~DecoderAhead() {
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(latest==this)latest=nullptr;
#endif
        drop();
        if(owner)resource::ResourceLedger::instance().unregisterOwner(owner); // and its reclaimer
    }
    DecoderAhead(const DecoderAhead&)=delete;
    DecoderAhead& operator=(const DecoderAhead&)=delete;

    // The app calls this once. `lockFile` is the same for all windows of a user.
    void enable(const QString& lockFile) {
        if(!lockPath.isEmpty()||lockFile.isEmpty())return;
        lockPath=lockFile;
#ifdef GLANCELOT_FS_WATCH_TESTING
        latest=this;
#endif
        auto& ledger=resource::ResourceLedger::instance();
        owner=ledger.registerOwner(QStringLiteral("decoder-ahead"));
        ledger.addReclaimer(resource::ResourceLedger::ReclaimTier::Speculative,owner,[this](qint64) {
            const qint64 bytes=counted.charged();
            drop();
            return bytes;
        });
        QObject::connect(qGuiApp,&QGuiApplication::applicationStateChanged,&context,[this](Qt::ApplicationState state){setActive(state==Qt::ApplicationActive);});
        setActive(QGuiApplication::applicationState()==Qt::ApplicationActive);
    }
    // Only the app that the user works with keeps one.
    void setActive(bool now) {
        if(active==now)return;
        active=now;
        if(!active) { drop();lock.reset(); }
        else if(wanted)prepare();
    }
    // The pixels of a photo are there, so the next one may follow. Steps in quick succession don't put it off.
    void prepareSoon() { if(!lockPath.isEmpty()&&!soon.isActive())soon.start(); }
    void prepare() {
        wanted=true;
        if(lockPath.isEmpty()||!active||lost>=kMostLost)return;
        if(process) { idle.start();return; }
        if(!lock) {
            auto mine=std::make_shared<FileLock>(lockPath);
            if(!mine->acquire(0))return; // another window has one
            lock=std::move(mine);
        }
        counted=resource::ResourceLedger::instance().tryReserve({resource::Ledger::WorkerScratch,resource::Priority::Speculative,owner,kCountedBytes,0,0,"decoder-ahead"});
        if(!counted)return; // memory is short
        auto* next=new QProcess(&context);
        process=next;
        next->setStandardErrorFile(QProcess::nullDevice());
        const auto gone=[this,next]{if(process==next){++lost;drop();}};
        QObject::connect(next,&QProcess::errorOccurred,&context,gone);
        QObject::connect(next,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),&context,gone);
        idle.start();
        next->start(DecodeClient::defaultProgram(),{QLatin1String(kAheadArgument)});
    }
    // The waiting process, now owned by `newOwner`, or null if there is none that can take this file. Then a decoder starts as usual.
    QProcess* take(const QString& file,QObject* newOwner) {
        // A name that JSON can't carry goes on the command line, as ever.
        if(!process||process->state()!=QProcess::Running||!QDir::isAbsolutePath(file)||QString::fromUtf8(file.toUtf8())!=file)return nullptr;
        idle.stop();counted.release();
        auto* taken=std::exchange(process,nullptr);
        taken->disconnect(&context);taken->setParent(newOwner);
        return taken;
    }
    void served() { lost=0; }  // one that had waited has made its picture
    void failed() { ++lost; }  // one ended before it answered, and a fresh one did answer
    static QByteArray requestLine(const QStringList& arguments) {
        return QJsonDocument(QJsonObject{{"arguments",QJsonArray::fromStringList(arguments)}}).toJson(QJsonDocument::Compact)+'\n';
    }
    const QProcess* waiting() const { return process; }
#ifdef GLANCELOT_FS_WATCH_TESTING
    static inline const DecoderAhead* latest{}; // the one of the viewer that a test has made
#endif
private:
    void drop() {
        idle.stop();soon.stop();counted.release();
        if(process)retireIoProcess(std::exchange(process,nullptr),{},&context,{},lock); // the lock stays until the process has ended
    }
    QObject context;
    QTimer idle,soon;
    QProcess* process{};
    std::shared_ptr<FileLock> lock;
    QString lockPath;
    resource::OwnerId owner;
    resource::Reservation counted;
    int lost{};
    bool active{},wanted{};
};
}
