#pragma once
#include "fs_revision.hpp"
#include <QFileSystemWatcher>
#include <QTimer>
#include <QThread>
#include <QElapsedTimer>
#include <QMetaObject>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <algorithm>
#include <atomic>
#include <utility>
#include <QStringList>

class QProcess;

namespace fs_watch {
// What a look at a folder says about the one before, if they aren't both complete. Later: nothing, and one of the next looks will. Unknown:
// something couldn't be read, so it may have changed.
enum class Change { Later, None, Unknown, Seen };
struct Observation {
    quint64 scope{}, revision{};
    QString directory,image;
    std::shared_ptr<const Snapshot> before,after,parentBefore,parentAfter;
    bool fileEvent{}, forced{}, coverage{}, baseline{}, subsequent{};
    // The folder itself was reported as changed, or was seen for the first time. Says more than the entries when they are too many
    // to compare.
    bool folderEvent{}, newFolder{};
    bool looked{}; // `after` is new, not the last look again
    Change change{}; // for complete looks `before` and `after` say it, and this is Seen where they can't
    Revision imageBefore,imageAfter;
    QString renamedImage,renamedDirectory;
};
// Whether Qt can watch `path`. It has no way to watch a very long one, and for a name that ends in a dot or a space it would watch
// the neighbour. Such a folder is only looked at every two seconds, as every folder is besides its events.
inline bool watchable(const QString& path) {
    const auto exact=native(path);
    return !glancelot::detail::ambiguousName(exact)&&!glancelot::detail::tooLongForCommands(exact);
}
struct MonitorOptions {
    bool registerNative{true};
    bool manualBaseline{};
    std::shared_ptr<std::atomic_bool> registrationGate;
    std::function<Snapshot(const QString&,std::stop_token)> read=[](const QString& path,std::stop_token stop){return snapshot(path,stop);};
};
// Until the next look that nothing asks for. `last`: the wait before this look, `took`: how long it took, `watched`: events tell of the rest.
// Only a folder that is too large for a look waits for as long as a slow drive needs. One that is away comes back at any moment, and then it
// was the system that took its time.
inline qint64 nextWait(qint64 last,qint64 took,bool watched,const Snapshot& look) {
    const auto wait=watched&&look.complete?2000:std::min<qint64>(30000,last*2);
    return look.end==Snapshot::End::Limit?std::max(wait,std::min<qint64>(300000,took*10)):wait;
}
struct MonitorStats {quint64 snapshots{},publications{};int maxHandles{};};
#ifdef GLANCELOT_FS_WATCH_TESTING
// Construction overrides are copied by the controller. No viewer/runtime API.
struct ControllerTestHooks {
    MonitorOptions options;
    std::function<bool()> deferReconciliation;
    std::function<void(const Observation&)> pending;
    QString decoderProgram;
    QStringList decoderArguments;
    int foregroundDeadlineMs{},prefetchDeadlineMs{},baselineDeadlineMs{};
    int orderSettleMs{}; // until a folder that has just changed is listed once more; 0: as in the app
    int orderRestMs{};   // the pause after a listing that succeeded; 0: as in the app
    std::function<void(QProcess*,const QString&,const QString&)> workerStarted;
    std::function<std::optional<std::filesystem::path>(int,std::stop_token)> discover;
    std::function<void(int,int)> lookaheadState;
    std::function<void()> beforeNavigation; // on the thread of the steps and listings, before each of them
    std::function<void(std::function<void()>)> captureLookaheadRequest;
    std::function<void(const QString&)> beforeMetadataParse;
};
inline thread_local const ControllerTestHooks* controllerTestHooks{};
#endif
// One worker, one latest scope/request and one coalesced publication. No filesystem
// calls on the GUI thread, even registration and watch rearming. Timed fallback is
// necessary because QFileSystemWatcher cannot report every native queue overflow.
class Monitor {
    struct Request {QString directory,image;quint64 scope{};bool force{};};
    struct State {
        std::mutex mutex;
        Request request;
        bool changed{},closed{},publicationQueued{};
        std::optional<Observation> publication;
        std::shared_ptr<const Snapshot> accepted,acceptedParent;
        quint64 acceptedScope{};
        Revision acceptedImage;
        QObject* receiver{};
        std::function<void(Observation)> accept;
        std::stop_source stop,sumStop; // the second one ends only a checksum(), when somebody waits for the worker
        MonitorOptions options;
        MonitorStats stats;
        QString acceptedFolder;
        // Call only while holding mutex. Never carry an old folder's identities. Another photo of the same folder keeps them, so
        // that what changes around a step is still seen as a change.
        void establishScope(quint64 value,const QString& folder) {
            if(acceptedScope==value)return;
            acceptedScope=value;acceptedImage={};
            if(acceptedFolder==folder)return;
            acceptedFolder=folder;accepted.reset();acceptedParent.reset();
        }
        void remember(const Observation& value) {
            establishScope(value.scope,value.directory);
            if(value.after&&value.after->complete)accepted=value.after;
            if(value.parentAfter&&value.parentAfter->complete)acceptedParent=value.parentAfter;
            acceptedImage=value.imageAfter;
        }
    };
    class Worker final : public QThread {
        std::shared_ptr<State> state;
        // The last look at the folder and its parent as it was, and as it was told (withNumbersTold()). The same nearly everywhere.
        struct Look { std::shared_ptr<const Snapshot> was,told; };
        Look folderLook,parentLook;
    public:
        explicit Worker(std::shared_ptr<State> value):state(std::move(value)){}
        void run() override {
            QObject context;QFileSystemWatcher watcher;QTimer poll;
            QElapsedTimer clock;clock.start();
            Request scope;
            QString registeredDirectoryIdentity,registeredParentIdentity;
            Revision registeredDirectoryEntry,registeredParentEntry;
            bool dirty{},fileEvent{},forced{},baselinePending{};qint64 firstDirty{},lastDirty{},lastProbe=-2000,retryDelay=2000;
            bool folderEvent{},newFolder{};qint64 lastRead{};
            std::shared_ptr<const Snapshot> folderNow,parentNow; // the last look at scope.directory
            bool covered{};        // both are being watched, so their events can be relied on
            bool folderCoverage{}; // `coverage` without the photo: what can be watched is
            quint64 revision{};
            bool onlyAbove{}; // a look is due because of the parent, and of nothing else
            std::optional<std::uint64_t> sum; // the checksum() of scope.directory when it was last compared
            bool gap{}; // since its last complete look, one didn't get to the end
            const auto mark=[&](bool file,bool above=false) {
                const auto now=clock.elapsed();if(!dirty)firstDirty=now;
                onlyAbove=above&&(!dirty||onlyAbove);
                dirty=true;lastDirty=now;fileEvent=fileEvent||file;
            };
            QObject::connect(&watcher,&QFileSystemWatcher::fileChanged,&context,[&]{mark(true);});
            QObject::connect(&watcher,&QFileSystemWatcher::directoryChanged,&context,[&](const QString& path){
                folderEvent=folderEvent||path==scope.directory;mark(false,path!=scope.directory);
            });
            QObject::connect(&poll,&QTimer::timeout,&context,[&] {
                Request latest;bool changed=false;
                {
                    std::lock_guard guard(state->mutex);
                    if(state->closed){quit();return;}
                    if(state->changed){latest=state->request;state->request.force=false;state->changed=false;changed=true;}
                }
                if(changed) {
                    const bool newScope=latest.scope!=scope.scope;
                    if(newScope&&!latest.force&&nextImage(latest,scope,watcher,folderNow,parentNow,folderCoverage,revision,folderEvent,newFolder,fileEvent)) {
                        baselinePending=false;
                        // While photos follow each other, the look that only backs up the folder's own events waits, but not for long,
                        // and not if the last one was cut short.
                        if(covered&&folderNow->complete&&!dirty&&clock.elapsed()-lastRead<10000)lastProbe=clock.elapsed();
                        return;
                    }
                    if(newScope) {
                        newFolder=newFolder||latest.directory!=scope.directory;
                        if(latest.directory!=scope.directory){folderEvent=false;sum.reset();gap=false;}
                        scope=latest;fileEvent=false;baselinePending=true;
                        retryDelay=2000;
                        if(!watcher.files().isEmpty())watcher.removePaths(watcher.files());
                        if(!watcher.directories().isEmpty())watcher.removePaths(watcher.directories());
                    }
                    forced=forced||latest.force;mark(false);
                    // A new scope needs its baseline immediately, before ordinary events.
                    if(newScope)firstDirty=lastDirty=clock.elapsed()-500;
                }
                if(scope.directory.isEmpty())return;
                const auto now=clock.elapsed();
                if((!dirty||onlyAbove)&&now-lastProbe>=retryDelay)mark(false);
                if(!dirty||(!forced&&now-lastDirty<120&&now-firstDirty<500))return;
                dirty=false;
                const auto cancellation=state->stop.get_token();
                // Other programs may change the parent all the time, for example a folder for temporary files. A folder that is too large
                // for a look isn't read again for that while it is there, and the same one with the same names. If it was renamed, moved,
                // deleted, replaced or is back, it isn't.
                const bool same=std::exchange(onlyAbove,false)&&!forced&&folderNow&&folderNow->directory==scope.directory&&!folderNow->complete&&isAsBefore(scope.directory);
                if(!same)lastProbe=now;
                std::shared_ptr<const Snapshot> lookedAt;
                if(!same) {
                    auto read=std::make_shared<Snapshot>(state->options.read(scope.directory,cancellation));
                    read->numbersLast=read->revision.known&&numbersLast(scope.directory);
                    lookedAt=std::move(read);
                }
                // Normalize before probing: on POSIX, missing-folder/.. cannot
                // be traversed after the folder was renamed or deleted.
                const auto parentPath=QDir::cleanPath(QDir(scope.directory).absolutePath()+"/..");
                auto parentLookedAt=std::make_shared<const Snapshot>(state->options.read(parentPath,cancellation));
                if(cancellation.stop_requested())return;
                const auto current=same?folderNow:tell(folderLook,std::move(lookedAt)),currentParent=tell(parentLook,std::move(parentLookedAt));
                const auto last=std::exchange(folderNow,current);parentNow=currentParent;
                const bool readable=current->revision.known&&!current->missing,first=!same&&(!last||last->directory!=current->directory);
                Change change{};
                if(!same&&!first&&!current->complete) {
                    if(folderEvent||last->complete||last->revision!=current->revision||last->entryRevision!=current->entryRevision) {
                        // What is written while this is told isn't missed: the next look has nothing to compare with, and tells it once more.
                        change=Change::Seen;sum.reset();
                    } else change=readable?compare(sum,scope.directory,current->numbersLast):Change::Unknown;
                    // Something was written during the look, for example a mark. A complete look follows, and says by itself what it was.
                    if(current->end==Snapshot::End::Whole)change=std::min(change,Change::Unknown);
                }
                // At most directory, its parent and current image. Remove obsolete native
                // registrations, then rearm names dropped after an atomic replace.
                QStringList wanted;
                if(current->revision.known&&current->revision.directory)wanted<<scope.directory;
                if(currentParent->revision.known&&currentParent->revision.directory)wanted<<parentPath;
                auto currentImage=scope.image.isEmpty()?Revision{}:probe(native(scope.image));
                keepImageNumber(currentImage,scope);
                if(currentImage.known)wanted<<scope.image;
                wanted.removeDuplicates();
                wanted.removeIf([](const QString& path){return !watchable(path);});
                const bool nativeEnabled=state->options.registerNative&&
                    (!state->options.registrationGate||state->options.registrationGate->load());
                auto registered=watcher.files()+watcher.directories();
                // A retained alias spelling can now denote another native object.
                // Rebind its watch (and the image below it) before claiming coverage.
                const auto directoryIdentity=current->revision.identity();
                const auto parentIdentity=currentParent->revision.identity();
                const bool directoryRebound=registered.contains(scope.directory)&&
                    (directoryIdentity!=registeredDirectoryIdentity||
                     (current->entryRevision.link&&current->entryRevision!=registeredDirectoryEntry));
                const bool parentRebound=registered.contains(parentPath)&&
                    (parentIdentity!=registeredParentIdentity||
                     (currentParent->entryRevision.link&&currentParent->entryRevision!=registeredParentEntry));
                if(directoryRebound) {
                    watcher.removePath(scope.directory);
                    if(registered.contains(scope.image))watcher.removePath(scope.image);
                }
                if(parentRebound)watcher.removePath(parentPath);
                registered=watcher.files()+watcher.directories();
                for(const auto& path:registered)if(!nativeEnabled||!wanted.contains(path))watcher.removePath(path);
                registered=watcher.files()+watcher.directories();
                if(nativeEnabled)for(const auto& path:wanted)if(!registered.contains(path))watcher.addPath(path);
                registered=watcher.files()+watcher.directories();
                if(registered.contains(scope.directory)) {
                    registeredDirectoryIdentity=directoryIdentity;registeredDirectoryEntry=current->entryRevision;
                }
                if(registered.contains(parentPath)) {
                    registeredParentIdentity=parentIdentity;registeredParentEntry=currentParent->entryRevision;
                }
                bool coverage=current->revision.known&&current->revision.directory&&!current->revision.link&&
                    currentParent->revision.known&&currentParent->revision.directory&&!currentParent->revision.link;
                covered=coverage&&registered.contains(scope.directory)&&registered.contains(parentPath); // without the photo
                folderCoverage=coverage;
                for(const auto& path:wanted)if(path!=scope.image)folderCoverage=folderCoverage&&registered.contains(path);
                if(!scope.image.isEmpty())coverage=coverage&&currentImage.known&&!currentImage.directory;
                for(const auto& path:wanted)coverage=coverage&&registered.contains(path);
                // Delay is measured from completion, so an expensive/stalled
                // scan cannot turn periodic recovery into a continuously busy loop.
                if(!same) {
                    lastProbe=lastRead=clock.elapsed();
                    retryDelay=nextWait(retryDelay,lastProbe-now,coverage,*current);
                }
                std::shared_ptr<const Snapshot> before,parentBefore;
                Revision imageBefore;
                {
                    std::lock_guard guard(state->mutex);
                    if(state->closed)return;
                    state->establishScope(scope.scope,scope.directory);
                    before=state->accepted;parentBefore=state->acceptedParent;imageBefore=state->acceptedImage;
                    // Seed the first complete identities even if the receiver has not
                    // consumed a publication. Partial observations never erase them.
                    if(!state->accepted&&current->complete)state->accepted=current;
                    if(!state->acceptedParent&&currentParent->complete)state->acceptedParent=currentParent;
                    if(!state->acceptedImage.known)state->acceptedImage=currentImage;
                }
                // `before` says what has changed since. Not if a look in between didn't get to the end: then it can be long ago, and somebody
                // may have been told of what has gone again.
                if(!same&&current->complete) {
                    if(!first&&!last->complete&&(gap||!before))change=Change::Seen;
                    gap=false;
                } else if(!same)gap=gap||current->end!=Snapshot::End::Whole;
                Observation result{scope.scope,++revision,scope.directory,scope.image,
                    before,current,parentBefore,currentParent,fileEvent,forced,coverage};
                result.imageBefore=imageBefore;result.imageAfter=currentImage;
                result.subsequent=!baselinePending;result.baseline=baselinePending;baselinePending=false;
                result.looked=!same;result.change=change;
                result.folderEvent=std::exchange(folderEvent,false);result.newFolder=std::exchange(newFolder,false);
                // Identity matching is worker work too. Retain only the two paths
                // needed by the controller, not another unbounded history/map.
                // The photo that was there when it was opened is no other's new name, whatever its name meant before.
                if(before&&!scope.image.isEmpty()&&!(imageBefore.known&&imageBefore==currentImage))
                    result.renamedImage=renames(*before,*current).value(key(scope.image));
                if(parentBefore)
                    result.renamedDirectory=renames(*parentBefore,*currentParent).value(key(scope.directory));
                fileEvent=forced=false;
                publish(std::move(result),int(registered.size()),!same);
                // The next look compares with this. Nobody waits for it, so what the first look found was told before.
                if(first&&!current->complete&&readable){compare(sum,scope.directory,current->numbersLast);lastProbe=lastRead=clock.elapsed();}
            });
            poll.start(50);exec();
        }
    private:
        static std::shared_ptr<const Snapshot> tell(Look& last,std::shared_ptr<const Snapshot> now) {
            auto told=last.was?withNumbersTold(*last.was,*last.told,*now):nullptr;
            if(told)told->really=now;
            last.was=now;
            if(told)last.told=std::move(told);else last.told=std::move(now);
            return last.told;
        }
        Change compare(std::optional<std::uint64_t>& sum,const QString& directory,bool numbers) {
            std::stop_token stop;
            {
                std::lock_guard guard(state->mutex);
                if(state->closed||state->changed)return Change::Later;
                state->sumStop=std::stop_source{};stop=state->sumStop.get_token();
            }
            const auto now=checksum(directory,numbers,stop);
            if(!now&&stop.stop_requested())return Change::Later; // `sum` stays, so nothing is lost
            const bool as=now&&sum&&*now==*sum,known=now&&sum;
            sum=now;
            return as?Change::None:known?Change::Seen:Change::Unknown;
        }
        bool isAsBefore(const QString& directory) const {
            if(!folderLook.was||folderLook.was->directory!=directory||!folderLook.was->revision.known)return false;
            Revision entry;
            return directoryProbe(native(directory),&entry)==folderLook.was->revision&&entry==folderLook.was->entryRevision;
        }
        void keepImageNumber(Revision& image,const Request& of) {
            if(!folderLook.was)return;
            Revision own;
            {
                std::lock_guard guard(state->mutex);
                if(state->acceptedScope==of.scope)own=state->acceptedImage;
            }
            tellNumber(image,key(of.image),*folderLook.was,*folderLook.told,own,[&]{return glancelot::detail::numbersOf(native(of.image));});
        }
        // The next photo of the folder that is watched already: only the photo is looked at and watched, and the last look at the
        // folder serves as its baseline. False if that can't be: the folder is then read as for any new place.
        bool nextImage(const Request& latest,Request& scope,QFileSystemWatcher& watcher,const std::shared_ptr<const Snapshot>& folder,
                       const std::shared_ptr<const Snapshot>& parent,bool folderCoverage,quint64& revision,bool& folderEvent,bool& newFolder,bool& fileEvent) {
            if(!folder||!parent||latest.image.isEmpty()||latest.directory.isEmpty()||latest.directory!=scope.directory)return false;
            auto image=probe(native(latest.image));
            keepImageNumber(image,latest);
            if(!image.known||(folder->complete&&!folder->entries.contains(key(latest.image))))return false;
            const bool nativeEnabled=state->options.registerNative&&(!state->options.registrationGate||state->options.registrationGate->load());
            if(scope.image!=latest.image&&watcher.files().contains(scope.image))watcher.removePath(scope.image);
            // A photo that can't be watched at all doesn't count as one that isn't: the regular look sees to it.
            const bool canBeWatched=watchable(latest.image);
            if(nativeEnabled&&canBeWatched&&!watcher.files().contains(latest.image))watcher.addPath(latest.image);
            const auto registered=watcher.files()+watcher.directories();
            Observation result{latest.scope,++revision,latest.directory,latest.image,{},folder,{},parent};
            result.coverage=folderCoverage&&!image.directory&&(!canBeWatched||registered.contains(latest.image));
            result.baseline=true;result.imageAfter=image;
            result.folderEvent=std::exchange(folderEvent,false);result.newFolder=std::exchange(newFolder,false);
            scope=latest;fileEvent=false;
            {
                std::lock_guard guard(state->mutex);
                if(state->closed)return true;
                state->establishScope(latest.scope,latest.directory);
                result.before=state->accepted;result.parentBefore=state->acceptedParent;
                state->acceptedImage=image;
            }
            publish(std::move(result),int(registered.size()),false);
            return true;
        }
        void publish(Observation result,int handles,bool read) {
            std::lock_guard guard(state->mutex);
            if(state->closed)return;
            if(read)++state->stats.snapshots;
            state->stats.maxHandles=std::max(state->stats.maxHandles,handles);
            if(state->publication&&state->publication->scope==result.scope) {
                result.fileEvent=result.fileEvent||state->publication->fileEvent;
                result.forced=result.forced||state->publication->forced;
                result.baseline=result.baseline||state->publication->baseline;
                result.subsequent=result.subsequent||state->publication->subsequent;
            }
            if(state->publication&&state->publication->directory==result.directory) { // also from before a step
                result.folderEvent=result.folderEvent||state->publication->folderEvent;
                result.newFolder=result.newFolder||state->publication->newFolder;
                result.looked=result.looked||state->publication->looked;
                result.change=std::max(result.change,state->publication->change);
            }
            state->publication=std::move(result);
            if(!state->publicationQueued) {
                state->publicationQueued=true;
                QMetaObject::invokeMethod(state->receiver,[shared=state] {
                    std::optional<Observation> value;
                    {
                        std::lock_guard guard(shared->mutex);
                        if(shared->closed)return;
                        value=std::move(shared->publication);shared->publication.reset();shared->publicationQueued=false;
                        if(value) {
                            ++shared->stats.publications;
                            if(!shared->options.manualBaseline&&value->scope==shared->request.scope)
                                shared->remember(*value);
                        }
                    }
                    if(value)shared->accept(std::move(*value));
                },Qt::QueuedConnection);
            }
        }
    };
    std::shared_ptr<State> state=std::make_shared<State>();
    Worker* worker{};
    QString directory,image;quint64 scope{};
public:
    Monitor(QObject* receiver,std::function<void(Observation)> accept,MonitorOptions options={}) {
        state->receiver=receiver;state->accept=std::move(accept);
        state->options=std::move(options);
        worker=new Worker(state);
        QObject::connect(worker,&QThread::finished,worker,&QObject::deleteLater);
        worker->start();
    }
    ~Monitor() {
        {
            std::lock_guard guard(state->mutex);state->closed=true;state->stop.request_stop();state->sumStop.request_stop();
            state->publication.reset();state->accept={};
        }
        worker->quit();
        // A blocked native call owns only shared/by-value worker data. It cannot
        // retain the controller or force unbounded GUI shutdown waiting.
        if(worker->wait(250))delete worker;
    }
    quint64 setScope(const QString& folder,const QString& file,bool restart=false) {
        if(!restart&&key(folder)==key(directory)&&key(file)==key(image))return scope;
        directory=folder;image=file;++scope;
        std::lock_guard guard(state->mutex);state->request={folder,file,scope,false};state->changed=true;state->sumStop.request_stop();
        return scope;
    }
    void refresh() {
        std::lock_guard guard(state->mutex);state->request={directory,image,scope,true};state->changed=true;state->sumStop.request_stop();
    }
    // A busy controller acknowledges only after reconciliation. Later worker
    // matches then still use the earliest unprocessed identity baseline.
    void acknowledge(const Observation& value) {
        std::lock_guard guard(state->mutex);
        if(state->closed||value.scope!=scope)return;
        state->remember(value);
    }
    quint64 generation() const{return scope;}
    MonitorStats stats()const{std::lock_guard guard(state->mutex);return state->stats;}
};
}
