#include "glancelot/perf_trace.hpp"
#include "../core/perf_context.hpp"
#include "../core/link_policy.hpp"
#include "../core/photo_extensions.hpp"
#include "file_clipboard.hpp"
#include "fs_monitor.hpp"
#include <QPointer>
#include "fs_source_token.hpp"
#include "resource_ledger_setup.hpp" // E1
#include <QClipboard>
#include <QGuiApplication>
#include <QScreen>
#include <QSet>
#include <QWindow>
#include <QMimeData>
#include "glancelot/viewer_controller.hpp"
#include "glancelot/seen_files.hpp"
#include "compare_controller.hpp"
#include "decode_cache.hpp"
#include "decode_client.hpp"
#include "decode_ladder.hpp"
#include "decoder_ahead.hpp"
#include "online_fetch.hpp"
#include "opened_online.hpp"
#include "glancelot/raw_preview.hpp"
#include "glancelot/command_registry.hpp"
#include "binding_validation.hpp"
#include "key_input.hpp"
#include "recovery_session.hpp"
#include "recovery_tabs.hpp"
#include "display_text.hpp"
#include "drive_look.hpp" // E4
#include "recovery_ux.hpp"
#include "restore_offer.hpp" // B9 (F057)
#include "window_claim_guard.hpp"
#include "glancelot/io_scheduler.hpp"
#include "glancelot/filter_state.hpp"
#include "glancelot/navigation.hpp"
#include "../core/sort_keys.hpp"
#include "metadata_keys.hpp"
#include "sidecar_service.hpp" // C1B
#include "culling_controller.hpp" // C2A
#include "glancelot/settings_file.hpp"
#include "settings_keys.hpp"
#include "settings_retry.hpp"
#include "glancelot/platform_integration.hpp"
#include "name_guard.hpp"
#include "shared_file_read.hpp"
#include "glancelot/metadata_model.hpp"
#include "metadata_payload.hpp"
#include <QtConcurrent/QtConcurrentRun>
#include <QDir>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLocale>
#include <QProcess>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <QElapsedTimer>
#include <QTimer>
#include <QThreadPool>
#include <QUrl>
#include <QCoreApplication>
#include <algorithm>
#include <cmath>
#include <functional>
#include <deque>
#include <stop_token>
#include <utility>
#include <limits>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace glancelot;
namespace {
using glancelot::bindings::usableShortcut;
using glancelot::bindings::bindingsCollide;
using glancelot::bindings::findCommand;
using glancelot::bindings::usableBindings;
void trace(const char* event) {
    const auto path=qEnvironmentVariable("GLANCELOT_TRACE_FILE");
    if(path.isEmpty())return;
    QFile file(path);if(file.open(QIODevice::Append)) { file.write(event);file.write("\n"); }
}
std::filesystem::path nativePath(const QString& path) {
#ifdef Q_OS_WIN
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(QFile::encodeName(path).constData());
#endif
}
QString displayPath(const std::filesystem::path& path) {
#ifdef Q_OS_WIN
    return QString::fromStdWString(path.native());
#else
    return QFile::decodeName(path.native().c_str());
#endif
}
const auto registry=glancelot::commandRegistry();
// True when `folder` is `root` or below it (separator-aware; case-insensitive on Windows).
bool insideRoot(const QString& root, const QString& folder) {
    auto key=[](const QString& path){ auto value=QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
        value=value.toLower();
#endif
        return value; };
    const QString r=key(root),f=key(folder);
    if(r.isEmpty()||f.isEmpty())return false;
    return f==r||(f.startsWith(r)&&(r.endsWith(QLatin1Char('/'))||f.at(r.size())==QLatin1Char('/')));
}
QString configDirectory() {
    const QString override = qEnvironmentVariable("GLANCELOT_CONFIG_DIR");
    return override.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) : override;
}
QString sortKeyName(glancelot::SortKey key) {
    switch (key) {
    case glancelot::SortKey::Modified: return "modified";
    case glancelot::SortKey::Size: return "size";
    case glancelot::SortKey::Shuffle: return "shuffle";
    case glancelot::SortKey::Captured: return "captured";
    case glancelot::SortKey::Dimensions: return "dimensions";
    default: return "name";
    }
}
bool validWheelAction(const QString& action) {
    return action=="navigate" || action=="zoom" || action=="pan" || action=="pan-horizontal";
}
BoundaryMode boundaryValue(const QString& value) {
    return value == "stop" ? BoundaryMode::Stop : value == "loop" ? BoundaryMode::LoopFolder : BoundaryMode::ContinueTree;
}
}

struct ViewerController::Private {
    ViewerController* q;
    QImage image;
    QString path, status{"Open a photo to begin."}, boundary{"continue"}, wheel{"navigate"};
    QString directoryError,monitorError;
    bool loading{}, imageReady{}, filmstrip{true}, tree{}, treePin{};
    bool hiddenItems{}; // UX-17
    qreal textScale{1.0};
    bool reducedMotion{false};
    bool highContrast{false}, largeTargets{false};
    bool exactPixels{false};
    quint64 generation{}, navigationGeneration{};
    quint64 revealRequest{};              // the newest "Reveal in File Manager"
    Navigator nav;
    glancelot::FilterSpec filter;
    QJsonObject bindings;
    QJsonObject confirmedBindings;
    // commands() is made once for each state of the shortcuts and each language. A loop in QML over a list property reads the whole
    // property again for each element, and making the list for each read was the largest single cost of opening a window.
    struct Language final:QObject {
        bool changed{};
        bool eventFilter(QObject* watched,QEvent* event) override {
            if(event->type()==QEvent::LanguageChange&&watched==QCoreApplication::instance())changed=true;
            return false;
        }
    } language;
    QVariantList commandRows;
    QJsonObject commandRowsFor;
    // INPUT-02: explicit modifier -> action entries. "none" lives in `wheel`; an unset "alt" follows it.
    QJsonObject wheelModifiers{{"ctrl","zoom"},{"shift","pan-horizontal"}};
    glancelot::detail::DecoderAhead decoderAhead; // DECODER-AHEAD: before the client that takes from it
    // EN-12: the foreground decoder session; fenced against `generation`.
    glancelot::detail::DecodeClient decodeClient{q,[this]{return generation;},[this]{notifyIoStatsChanged();}};
    glancelot::detail::DecodeClient fullClient{q,[this]{return generation;},[this]{notifyIoStatsChanged();}}; // startEarlyFull()
    // A photo that is pinned, or held by the output, and was still scaled when the user went on to another one: decodeHeld().
    // Its session does not end with the selection.
    glancelot::detail::DecodeClient heldClient{q,[]{return quint64(1);},[this]{notifyIoStatsChanged();}};
    quint64 heldRevision{};              // the photo it decodes
    quint64 heldWanted{};                // the user zoomed past the pixels of this one, so it goes first
    int heldCancels{};                   // steps that stopped it; after two it runs on beside the photo on screen
    bool heldDelivered{},heldBackoff{},heldSaidMemory{};
    QSet<quint64> heldLost;              // cannot be had: the file changed or can't be read
    QTimer heldRetry;
    qint64 perfQueued{-1}, perfDecoding{-1};
    quint64 perfGeneration{};
    bool perfFirstDecode{true},perfRevisionProbe{};
    bool lastDecodeCacheHit{false};
    std::uint8_t perfFlags{};
    void finishDecodeTrace(std::uint8_t flags, std::uint64_t bytes = 0) {
        using namespace glancelot::perf;
        glancelot::perf::detail::finish(perfRevisionProbe ? Stage::CacheLookup : perfDecoding >= 0 ? Stage::Decode : Stage::DecodeQueue, perfGeneration,
            perfDecoding >= 0 ? perfDecoding : perfQueued, std::uint8_t(perfFlags | flags), bytes);
        perfQueued = perfDecoding = -1;
    }
    // DECODE-TIER: what `image` is. `shownGeneration` is the generation it was applied under, so that the apply rule compares
    // tiers only within one selection.
    DecodeTier shownTier{DecodeTier::Full};
    int shownBucket{};
    QSize shownSource;                    // the whole photo's size as displayed; empty when unknown
    QVariantMap shownColour;
    QString shownToken;
    QString shownContents;               // contentsOf() for the photo on screen
    glancelot::detail::PictureFacts shownFacts; // of its file
    int shownPictures{};                  // in its file: 1, or 2 for two or more; 0: not known
    QString animationStatus;              // what the status said about pictures that can't be shown
    qint64 shownHeld{};                   // what its codec keeps while it decodes
    quint64 shownGeneration{};
    quint64 shownRevision{};              // changes whenever the pixels may show other contents of the file
    enum class CopyRequest { None, Waiting, Dropped } copyRequest{}; // "Copy image" asked for while the photo is still scaled
    bool refinementPending{};             // a Fit is on screen and the whole photo is still to come
    QString firstTierStatus;              // the status its Fit set; a newer message is never overwritten by the refinement
    enum class Step { First, FullInstead, Refine }; // FullInstead: the Fit failed before anything was shown
    struct EarlyFull { quint64 generation; glancelot::detail::DecodeClient::Result result; };
    std::optional<EarlyFull> earlyFull;                               // decoded beside its Fit, waiting for its turn
    std::optional<quint64> earlyWanted;                               // the Fit of this generation runs, and its Full may too
    QTimer earlyTimer{q};                                             // starts that Full
    std::optional<quint64> scaledOnly;    // the photo of this generation is too large to be decoded as a whole
    void forgetEarly() { earlyTimer.stop();earlyWanted.reset(); }
    QElapsedTimer currentSince;                                       // since the first tier of this generation was asked for
    std::optional<Step> earlyStep;                                    // the turn has come, and it is still being decoded
    bool detailRefused{};                 // the photo on screen is scaled because memory was short, not because it can't be read
    bool detailRetrying{};                // full detail is being tried again after that: a second refusal says nothing new
    QString detailStatus;                 // what the first refusal said, replaced once the full detail is there
    QTimer detailRetry;
    // FAILED-OPEN-CLEAR. A failed open clears the canvas. A failed automatic re-read of the photo on screen (another
    // program is often in the middle of saving it) keeps the picture; the reason is published only if no newer attempt
    // starts for kReloadSettleMs, which spans the watcher's next poll.
    QString shownPath;                    // the file whose pixels `image` holds
    glancelot::SeenFile shownSeen;        // and which file that was, for the commands that act on it
    bool reloadOpen{},reloading{},retryRequested{};
    bool photoRetried{}; // E4: a failed photo has been opened again, and the watcher only has to say whether it is still there
    QTimer reloadSettle;
    QString reloadFailure;
    // After the settling time the file is read once more, and only a second refusal is told. While it stands, a cause that
    // can pass without the file changing (locked, unreachable, slow, no memory) is tried again after 2 s, 5 s, then every
    // 15 s. Each of these reads is `rereading`: it keeps the generation, `loading` and the picture, so nothing flickers.
    bool rereading{},reloadTold{};
    QString shortOfMemory; // the file whose open failed for lack of memory: it is read again at the same pace, under its error
    int reloadTries{};
    // A decoder that was stopped keeps its share of the decode memory until its process has ended. A photo that is refused,
    // but has room without those shares, waits and is decoded as soon as there is room. It fails only if that doesn't come.
    static constexpr int kEndingWaitMs=5000;
    qint64 endingBytes{},probedBytes{}; // the shares of the stopped decoders; what the photo books
    std::function<void()> afterEnding;
    std::shared_ptr<glancelot::detail::IoJobLease> waitingPlace; // meanwhile. No bytes, but no large thumbnail takes the room
    QTimer endingWait{q};
    QMetaObject::Connection detailWake; // full detail waits for other jobs
    std::optional<fs_watch::Revision> observedFile; // the current file as the watcher last saw it; no value until it reports
    bool observedGone{};
    QTimer decodeStart;
    bool decodeAwaitingBaseline{},decodeStartedWithoutBaseline{};
    QString lateLook; // the file as the watcher's late first look saw it, while the decode that began before that still runs
    // CLOUD-FILES. The content of this photo is only online, so reading it would download it. That happens only for a person who
    // asked for this very photo, and after a step only when they stay on it: a held key downloads nothing on its way.
    enum class Wish { None, Stay, Now };
    std::optional<Wish> nextWish;         // for the next open(), which decides by itself without one
    Wish wish{};                          // for the photo of this generation
    bool keepReason{};                    // the same photo is opened again because something about it has changed on disk
    QString offerReason;                  // why it isn't here: what stopped or failed the last download, until somebody asks again
    bool sameOnDisk{};                    // it is opened again, and its size and its time are what they were
    quint64 offered{},fetched{};          // the generation that says how to download it, and the one that has done so
    glancelot::detail::OnlineFetch online{q};
    QTimer fetchRest{q};
    bool quietDecode{}; // EN-11: a late-baseline refresh of a shown image keeps the newer status line.
    std::unique_ptr<fs_watch::Monitor> monitor;
    std::optional<fs_watch::Observation> pendingObservation;
    std::shared_ptr<const fs_watch::Snapshot> folderLook; // the last one, whichever photo it was made for
    quint64 observationRevision{};
    QString changedFolder; // key: a look says that it has changed, or may have, and nobody has been told yet
    fs_watch::Change folderChange{};                   // which of the two
#ifdef GLANCELOT_FS_WATCH_TESTING
    std::optional<fs_watch::ControllerTestHooks> testHooks=fs_watch::controllerTestHooks?
        std::optional{*fs_watch::controllerTestHooks}:std::nullopt;
#endif
    glancelot::detail::DecodeCache cache{[this]{notifyCacheChanged();}};
    bool cacheNotificationPending{},ioNotificationPending{};
    // C3: photos side by side. It decodes with a client of its own, fenced by its own counter.
    bool goneByItself{};                  // a file that vanished, not one that was deleted here
    glancelot::CompareController compare{compareViewer()};
    glancelot::CompareController::Viewer compareViewer() {
        glancelot::CompareController::Viewer viewer;
        viewer.path=[this]{return path;};
        viewer.folder=[this]{return q->directory();};
        viewer.stays=[this]{return staysHere();};
        viewer.loading=[this]{return loading;};
        viewer.photo=[this]{return imageReady?photo():glancelot::PhotoImage{};};
        viewer.generation=[this]{return generation;};
        viewer.decodeBytes=[this] {
            quint64 bytes=0;
            for(const auto* client:{&decodeClient,&fullClient,&heldClient})if(client->active())bytes+=client->need().total();
            return bytes;
        };
        viewer.decoding=[this]{return decoding();};
        viewer.working=[this](bool begins) {
            if(begins)cancelLookahead();
            else if(!loading&&imageReady&&navigationReady)scheduleLookahead();
        };
        viewer.facts=[](const glancelot::detail::DecodeClient::Result& result){return facts(result);};
        viewer.contents=[](const QString& file,const glancelot::detail::DecodeClient::Result& result){return contentsOf(file,result);};
        viewer.cachedContents=[](const QString& file,const QString& sourceToken){return contentsOf(file,sourceToken);};
        viewer.seen=[this]{return shownSeen;};
        viewer.incomplete=[this]{return shownFacts.incomplete;};
        viewer.neighbour=[this](const QString& from,int direction,const std::function<bool(const QString&)>& wanted){return neighbour(from,direction,wanted);};
        viewer.cacheChanged=[this]{notifyCacheChanged();notifyIoStatsChanged();};
        viewer.slot=[this]{return slot;};
        viewer.cache=&cache;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks) {
            viewer.program=testHooks->decoderProgram;viewer.arguments=testHooks->decoderArguments;
            viewer.deadlineMs=testHooks->foregroundDeadlineMs;
            viewer.started=[this](QProcess* process,const QString& purpose,const QString& file){if(testHooks->workerStarted)testHooks->workerStarted(process,purpose,file);};
        }
#endif
        return viewer;
    }
    // C2B: what next, previous and the comparison pass by: the name filter and the one by marks. By value, for a worker.
    struct ShownOnly {
        glancelot::FilterSpec name;glancelot::MarkPassPtr marks;
        bool active() const { return name.isActive()||marks; }
        bool passesName(const std::filesystem::path& file) const { return !name.isActive()||name.matches(displayPath(file.filename())); }
        bool passes(const std::filesystem::path& file) const { return passesName(file)&&(!marks||marks->shows(displayPath(file))); }
    };
    ShownOnly shownOnly() const { return {filter,culling.pass()}; }
    QString neighbour(const QString& from,int direction,const std::function<bool(const QString&)>& wanted) const {
        const auto& files=nav.snapshot().files;
        auto at=std::find(files.begin(),files.end(),nativePath(from));
        if(at==files.end())at=std::find_if(files.begin(),files.end(),[name=fs_watch::key(from)](const std::filesystem::path& file){return fs_watch::key(displayPath(file))==name;});
        if(at==files.end())return {};
        const auto shown=shownOnly();
        for(auto row=std::ptrdiff_t(at-files.begin())+direction;row>=0&&row<std::ptrdiff_t(files.size());row+=direction) {
            const auto& file=files[std::size_t(row)];
            if(!shown.passes(file))continue;
            if(const auto name=displayPath(file);wanted(name))return name;
        }
        return {};
    }
    QString storageProfile{"auto"};
    struct NavigationResult { Navigator navigator; std::optional<std::filesystem::path> destination; QString message; bool directoryVisit{}, directoryFailed{}, sortCompletion{}, firstPhoto{}, orderComplete{}, folderLost{}, folderDenied{}; bool step{}; /* somebody steps to it */ };
    // `stepIn`: the folder that the job only steps in, so it takes the order that shows there without waiting (SortKeyScope).
    struct NavigationJob { quint64 token{}, sequence{}; bool scan{}; std::function<NavigationResult()> work; QString emptyMessage; QString stepIn{}; };
    // F-123: the search for the next folder ahead has navigationPool to itself, and what the person asked for has stepPool. So a
    // step never waits for a search that hangs on a slow drive.
    QThreadPool* navigationPool=new QThreadPool;
    QThreadPool* stepPool=new QThreadPool;
    // F002 path completion: one bounded folder listing at a time; a newer request cancels the older one.
    std::stop_source completionStop;
    quint64 completionGeneration{};
    bool navigationBusy{}, navigationReady{};
    bool navigationSettling{}; // a finished job's result is being applied (its destination is handed to open() before this clears)
    std::deque<std::pair<int,bool>> navigationIntents;
    bool navigationOpen{},cacheReuseAllowed{};
    std::optional<NavigationJob> pendingNavigation;
    std::stop_source navigationStop;
    // E4. A job that hangs on a drive that doesn't answer never holds up the next request: that one gets a thread of its own, and what
    // the old job brings later is dropped. The pool gets its place back then.
    static constexpr int kStuckMs=500,kMostStuck=3;
    QTimer stuckNavigation{q};
    quint64 navigationRun{};                           // of the job whose result counts
    std::shared_ptr<std::atomic_bool> navigationStarted; // whether that one has its thread yet
    quint64 navigationSequence{};                      // and which one it is
    quint64 stepJob{};                                 // that of the last step which began to run; a newer press may wait behind it
    int stuckMs{kStuckMs};
    int stuckRuns{};
    glancelot::SortSpec sortSpec;
    bool sortSaved{true};
    bool sortSavePending{};
    QString sortFeedbackPrefix, sortFeedback;
    QString sortingFeedback;                           // said while an order is on its way
    // META-ROLES. Date taken and dimensions need every photo's header. They are read away from the navigation worker, so that steps
    // go on in the order that shows, and the folder is sorted when they are in.
    std::unique_ptr<glancelot::SortKeyLease> sortKeys; // held for the folder that is shown
    QThreadPool* sortKeyPool=new QThreadPool;          // abandoned like the navigation pool
    std::stop_source sortKeyStop;
    QString sortKeyFolder;                             // the folder whose first order is being waited for
    bool sortKeysComplete{};                           // a whole order replaced a partial one and is to be shown
    // STEP-WITHOUT-LISTING. Next and Previous go through the order that `nav` holds. Whatever says that the folder has changed since
    // (the watcher, a step that found a photo gone, this app's own file operations) has it listed once more in the background, and
    // the new order is taken between two steps.
    std::stop_source orderStop;
    quint64 orderGeneration{};                         // of the listing that is wanted; the result of any other is dropped
    bool orderBusy{},orderAgain{};                     // one runs; the folder has changed since it began
    bool orderCompletes{};                             // it brings the whole order for sortKeysComplete
    std::shared_ptr<const glancelot::FolderOrder> freshOrder; // listed; kept until `nav` has it or something newer
    bool freshCompletes{};
    QString orderDoubt;                                // the folder that has changed, when only a listing can say how
    QString seenFolder; std::uint64_t seenStamp{};     // when the watcher last saw its folder change
    std::uint64_t askedStamp{},askedSerial{};          // for which change, and for which outdated order, a listing was asked for
    // One listing at a time, and a pause after each (relistPause). A listing that is due waits for the pause to end.
    QTimer orderDue{q};
    QDeadlineTimer orderPause;                         // over
    QElapsedTimer orderClock;                          // since the listing that runs began
    bool orderNow{};                                   // the next one doesn't wait: F5, this app's own changes, the folder is back
    int orderFailures{};                               // in a row
    QString lookedFolder; bool lookedWell{};           // whether the watcher's last look reached its folder
    // E4. Gone: the folder isn't there, but the one above it is. Lost: that one isn't either, or it still lists the folder (a mount
    // that doesn't answer), so the drive or share is away.
    enum class Reach { Well, Gone, Lost };
    Reach lookedReach{Reach::Well};
    glancelot::RecoveryUx recoveryUx;
    // The photo that could not be opened. `drive`: it could be its drive's fault.
    struct Failure { QString path,formatItem; bool helps{},drive{},lost{}; } failure;
    // What skipStep() has found, and for which place.
    struct SkipPlace {
        SharedFiles files; int row{-1}; bool loop{}; QString pattern; bool exact{}; quint64 marks{};
        bool operator==(const SkipPlace& other) const { return &files.list()==&other.files.list()&&row==other.row&&loop==other.loop&&pattern==other.pattern&&exact==other.exact&&marks==other.marks; }
    } skipPlace;
    static constexpr int kSkipAtOnce=500;
    int skipWay{};quint64 skipAsked{};
    using Move=glancelot::RecoveryUx::Move;            // the person's newest one: recoveryUx.newest()
    using End=glancelot::RecoveryUx::End;
    bool unavailableDenied{};                          // the unavailable tab's folder is there, but can't be read
    // A folder that had just changed when it was listed is listed once more when its time of change can tell the next change.
    static constexpr int kOrderSettleMs=3200;          // longer than FolderOrder::recent looks back
    QTimer orderSettle{q};
    std::uint64_t settlingSerial{};
    QJsonObject pendingSortFields;
    int slot{};
    QString pendingFolder, pendingImage, lastDecodedPath;
    int positionRetries{};
    bool positionDirty{}, restoreRequested{};
    // F015 tabs: the inactive tabs' locations; the active tab's entry is refreshed from live state whenever it is read,
    // except until the tab has settled. From activateTab(), closeTab() of the active tab or a restore until the target is
    // noted (notePosition(), or a folder without images), live state may still be the previous tab's, so the active
    // tab's location is its stored one, mirrored in pendingFolder/pendingImage.
    using TabRecord=recovery::TabLocation;
    QList<TabRecord> tabList;
    int activeTabIndex{0};
    // E4: that changes when a move arrives, not when one begins. A tab that hasn't arrived keeps its place and its Retry through every
    // move that doesn't arrive either.
    enum class Tab {
        Settled,     // its location is the live one
        Away,        // on its way to the stored one; what is on screen may be the previous tab's
        Unavailable, // it didn't get there, and the view says so, with Retry
        Own,         // its own photo or folder is on screen. Only what is read in that folder settles it
        Taken        // the person went somewhere in it and has arrived. Whatever is read next settles it
    } tab{};
    // Review round 2: open() counts the images it opens and settleOn() records the count. A decode settles the switch only
    // if its image was opened after the switch began. The folder route neither bumps the generation nor cancels a decode
    // of the previous tab still in flight, and a late baseline re-decodes the previous tab's path under a new generation;
    // neither may settle the target on the previous tab's image.
    quint64 openSerial{},settleSerial{};
    // Review round 3 (lead decision). (a) A tab's location changes only from an open or a folder visit in the switch
    // target's own folder, or after the user navigates explicitly in that tab (Tab::Taken); never from a reopen, refresh
    // or reconcile of content that belongs to the previous tab. Reconciles and the tab code itself run as automatic
    // moves, which never count as the user's. (b) When the switch's own folder route fails (or is cancelled) the previous
    // tab's content is retired and the tab is marked unavailable: it keeps its stored location, the view shows that
    // state, and F5 (the placeholder's Retry runs the same command) retries the target.
    int automaticMoves{};
    struct AutomaticMove {
        Private* d; explicit AutomaticMove(Private* p):d(p){++d->automaticMoves;} ~AutomaticMove(){--d->automaticMoves;}
        AutomaticMove(const AutomaticMove&)=delete; AutomaticMove& operator=(const AutomaticMove&)=delete;
    };
    TabRecord liveLocation() const { return {path.isEmpty()?displayPath(nav.snapshot().directory):QFileInfo(path).absolutePath(),path}; }
    TabRecord activeLocation() const { return tab!=Tab::Settled?TabRecord{pendingFolder,pendingImage}:liveLocation(); }
    void settleOn(const TabRecord& target) { pendingFolder=target.folder;pendingImage=target.image;tab=Tab::Away;settleSerial=openSerial;unavailableDenied=false; }
    bool settlesIn(const QString& folder) const { return tab==Tab::Taken||fs_watch::key(folder)==fs_watch::key(pendingFolder); }
    bool away() const { return tab==Tab::Away||tab==Tab::Unavailable; }
    // The unavailable state ends with it; the one-tab row (tabs()) and the placeholder follow it, so listeners are told.
    void setTab(Tab now) { if(std::exchange(tab,now)==Tab::Unavailable&&now!=Tab::Unavailable)emit q->tabsChanged(); }
    void reached(bool own) { if(tab!=Tab::Settled)setTab(own?Tab::Own:Tab::Taken); }
    // Called by every navigation entry point. What the user started is a move with a number (RecoveryUx), which overtakes the one
    // before; a reconcile and the tab code start none. A photo opens at once, and a step goes on from what is on screen, so those
    // have arrived already.
    bool noteUserMove(Move::Kind kind,const QString& folder={}) {
        if(automaticMoves!=0)return false;
        recoveryUx.begin(kind,folder);
        if(!recoveryUx.moving())reached(false);
        return true;
    }
    // The end of every open move. What was on screen is still there, unless the move has arrived. But a tab that hasn't arrived has
    // nothing on screen that belongs to it, so it says that instead.
    void moveEnded(End how) {
        const auto& move=recoveryUx.newest();
        if(how==End::Arrived){reached(move.own());return;}
        if(counts(move.job))stopJobs();
        if(move.kind==Move::Kind::Search&&status==openingFolder(move.folder))status.clear();
        if(how==End::Overtaken)return;
        if(away()){showUnavailable(how==End::Failed&&move.kind!=Move::Kind::Tab?status:QString());return;}
        if(how==End::Cancelled)directoryError.clear();
        listAgain();emit q->stateChanged();
    }
    static QString openingFolder(const QString& folder) { return QCoreApplication::translate("Status","Opening folder %1…").arg(glancelot::detail::displayName(QFileInfo(folder).fileName())); }
    // Whether the result of this navigation job is still waited for.
    bool counts(quint64 job) const { return job!=0&&job==navigationGeneration&&(pendingNavigation||(navigationBusy&&navigationSequence==job)); }
    void stopJobs() {
        navigationStop.request_stop();navigationStop=std::stop_source{};
        ++navigationGeneration;pendingNavigation.reset();navigationIntents.clear();
        if(navigationBusy)stuckNavigation.start(stuckMs/3); // nobody waits for it any more
    }
    // Lists the folder of the photo on screen if a move has kept that from being done.
    void listAgain() {
        if(path.isEmpty()||away()||counts(navigationGeneration))return;
        if(!navigationReady||fs_watch::key(displayPath(nav.snapshot().current))!=fs_watch::key(path))scan(path,generation);
    }
    // Next, Previous and the same for folders go on from what is on screen, and overtake a folder that is still asked for. Nothing of a
    // tab that hasn't arrived is on screen, nor of the last folder at the start: there is nowhere to step from, and the press does nothing.
    // But the photo of a tab opens at once, so a quick press waits for it, and is dropped if it turns out to be gone.
    void step(int direction,bool folderOnly) {
        if(tab==Tab::Away&&recoveryUx.newest().kind==Move::Kind::Tab&&recoveryUx.newest().phase==Move::Phase::Asks&&!navigationReady){navigate(direction,folderOnly);return;}
        if(away()||(restorePending&&path.isEmpty()&&nav.snapshot().directory.empty()))return;
        explicitPositionIntent=true;
        const bool overtakes=recoveryUx.moving();
        noteUserMove(Move::Kind::Step);
        if(overtakes||!navigationReady||(!path.isEmpty()&&folderKey(nav.snapshot().directory)!=fs_watch::key(QFileInfo(path).absolutePath())))listAgain();
        if(overtakes)emit q->stateChanged();
        navigate(direction,folderOnly);
    }
    // C2A, "next unreviewed": a step whose photo has to be found first. Like any step it overtakes a folder that is still asked for.
    void goOnFromHere() {
        if(!recoveryUx.moving()||away()||path.isEmpty())return;
        explicitPositionIntent=true;
        noteUserMove(Move::Kind::Step);listAgain();
        emit q->stateChanged();
    }
    // C3: a comparison is newer than a folder or a step that was asked for before it, here or by another instance, so that doesn't arrive any
    // more. It can also begin in the grid with no photo open. Like a step, it can't overtake a tab: then it is refused, and a press that waits
    // for the tab still counts. A folder that is asked for during the comparison is the newer one again.
    bool staysHere() {
        if(recoveryUx.moving()&&away())return false;
        explicitPositionIntent=true;
        if(counts(stepJob))stopJobs();
        navigationIntents.clear();
        if(away())recoveryUx.begin(Move::Kind::Step); // a tab that can't be reached stays one, and this still has a number
        else noteUserMove(Move::Kind::Step);
        listAgain();
        emit q->stateChanged();
        return true;
    }
    // Why that search can't start: the list is still the previous tab's, or not the one of the folder that the photo is in. What it found
    // there would take the place of this tab's own, and the grid shows the photo's folder already. Empty if it can start.
    // From the canvas the press still counts as one of Next: a folder that is asked for isn't wanted any more. A tab on its way stays so.
    QString searchWaits(bool canvas) {
        const QString folder=path.isEmpty()?QString():QFileInfo(path).absolutePath();
        const bool elsewhere=!path.isEmpty()&&folderKey(nav.snapshot().directory)!=fs_watch::key(folder)&&fs_watch::key(displayPath(nav.snapshot().current))!=fs_watch::key(path);
        if(!away()&&!elsewhere)return {};
        if(tab==Tab::Unavailable&&!recoveryUx.moving())return unavailableText();
        if(canvas)goOnFromHere();
        listAgain(); // as a step does, in case it could not be listed
        return openingFolder(recoveryUx.moving()&&!recoveryUx.newest().folder.isEmpty()?recoveryUx.newest().folder:away()?pendingFolder:folder); // where the window goes
    }
    // Back or Forward has been pressed. Where it goes is known when the drive has answered, and the view stays until then.
    void press(const QString& folder) {
        explicitPositionIntent=true;restorePending=false;
        if(counts(stepJob))stopJobs(); // an older step must not arrive after it, whatever was pressed since
        navigationIntents.clear();
        noteUserMove(Move::Kind::History,folder);
        listAgain();
        directoryError.clear();emit q->stateChanged();
    }
    // And this is where. The remembered photo opens if it is there, otherwise its folder.
    void visit(const QString& folder,const QString& photo) {
        if(!recoveryUx.moving()||recoveryUx.newest().kind!=Move::Kind::History)press(folder);
        else if(counts(recoveryUx.newest().job)){stopJobs();listAgain();} // it has asked for a folder that turned out to be gone
        recoveryUx.aim(folder,photo);
        if(photo.isEmpty()){goToFolder(folder);return;}
        emit q->viewCommand(QStringLiteral("explicit-navigation"));
        recoveryUx.ask();
    }
    void goToFolder(const QString& folder) {
        emit q->viewCommand(QStringLiteral("explicit-navigation")); // R4-N3, see the slideshow block in Main.qml
        listFolder(folder,true,folder.isEmpty());
    }
    // The tab route: the target's image when it still exists, otherwise its folder (whose result may end unavailable).
    // E4: whether it exists is asked away from this thread. The image is opened meanwhile, so that a switch is as quick as ever. From
    // the unavailable state nothing is opened before the answer, or that state would blink at every retry.
    void goToTarget() {
        const QString photo=pendingImage;
        settleSerial=openSerial;
        recoveryUx.begin(Move::Kind::Tab,pendingFolder,photo);
        if(photo.isEmpty()){goToFolder(pendingFolder);return;}
        recoveryUx.ask();
        const AutomaticMove automatic(this);
        if(tab==Tab::Away)q->open(photo);else emit q->stateChanged();
    }
    void retryTarget() {
        const auto& move=recoveryUx.newest();
        if(move.kind==Move::Kind::Tab&&move.phase==Move::Phase::Asks&&recoveryUx.age()<2000)return; // it has only just been asked
        goToTarget();
    }
    // Whether the photo of the open move is there.
    void photoAnswered(bool there) {
        const auto move=recoveryUx.newest();const bool tabs=move.kind==Move::Kind::Tab,shown=tabs&&tab==Tab::Away;
        if(!there) {
            if(shown){++generation;cancel();} // what the decoder would say of a photo that is gone
            goToFolder(move.folder);return;
        }
        recoveryUx.end(End::Arrived);
        if(!shown){const AutomaticMove same(this);if(move.kind==Move::Kind::History)nextWish=Wish::Stay;q->open(move.photo);} // that move, not another one
        emit q->photoOpened(tabs?path:move.photo,false);
        if(tabs)emit q->stateChanged();
        serveStep();
    }
    // The tab didn't arrive: nothing of the previous tab stays on screen or under watch, so nothing can
    // reopen it into this tab. The pending position stays the target's stored location.
    QString unavailableText() const { return QCoreApplication::translate("Status","This tab's folder is unavailable: %1. Retry when it is back, or open another photo.").arg(glancelot::detail::displayName(QDir::toNativeSeparators(pendingFolder))); }
    void showUnavailable(const QString& why) {
        stopJobs();
        ++generation;cancel();
        path.clear();image=QImage{};imageReady=false;loading=false;metadataModel.clear();lastDecodedPath.clear();
        displayManager.updateImage(QString(),QImage(),generation);
        nav=Navigator{};nav.setBoundary(boundaryValue(boundary));dropOrderRefresh();observe();
        tab=Tab::Unavailable;
        status=!why.isEmpty()?why:unavailableText();
        directoryError=status;
        emit q->imageChanged();emit q->filesInvalidated();emit q->tabsChanged();emit q->stateChanged();
    }
    // A slot or claim change replays the position (app/main.cpp:211 retries a busy startup claim on a live window). Mid
    // switch the position is the target's stored location, never the last decoded image, which may be the previous tab's.
    void replayPosition() {
        if(tab==Tab::Settled){if(!lastDecodedPath.isEmpty())notePosition(lastDecodedPath);return;}
        if(slot>0){positionRetries=0;positionDirty=true;positionTimer.start();}
    }
    // The production recovery checkpoint carries the tab set with the slot's position: the active tab is that saved
    // position itself. Mid-switch it is the target's stored location, so every tab keeps its own location.
    recovery::CheckpointInput checkpointInput(quint64 sequence) const {
        recovery::CheckpointInput input{pendingFolder,pendingImage,sequence};
        if(tabList.size()>1){input.tabs=tabList;input.tabs[activeTabIndex]={pendingFolder,pendingImage};input.activeTab=activeTabIndex;}
        return input;
    }
    QTimer positionTimer;
    std::unique_ptr<recovery::Session> recoverySession;
    WindowClaim recoveryClaim;
    std::optional<WindowClaim> pendingRecoveryClaim;
    recovery::ResumeState recoveryResume;
    QTimer recoveryPoll;
    quint64 checkpointSequence{},reportedCheckpointFailure{},recoveryEpoch{};
    bool recoveryResumeReady{},restorePending{},explicitPositionIntent{},safeMode{},recoveryFinalized{},beginFailureReported{},recoveryRetiring{};
    // Paths this window just moved to the trash (DELETE-01); cleared by the next explicit open.
    QStringList removedPaths;
    bool removedCovers(const QString& value) const {
        if (value.isEmpty()) return false;
        for (const auto& removed: removedPaths) if (insideRoot(removed,value)) return true;
        return false;
    }

    // Lookahead and asynchronous cross-folder prefetch (NAV-07)
    std::stop_source lookaheadStop;
    quint64 lookaheadGeneration{};
    QString lookaheadCandidate;
    struct Neighbour { std::filesystem::path path; QString stamp; }; // the stamp: this path with its size and time of change
    // The neighbour that couldn't be read ahead, and what it needs; nothing if it can't be decoded at all. No process starts for
    // it again until it has changed, or there is room.
    struct { QString stamp; std::optional<glancelot::detail::DecodeClient::Need> need; } refusedAhead;
    // EN-12: the prefetch decoder session; fenced against `lookaheadGeneration`.
    glancelot::detail::DecodeClient prefetchClient{q,[this]{return lookaheadGeneration;},[this]{notifyIoStatsChanged();}};
    struct LookaheadRequest { Navigator navigator; int direction{}; quint64 token{}; std::stop_token stop; };
    bool lookaheadBusy{};
    std::optional<LookaheadRequest> pendingLookahead;
    MetadataModel metadataModel;
    bool metadataVisible{false};
    quint64 metadataGeneration{0};
    struct MetadataJob {QString path;quint64 sourceGeneration{},revision{};glancelot::detail::PictureFacts facts;};
    bool metadataBusy{};
    std::optional<MetadataJob> pendingMetadata;
    std::stop_source metadataStop; // of the read that is running
    glancelot::AnimationController animationController;
    glancelot::MutationService mutationService;
    glancelot::CopyMoveService copyMoveService;
    // C2A: made before the sidecar service, so it runs before the service's own, which waits for the marks when the app quits. A drive that
    // hangs takes seconds of that, and the end of a session may not wait so long.
    const QMetaObject::Connection savesBeforeTheMarks=QObject::connect(qApp,&QCoreApplication::aboutToQuit,q,[this]{writePosition(true);});
    glancelot::SidecarService sidecarService; // C1B
    glancelot::CullingController culling{sidecarService,{ // C2A
        // C3: of the photos side by side it is the selected one. Else a photo that didn't open can still be rejected. So can one that is
        // being downloaded: the picture from before is covered then, and a mark must not go to a photo that nobody sees.
        [this]{return compare.isOpen()?compare.activePath():online.active()?path:!image.isNull()?shownPath:loading?QString{}:path;},
        [this]{return path;},
        [this]{return !q->navigating();},
        [this]{q->next();},
        [this]{return displayPath(nav.snapshot().directory);},
        [this]()->const std::vector<std::filesystem::path>&{return nav.snapshot().files;},
        [this](const QString& name){return !filter.isActive()||filter.matches(name);},
        [this]{goOnFromHere();return recoveryUx.newest().number;},
        [this]{return recoveryUx.newest().number;},
        [this](bool canvas){return searchWaits(canvas);},
        [this]{return compare.paths();},
        [this]{return filter.isPersistent();}}};
    QPointer<QObject> restartReport;
    glancelot::DisplayManager displayManager;

    void loadMetadata(const QString& targetPath, quint64 gen) {
        if(gen!=generation)return;
        // The decoder has said whether there is more than one picture. cancel() has closed the animation before.
        if(shownPictures!=1||shownGeneration!=gen){animationController.load(targetPath, gen);if(gen!=generation)return;}
        const quint64 metaGen=++metadataGeneration;
        pendingMetadata.reset();metadataStop.request_stop();
        if (targetPath.isEmpty()) {
            metadataModel.clear();
            return;
        }
        metadataModel.setLoading(true);
        if(gen!=generation||metaGen!=metadataGeneration)return;
        MetadataJob job{targetPath,gen,metaGen,shownFacts};
        if(metadataBusy){pendingMetadata=std::move(job);return;}
        startMetadata(std::move(job));
    }
    void startMetadata(MetadataJob job) {
        metadataBusy=true;metadataStop=std::stop_source{};
        auto* future=new QFutureWatcher<MetadataRecord>(q);
        QObject::connect(future,&QFutureWatcher<MetadataRecord>::finished,q,[this,future,job] {
            auto record=future->future().takeResult();future->deleteLater();metadataBusy=false;
            if(job.sourceGeneration==generation&&job.revision==metadataGeneration)
                metadataModel.setRecord(record);
            if(!metadataBusy&&pendingMetadata) {
                auto next=std::move(*pendingMetadata);pendingMetadata.reset();
                startMetadata(std::move(next));
            }
        });
        std::function<void(const QString&)> beforeParse;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks)beforeParse=testHooks->beforeMetadataParse;
#endif
        future->setFuture(QtConcurrent::run([job=std::move(job),beforeParse=std::move(beforeParse),stop=metadataStop.get_token()] {
            if(beforeParse)beforeParse(job.path);
            return glancelot::detail::readMetadata(job.path,job.facts,job.revision,glancelot::detail::kMetadataReadBytes,stop);
        }));
    }

    explicit Private(ViewerController* owner):q(owner) {
        trace("controller:construct");
        navigationPool->setMaxThreadCount(1);
        stepPool->setMaxThreadCount(1);
        sortKeyPool->setMaxThreadCount(3); // one may hang on a dead share, one lists the folder again
        for (const auto& command: registry) bindings[QString::fromStdString(command.id)] = QString::fromStdString(command.defaultBinding);
        confirmedBindings=bindings;
        stuckNavigation.setSingleShot(true); // E4
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(glancelot::drive_look::testStuckMs>0)stuckMs=glancelot::drive_look::testStuckMs;
#endif
        QObject::connect(&stuckNavigation,&QTimer::timeout,q,[this]{passStuckNavigation();});
        QObject::connect(q,&ViewerController::stateChanged,q,[this]{tellRecovery();}); // before any other listener
        QObject::connect(&recoveryUx,&glancelot::RecoveryUx::ended,q,[this](End how){moveEnded(how);}); // before any other listener
        QObject::connect(&recoveryUx,&glancelot::RecoveryUx::answered,q,[this](bool there){photoAnswered(there);});
        QObject::connect(&recoveryUx,&glancelot::RecoveryUx::pressed,q,[this](const QString& folder){press(folder);});
        QObject::connect(&recoveryUx,&glancelot::RecoveryUx::visitWanted,q,[this](const QString& folder,const QString& photo){visit(folder,photo);});
        // What has waited for the move. Later, as this may come from the middle of a job's result.
        QObject::connect(&recoveryUx,&glancelot::RecoveryUx::ended,q,[this]{if(!navigationBusy)reconcileObservation();if(failure.lost)followFolder();},Qt::QueuedConnection);
        load();
        trace("controller:settings-loaded");
        positionTimer.setSingleShot(true); positionTimer.setInterval(500);
        QObject::connect(&positionTimer,&QTimer::timeout,q,[this]{ writePosition(); });
        recoveryPoll.setInterval(25);
        QObject::connect(&recoveryPoll,&QTimer::timeout,q,[this]{
            if(!recoverySession){recoveryPoll.stop();return;}
            const QPointer<ViewerController> alive(q);const auto epoch=recoveryEpoch;
            const auto state=recoverySession->snapshot();
            if(recoveryRetiring) {
                if(state.busy)return;
                auto pending=std::move(pendingRecoveryClaim);pendingRecoveryClaim.reset();
                recoverySession.reset();recoveryClaim={};recoveryRetiring=false;recoveryResumeReady=false;recoveryFinalized=false;
                recoveryPoll.stop();
                if(pending)q->setWindowClaim(*pending);
                else if(positionDirty)writePosition();
                return;
            }
            if(state.begun&&(!recoveryResumeReady||beginFailureReported)) {
                beginFailureReported=false;
                recoveryResumeReady=true;recoveryResume=state.beginning.previous;
                restoreOffer.recovered(recoveryResume); // B9
                if(status=="Browsing recovery is unavailable. You can keep viewing images.") {
                    status="Browsing recovery is available.";emit q->stateChanged();
                    if(!alive||epoch!=recoveryEpoch)return;
                }
                if(restorePending&&!explicitPositionIntent)q->restoreWindow();
                if(!alive||epoch!=recoveryEpoch)return;
            }
            if(state.beginFinished&&!state.begun&&!state.busy&&!beginFailureReported) {
                beginFailureReported=true;
                recoveryResumeReady=true;
                recoveryResume=state.readOnlyResume.value_or(recovery::ResumeState{});
                status="Browsing recovery is unavailable. You can keep viewing images.";emit q->stateChanged();
                if(!alive||epoch!=recoveryEpoch)return;
                if(restorePending&&!explicitPositionIntent)q->restoreWindow();
                if(!alive||epoch!=recoveryEpoch)return;
            }
            if(!state.busy&&state.acceptedSequence>state.persistedSequence&&reportedCheckpointFailure!=state.acceptedSequence) {
                reportedCheckpointFailure=state.acceptedSequence;
                status="This browsing position could not be saved. Your previous saved position is kept.";emit q->stateChanged();
                if(!alive||epoch!=recoveryEpoch)return;
            }
            if(!state.busy&&!positionDirty&&state.beginFinished)recoveryPoll.stop();
        });
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks) {
            if(testHooks->foregroundDeadlineMs>0)decodeClient.setDeadline(testHooks->foregroundDeadlineMs);
            if(testHooks->prefetchDeadlineMs>0)prefetchClient.setDeadline(testHooks->prefetchDeadlineMs);
            if(testHooks->captureLookaheadRequest) {
                QPointer<ViewerController> guard(q);
                testHooks->captureLookaheadRequest([this,guard]{if(guard)scheduleLookahead();});
            }
        }
#endif
        // Normally decode starts after native registration/baseline, closing the
        // open-to-watch race. A blocked filesystem never delays explicit decoding
        // indefinitely: the 100ms fallback starts it and a late baseline validates
        // it with one fresh decode after registration.
        decodeStart.setSingleShot(true);decodeStart.setInterval(100);
        detailRetry.setSingleShot(true);
        QObject::connect(&detailRetry,&QTimer::timeout,q,[this]{
            if(detailRefused&&!retryDetail())detailRetry.start(std::min(detailRetry.interval()*2,60000));
        });
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks&&testHooks->baselineDeadlineMs>0)decodeStart.setInterval(testHooks->baselineDeadlineMs);
#endif
        QObject::connect(&decodeStart,&QTimer::timeout,q,[this]{
            if(!decodeAwaitingBaseline||path.isEmpty())return;
            decodeAwaitingBaseline=false;decodeStartedWithoutBaseline=true;decode(path,generation);
        });
        reloadSettle.setSingleShot(true);
        fetchRest.setSingleShot(true);
        QObject::connect(&fetchRest,&QTimer::timeout,q,[this]{startFetch();});
        earlyTimer.setObjectName("earlyFull");earlyTimer.setSingleShot(true);earlyTimer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&earlyTimer,&QTimer::timeout,q,[this]{startEarlyFull(path,generation);});
        orderDue.setSingleShot(true);orderSettle.setSingleShot(true);
        QObject::connect(&orderDue,&QTimer::timeout,q,[this]{refreshOrder();});
        QObject::connect(&orderSettle,&QTimer::timeout,q,[this]{if(nav.order()&&nav.order()->recent&&nav.order()->serial==settlingSerial)refreshOrder();});
        endingWait.setObjectName("endingWait");endingWait.setSingleShot(true);endingWait.setInterval(kEndingWaitMs);
        QObject::connect(&endingWait,&QTimer::timeout,q,[this]{fail(memoryReason(),false,true,true);});
        QObject::connect(&IoScheduler::instance(),&IoScheduler::admissionAvailable,q,[this]{endWaiting();});
        QObject::connect(&reloadSettle,&QTimer::timeout,q,[this]{rereadShown();});
        fs_watch::MonitorOptions monitorOptions;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks)monitorOptions=testHooks->options;
#endif
        monitorOptions.manualBaseline=true;
        monitor=std::make_unique<fs_watch::Monitor>(q,[this](fs_watch::Observation value){
            noteFolder(value); // also when it comes too late for the photo that it was about
            if(value.newFolder)culling.watchBegan(); // C2B
            if(value.change>=fs_watch::Change::Unknown) {
                const auto folder=fs_watch::key(value.directory);
                folderChange=changedFolder==folder?std::max(folderChange,value.change):value.change;changedFolder=folder;
            }
            compare.folderChanged(fs_watch::asItWas(value.before),fs_watch::asItWas(value.after));
            if(value.scope!=monitor->generation()||value.revision<=observationRevision)return;
            observationRevision=value.revision;
            if(!path.isEmpty()&&value.image==path) {
                observedFile=value.imageAfter;
                observedGone=!value.imageAfter.known&&value.after&&(value.after->missing||(value.after->complete&&!value.after->entries.contains(fs_watch::key(path))));
            }
            if(!path.isEmpty()&&value.image==path&&value.baseline) {
                if(decodeAwaitingBaseline) {
                    decodeStart.stop();decodeAwaitingBaseline=false;decode(path,generation);
                } else if(decodeStartedWithoutBaseline) {
                    // EN-11: a late baseline is a background refresh. Pixels whose verified source revision is the registered
                    // revision are current; otherwise readAgain() validates them, quietly when an image is already shown.
                    decodeStartedWithoutBaseline=false;
                    const auto registered=fs_watch::sourceToken(value.imageAfter);
                    // A decode that still runs says at its end which revision it read, and only then is it known to be outdated. A
                    // download ends with a decode of its own.
                    if(loading&&decodeClient.active()&&!registered.isEmpty())lateLook=registered;
                    else if(!fetching()&&(loading||!imageReady||registered.isEmpty()||registered!=shownToken))readAgain(); // the token also for pixels too large to cache
                }
            }
            if(pendingObservation&&pendingObservation->scope==value.scope) {
                const auto earliestComplete=[](const auto& pendingBefore,const auto& workerBefore,const auto& pendingAfter) {
                    if(pendingBefore&&pendingBefore->complete)return pendingBefore;
                    if(workerBefore&&workerBefore->complete)return workerBefore;
                    return pendingAfter&&pendingAfter->complete?pendingAfter:workerBefore;
                };
                value.before=earliestComplete(pendingObservation->before,value.before,pendingObservation->after);
                value.parentBefore=earliestComplete(pendingObservation->parentBefore,value.parentBefore,pendingObservation->parentAfter);
                value.fileEvent=value.fileEvent||pendingObservation->fileEvent;
                value.forced=value.forced||pendingObservation->forced;
                value.baseline=value.baseline||pendingObservation->baseline;
                value.subsequent=value.subsequent||pendingObservation->subsequent;
                if(pendingObservation->imageBefore.known)value.imageBefore=pendingObservation->imageBefore;
            }
            pendingObservation=std::move(value);
#ifdef GLANCELOT_FS_WATCH_TESTING
            if(testHooks&&testHooks->pending)testHooks->pending(*pendingObservation);
#endif
            reconcileObservation();
            checkOrder();
            followFolder(); // E4
        },std::move(monitorOptions));

        QObject::connect(&mutationService, &glancelot::MutationService::pathRenamed, q, &ViewerController::reconcileRenamedPath);
        QObject::connect(&mutationService, &glancelot::MutationService::folderCreated, q, &ViewerController::reconcileCreatedFolder);
        QObject::connect(&copyMoveService, &glancelot::CopyMoveService::pathsMutated, q, [this](const QStringList& sources, const QStringList& destinations, bool isMove) {
            auto pathMatches = [](const QString& a, const QString& b) {
#ifdef Q_OS_WIN
                return a.compare(b, Qt::CaseInsensitive) == 0;
#else
                return a == b;
#endif
            };
            if (isMove) for (int i = 0; i < sources.size(); ++i) compare.renamed(sources[i], destinations.value(i));
            if (isMove && !path.isEmpty()) {
                for (int i = 0; i < sources.size(); ++i) {
                    if (pathMatches(path, sources[i])) {
                        q->reconcileRenamedPath(sources[i], destinations.value(i));
                        break;
                    }
                }
            }
            cache.clear();
            emit q->cacheChanged();
            emit q->filesInvalidated();
            doubtOrder();
        });
        QObject::connect(&displayManager, &glancelot::DisplayManager::presentationActiveChanged, q, [this](bool) {
            emit q->presentationChanged();
        });
        displayManager.setToggleBindingProvider([this] { return q->bindingFor(QStringLiteral("presentation-toggle")); });
        QObject::connect(&displayManager,&glancelot::DisplayManager::currentImageRequested,q,[this]{
            if(imageReady&&!loading&&!recoveryUx.moving())displayManager.updatePhoto(path,photo(),generation);
        });
        heldRetry.setSingleShot(true);
        QObject::connect(&heldRetry,&QTimer::timeout,q,[this]{
            heldRetry.setInterval(std::min(heldRetry.interval()*2,60000));heldBackoff=false;
            if(idle())startHeld();
        });
        // Queued: the display manager is in the middle of its change.
        QObject::connect(&displayManager,&glancelot::DisplayManager::pinnedPathChanged,q,[this]{heldChanged();});
        QObject::connect(&displayManager,&glancelot::DisplayManager::referenceChanged,q,[this]{heldChanged();});
        QObject::connect(&displayManager,&glancelot::DisplayManager::presentationModeChanged,q,[this]{heldChanged();});
        QObject::connect(&displayManager,&glancelot::DisplayManager::presentationActiveChanged,q,[this]{heldChanged();});
        QObject::connect(&animationController,&glancelot::AnimationController::problemChanged,q,[this]{animationProblemChanged();});
        displayManager.setOutputBindingProvider([this](const QString& id) { return q->bindingFor(id); });
        QObject::connect(&displayManager, &glancelot::DisplayManager::presentationModeChanged, q, [this](glancelot::PresentationMode) {
            emit q->presentationChanged();
        });
        // F040: the reference lives in the display manager's image budget; a newer frame may release it. Main.qml shows the
        // one notice for that (referenceShed), so the controller status is left to the photo it describes.
        QObject::connect(&displayManager,&glancelot::DisplayManager::referenceChanged,q,&ViewerController::referenceChanged);
        QObject::connect(q,&ViewerController::stateChanged,q,[this]{ if(tabList.size()>1) emit q->tabsChanged(); });
        for(const auto changed:{&ViewerController::stateChanged,&ViewerController::imageChanged})QObject::connect(q,changed,q,[this]{compare.viewerChanged();});
    }
    ~Private() {
        QObject::disconnect(&compare,nullptr,&culling,nullptr); // C3: its end is no reason to read marks now
        monitor.reset();writePosition(true);navigationStop.request_stop();sortKeyStop.request_stop();orderStop.request_stop();metadataStop.request_stop();
#ifndef Q_OS_WIN
        // A killed worker's segment is released when it has stopped (retireIoProcess). The event loop that would see that is
        // ending, so wait a moment here: a segment nobody removes outlives every process. Windows needs no wait: closing the
        // last handle is enough, and the system does that for both processes.
        const QPointer<QProcess> retiring[]{decodeClient.runningProcess(),fullClient.runningProcess(),prefetchClient.runningProcess(),heldClient.runningProcess(),compare.runningProcess()};
        compare.end();cancel();retire(heldClient);
        for(const auto& process:retiring)if(process)process->waitForFinished(1000);
#else
        compare.end();cancel();retire(heldClient);
#endif
        // A blocked filesystem call cannot honor cancellation. Jobs own only by-value
        // captures, so a stalled thread can be abandoned rather than freezing window close.
        const QDeadlineTimer deadline(1000); // for all, as they may hang on the same drive
        if(navigationPool->waitForDone(deadline))delete navigationPool;
        if(stepPool->waitForDone(deadline))delete stepPool;
        if(sortKeyPool->waitForDone(deadline))delete sortKeyPool;
        // CLOSE-CLEAN-SLOW: the slot is given back right after this, and a save that still runs is refused then. The next
        // start would take this close for a crash and find the position before the last. The window is gone by now.
        if(recoverySession)recoverySession->waitClosed();
    }
    void notePosition(const QString& file) {
        lastDecodedPath=file;
        recoveryUx.found(file); // E4: it has been read, so it is there
        // Opened before the switch, or outside the target's folder without the user moving: the target keeps its location.
        if(tab!=Tab::Settled&&(openSerial==settleSerial||!settlesIn(QFileInfo(file).absolutePath())))return;
        setTab(Tab::Settled);
        if (slot<=0) return;
        positionRetries=0;
        pendingImage=file; pendingFolder=QFileInfo(file).absolutePath(); positionDirty=true;
        positionTimer.start();
    }
    bool writePosition(bool final = false) {
        positionTimer.stop();
        if(recoverySession&&!recoveryRetiring) {
            if(positionDirty&&slot>0&&!recoveryFinalized) {
                if(checkpointSequence<std::numeric_limits<quint64>::max()&&
                   recoverySession->accept(checkpointInput(checkpointSequence+1))) {
                    ++checkpointSequence;positionDirty=false;recoveryPoll.start();
                }
            }
            if(final&&!recoveryFinalized) {
                recoveryFinalized=true;recoveryPoll.stop();
                recoverySession->beginClose(recovery::Session::FinalCloseMs,!positionDirty); // ~Private waits for it last
            }
            return !positionDirty;
        }
        if (!positionDirty || slot<=0) return true;
        const QString folder=pendingFolder,image=pendingImage;
        const int target=slot;
        // Lead decision (round 2): production always claims a slot, so tab state is written only by the recovery
        // checkpoint. This no-claim position writer saves folder/image alone; replacing the entry drops stale tabs.
        const auto result=updateSettings([&](QJsonObject& object) {
            // Re-read under the lock: only this slot's entry changes; other windows' slots, bindings, themes
            // and unknown keys stay as they are on disk.
            auto windows=object.value("windows").toObject();
            QJsonObject saved{{"folder",folder},{"image",image},{"saved",QDateTime::currentSecsSinceEpoch()}};
            windows[QString::number(target)]=saved;
            object["windows"]=windows;
        },final);
        positionDirty=!result.ok();
        // Retry transient contention without waiting in the UI or requiring another navigation.
        if (!final && positionDirty && (result.code==SettingsStatus::Busy || result.code==SettingsStatus::WriteFailed) && ++positionRetries<=8)
            positionTimer.start(500);
        return result.ok();
    }
    void retireRecovery() {
        if(!recoverySession||recoveryRetiring)return;
        writePosition();recoveryFinalized=true;recoverySession->close(0,!positionDirty);
    }
    QString cacheKey(const QString& file) const {
        return fs_watch::key(file); // Pure text; worker tokens validate the source.
    }
    // The best a file can be decoded to: a RAW file is shown through its embedded preview.
    glancelot::detail::DecodeCacheKey wholeKey(const QString& file) const {
        return {cacheKey(file),RawPreviewExtractor::isRawExtension(file)?DecodeTier::Preview:DecodeTier::Full};
    }
    static glancelot::detail::DecodeFacts facts(const glancelot::detail::DecodeClient::Result& result) {
        return {result.sourceSize,{{"tagged",result.message.value("tagged").toBool()},{"description",result.message.value("color").toString()}},glancelot::detail::PictureFacts::from(result.message),result.pictures,result.held,fs_watch::seenFrom(result.message.value("seen").toObject())};
    }
    // What a person should know about the colours of the photo. That they were converted, or taken for sRGB, is usual: the
    // inspector says it, and the status says nothing.
    static QString colourNotice(const glancelot::detail::DecodeFacts& about) {
        return about.colour.value("description").toString()==QLatin1String(glancelot::detail::kPlainInk)
            ? QCoreApplication::translate("Status","CMYK without a colour profile; colours may differ.") : QString();
    }
    // An animation or a document can't show the next picture. The one on screen stays, and the status says why.
    void animationProblemChanged() {
        const auto problem=animationController.problem();
        const auto said=std::exchange(animationStatus,{});
        if(!problem.isEmpty()) {
            if(!animationController.isActive()&&shownPictures!=2)return; // nobody said that there are others
            animationStatus=status=problem=="memory"
                ? QCoreApplication::translate("Status","There isn't enough free memory for the other pictures in this file. Close other programs, then open it again.")
                : problem=="file"
                ? QCoreApplication::translate("Status","The other pictures in this file can't be read. It may have changed, or its drive may be disconnected. Open it again.")
                : QCoreApplication::translate("Status","The other pictures in this file can't be shown, because the decoder stopped. The file may be damaged. Try another copy of the file.");
        }
        else if(animationController.isActive()&&!said.isEmpty()&&status==said)status=firstTierStatus; // they go on
        else return;
        emit q->stateChanged();
    }
    // Whether the photo can be decoded as a whole. A larger one, of a format that scales, is shown at the size of the window only.
    static bool wholeAllowed(const QSize& whole) {
        return qint64(whole.width())*whole.height()*4<=glancelot::detail::DecodeClient::kMaxPixelBytes;
    }
    void notifyCacheChanged() {
        if(cacheNotificationPending)return;
        cacheNotificationPending=true;
        QMetaObject::invokeMethod(q,[this]{cacheNotificationPending=false;emit q->cacheChanged();},Qt::QueuedConnection);
    }
    void notifyIoStatsChanged() {
        if(ioNotificationPending)return;ioNotificationPending=true;
        QMetaObject::invokeMethod(q,[this]{ioNotificationPending=false;emit q->ioStatsChanged();},Qt::QueuedConnection);
    }
    void load() {
        QJsonObject object;
        const auto result=readSettings(object);
        if (result.code==SettingsStatus::Unreadable) { status=QCoreApplication::translate("Status","Settings could not be read; defaults are active."); return; }
        if (!result.ok()) { status=QCoreApplication::translate("Status","Settings are invalid or from a newer version; defaults are active. Start Glancelot with --reset-settings to set a damaged file aside."); return; }
        if (result.recovered) status=QCoreApplication::translate("Status","Settings were damaged; your last saved copy was restored.");
        if (const auto aside=glancelot::settings_detail::putPresetsAside();!aside.file.isEmpty())restoreOffer.presetsAside(glancelot::settings_detail::presetsAsideText(aside.file));
        const auto resolvedBindings=glancelot::resolveCommandBindings(object.value("bindings").toObject());
        if(resolvedBindings.valid)confirmedBindings=bindings=resolvedBindings.effective;
        else status=resolvedBindings.error;
        const auto savedBoundary=object.value("boundary").toString();
        if (savedBoundary=="continue" || savedBoundary=="stop" || savedBoundary=="loop") boundary=savedBoundary;
        else boundary="continue";
        const auto savedWheel=object.value("wheel").toString();
        if (savedWheel=="navigate" || savedWheel=="zoom" || savedWheel=="pan") wheel=savedWheel;
        else wheel="navigate";
        // Each modifier falls back on its own: one invalid entry never discards the others.
        wheelModifiers=QJsonObject{{"ctrl","zoom"},{"shift","pan-horizontal"}};
        const auto savedModifiers=object.value("wheelModifiers").toObject();
        for (const char* modifier:{"ctrl","shift","alt"}) {
            const auto action=savedModifiers.value(QLatin1String(modifier)).toString();
            if (validWheelAction(action)) wheelModifiers[QLatin1String(modifier)]=action;
        }
        if (object.value("filmstrip").isBool()) filmstrip=object.value("filmstrip").toBool();
        else filmstrip=true;
        const auto savedSort=object.value("sort").toObject();
        {
            const auto key=savedSort.value("key").toString();
            if (key=="name") sortSpec.key=glancelot::SortKey::Name;
            else if (key=="modified") sortSpec.key=glancelot::SortKey::Modified;
            else if (key=="size") sortSpec.key=glancelot::SortKey::Size;
            else if (key=="shuffle") sortSpec.key=glancelot::SortKey::Shuffle;
            else if (key=="captured") sortSpec.key=glancelot::SortKey::Captured;
            else if (key=="dimensions") sortSpec.key=glancelot::SortKey::Dimensions;
            else sortSpec.key=glancelot::SortKey::Name;
            if (savedSort.value("descending").isBool()) sortSpec.descending=savedSort.value("descending").toBool();
            else sortSpec.descending=false;
            if (savedSort.value("seed").isDouble() && savedSort.value("seed").toDouble()>=1 && savedSort.value("seed").toDouble()<9007199254740992.0) sortSpec.seed=quint64(savedSort.value("seed").toDouble());
            else sortSpec.seed=0;
        }
        if (object.value("tree").isBool()) tree=object.value("tree").toBool();
        else tree=false;
        if (object.value("treePinned").isBool()) treePin=object.value("treePinned").toBool();
        else treePin=false;
        listHiddenItems(object.value("hiddenItems").toBool(false));
        if (object.value("textScale").isDouble()) {
            const double s = object.value("textScale").toDouble();
            if (s >= 0.75 && s <= 2.0) textScale = s;
            else textScale = 1.0;
        } else textScale = 1.0;
        if (object.value("reducedMotion").isBool()) reducedMotion = object.value("reducedMotion").toBool();
        else reducedMotion = false;
        highContrast = object.value("highContrast").toBool(false);
        largeTargets = object.value("largeTargets").toBool(false);
        exactPixels = object.value("nearest").toBool(false);
        if (object.value("storageProfile").isString()) {
            storageProfile = object.value("storageProfile").toString();
            IoScheduler::instance().setProfile(parseStorageProfile(storageProfile));
        } else {
            storageProfile = "auto";
            IoScheduler::instance().setProfile(StorageProfile::Auto);
        }
    }
    // Writes only the named preferences through the shared locked writer, so another window's changes to other
    // keys (and unknown keys, never a future schema) survive.
    bool save(std::initializer_list<const char*> keys,const QString& bindingId=QString()) {
        QJsonObject values;QStringList channels;
        for(const char* key:keys) {
            const QString name=QString::fromLatin1(key);channels.append(name);
            if(name=="bindings")values[name]=bindingId.isEmpty()?QJsonValue(bindings):bindings.value(bindingId);
            else if(name=="boundary")values[name]=boundary;
            else if(name=="wheel")values[name]=wheel;
            else if(name=="filmstrip")values[name]=filmstrip;
            else if(name=="tree")values[name]=tree;
            else if(name=="treePinned")values[name]=treePin;
            else if(name=="hiddenItems")values[name]=hiddenItems;
            else if(name=="textScale")values[name]=textScale;
            else if(name=="reducedMotion")values[name]=reducedMotion;
            else if(name=="highContrast")values[name]=highContrast;
            else if(name=="largeTargets")values[name]=largeTargets;
            else if(name=="nearest")values[name]=exactPixels;
            else if(name=="storageProfile")values[name]=storageProfile;
        }
        const auto deferred=std::make_shared<bool>(false);
        const bool accepted=settings_detail::saveWithRetry(q,channels.join('/')+"/"+bindingId,[values,bindingId](QJsonObject& object) {
            for (auto it=values.begin();it!=values.end();++it) {
                const auto name=it.key();
                // One changed shortcut is merged into the stored map, so another window's other edits survive.
                if (name=="bindings" && !bindingId.isEmpty()) { auto stored=object.value(name).toObject(); stored[bindingId]=it.value(); object[name]=stored; }
                else object[name]=it.value();
            }
        },[this,deferred,values,bindingId](SettingsStatus result){
            if(result.ok()&&values.contains("bindings")) {
                if(bindingId.isEmpty())confirmedBindings=values.value("bindings").toObject();
                else confirmedBindings[bindingId]=values.value("bindings");
            }
            if(*deferred&&!result.ok()){status="Preferences changed for this session; settings could not be saved.";emit q->stateChanged();}
        });
        *deferred=true;return accepted;
    }
    // Whether a photo that books so much has room, once `returning` more bytes are given back.
    static bool roomFor(qint64 booked,qint64 returning=0) {
        const auto& scheduler=IoScheduler::instance();
        const qint64 others=scheduler.admittedBytes()-returning,limit=scheduler.memoryLimit();
        return limit<=0||others<=0||others+booked<=limit;
    }
    bool roomForProbed(qint64 returning=0) const { return roomFor(probedBytes,returning); }
    // A decode of the photo on screen runs, or waits for memory. Nothing else may start in its place.
    bool decoding() const { return decodeClient.active()||afterEnding; }
    // The decode that waits is over: its photo was left, or is being decoded again.
    void stopWaiting() { endingWait.stop();afterEnding={};waitingPlace.reset(); }
    // Something has ended: the photo that waits is decoded if it has room now.
    void endWaiting() {
        if(!afterEnding||!roomForProbed())return;
        endingWait.stop();
        const auto place=std::move(waitingPlace); // until the decoder has one of its own
        std::exchange(afterEnding,{})();
    }
    // Stops a decoder. Every stop goes through here, so that the shares that come back are known.
    void retire(glancelot::detail::DecodeClient& client,std::function<void()> released={}) {
        const qint64 share=client.active()?client.admitted():0;
        endingBytes+=share;
        client.cancel([this,share,released=std::move(released)]{
            endingBytes-=share;notifyIoStatsChanged();
            if(released)released();
            endWaiting();
        });
    }
    void cancelLookahead() {
        lookaheadStop.request_stop();
        pendingLookahead.reset();
        lookaheadCandidate.clear();
        retire(prefetchClient);
        notifyIoStatsChanged();
    }
    void cancel(std::uint8_t traceFlags = glancelot::perf::Cancelled) {
        ++metadataGeneration;pendingMetadata.reset();metadataStop.request_stop();metadataModel.clear();
        animationController.clear();
        cancelLookahead();lateLook.clear();
        fetchRest.stop();online.cancel();
        finishDecodeTrace(std::uint8_t(traceFlags | (perfGeneration != generation ? glancelot::perf::Stale : 0)));
        decodeStart.stop();
        stopWaiting();
        QObject::disconnect(detailWake);
        quietDecode=rereading=false;refinementPending=false;detailRefused=detailRetrying=false;detailRetry.stop();
        if(copyRequest==CopyRequest::Waiting)copyRequest=CopyRequest::Dropped; // moved on: the next status says so
        earlyFull.reset();earlyStep.reset();forgetEarly();
        if(fullClient.active())retire(fullClient);
        heldBackoff=heldSaidMemory=false;
        // The next photo goes first. But somebody who compares many photos with a pinned one steps all the time, so a decode
        // that was stopped twice, or that the user waits for, runs on.
        if(heldClient.active()&&heldRevision!=heldWanted&&heldCancels<2){++heldCancels;retire(heldClient);}
        const auto retiredGeneration=decodeClient.generation();
        retire(decodeClient,[this,retiredGeneration]{
            if(retiredGeneration==generation&&!loading&&imageReady&&navigationReady)scheduleLookahead();
        });
        notifyIoStatsChanged();
    }

    // EN-11: one fresh decode of the photo that is open. It keeps the generation and never touches navigation, so the open's
    // own listing and any newer user request already in flight still land.
    void readAgain() {
        const auto copying=copyRequest; // the same photo: a copy that waits for it still does
        const auto refresh=[this,token=generation,background=!loading&&imageReady] {
            if(token!=generation||decoding())return;
            quietDecode=background;decode(path,token);
        };
        cacheReuseAllowed=false;
        // The decoders before it end first, also one that has delivered its picture and is only on its way out: a refresh
        // never runs beside what it replaces.
        const auto left=std::make_shared<int>(0);
        const bool refining=refinementPending;
        for(auto* client:{&decodeClient,&fullClient}) {
            if(!client->active())continue;
            ++*left;
            retire(*client,[this,refresh,left]{if(--*left==0)refresh();});
        }
        cancel();refinementPending=refining;copyRequest=copying;
        if(*left==0)refresh();
    }
    // True if the late first look saw another revision than this one, which a decode has read. The photo is then read again.
    bool outdated(const QString& sourceToken) {
        const auto seen=std::exchange(lateLook,{});
        if(seen.isEmpty()||seen==sourceToken)return false;
        readAgain();
        return true;
    }

    bool aheadFits(const glancelot::detail::DecodeClient::Need& need,quint64 allowance) const {
        return need.total()+quint64(image.sizeInBytes())+quint64(cache.bytes())<=allowance;
    }
    bool mayReadAhead(const QString& file,const QString& stamp) {
        if(stamp.isEmpty()||stamp!=refusedAhead.stamp)return true;
        const auto need=refusedAhead.need;
        // The scheduler is asked as well, and the place given back: it also knows the ledger's limit and a container's.
        if(!need||!aheadFits(*need,glancelot::detail::DecodeClient::memoryAllowance(JobPriority::Prefetch,need->held))||
           !glancelot::detail::admitIoJob(JobPriority::Prefetch,glancelot::detail::bookedBytes(need->bytes,need->held),file))return false;
        refusedAhead={};
        return true;
    }
    void startPrefetch(const QString& file, const QString& stamp, quint64 token) {
        if (loading || refinementPending || decoding() || fullClient.active() || heldClient.active() || prefetchClient.active() || compare.decoding()) return;
        if (!IoScheduler::instance().isPrefetchPermitted(file) || !mayReadAhead(file,stamp)) return;
        const auto key = wholeKey(file);
        glancelot::detail::DecodeClient::Request request{file,token,JobPriority::Prefetch};
        request.tier=key.tier;
        glancelot::detail::DecodeClient::Handlers handlers;
        // Every failure, timeout, crash or exit simply drops the prefetch.
        const auto asked=std::make_shared<glancelot::detail::DecodeClient::Need>();
        handlers.failed=[this,stamp,asked](glancelot::detail::DecodeFailure failure,const QString& detail) {
            if(failure==glancelot::detail::DecodeFailure::Admission)refusedAhead={stamp,*asked};
            // Refused before it announced a size. What goes wrong later can be a matter of memory.
            if(failure==glancelot::detail::DecodeFailure::WorkerError&&prefetchClient.need().bytes==0&&!passes(detail))refusedAhead={stamp,std::nullopt};
            cancelLookahead();
        };
        handlers.timedOut=[this]{cancelLookahead();};
        handlers.processError=[this](QProcess::ProcessError){cancelLookahead();};
        handlers.exited=[this](int,QProcess::ExitStatus){cancelLookahead();};
        handlers.fits=[this,stamp,asked](const glancelot::detail::DecodeClient::Need& need,quint64 allowance) {
            *asked=need;
            if(aheadFits(need,allowance))return true;
            refusedAhead={stamp,need};
            return false;
        };
        handlers.decoded=[this,key](glancelot::detail::DecodeClient::Result result) {
            if (!result.pixels.isNull() && cache.insert(key, std::move(result.pixels), result.sourceToken, facts(result))) notifyCacheChanged();
            prefetchClient.acknowledge();
            cancelLookahead();
        };
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks) {
            request.program=testHooks->decoderProgram;
            request.leadingArguments=testHooks->decoderArguments;
            handlers.started=[this,file](QProcess* process){if(testHooks->workerStarted)testHooks->workerStarted(process,"prefetch",file);};
        }
#endif
        prefetchClient.start(std::move(request),std::move(handlers));
    }

    void scheduleLookahead() {
        cancelLookahead();
        if (!idle() || startHeld()) return; // a pinned photo goes before the neighbours
        if (nav.snapshot().boundary != BoundaryMode::ContinueTree) return;

        const auto& snapshot = nav.snapshot();
        const QString currentDir = q->directory().isEmpty() ? QDir::currentPath() : q->directory();
        if (!IoScheduler::instance().isPrefetchPermitted(currentDir)) return;
        const auto total = int(snapshot.files.size());
        const auto current = snapshot.row;
        if (total <= 0 || current < 0) return;

        int direction = 0;
        if (current >= total - 3) {
            direction = 1;
        } else if (current < 3) {
            direction = -1;
        }
        if (direction == 0) return;

        lookaheadStop = std::stop_source{};
        const auto token = ++lookaheadGeneration;
        auto cancelToken = lookaheadStop.get_token();

        LookaheadRequest request{nav,direction,token,cancelToken};
        if(lookaheadBusy){pendingLookahead=std::move(request);notifyLookaheadState();return;}
        startLookahead(std::move(request));
    }
    void notifyLookaheadState() {
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks&&testHooks->lookaheadState)testHooks->lookaheadState(lookaheadBusy?1:0,pendingLookahead?1:0);
#endif
    }
    void startLookahead(LookaheadRequest request) {
        lookaheadBusy=true;
        notifyLookaheadState();
        const auto token=request.token;const auto cancelToken=request.stop;
        auto* futureWatcher = new QFutureWatcher<std::optional<Neighbour>>(q);
        QObject::connect(futureWatcher, &QFutureWatcher<std::optional<Neighbour>>::finished, q, [this, futureWatcher, token, cancelToken] {
            const auto result = futureWatcher->result();
            futureWatcher->deleteLater();
            lookaheadBusy=false;
            notifyLookaheadState();
            if(!cancelToken.stop_requested()&&token==lookaheadGeneration&&result&&!result->path.empty()&&!loading&&!decoding()) {
                const QString targetPath=displayPath(result->path);
                lookaheadCandidate=targetPath;
                if(!cache.contains(wholeKey(targetPath)))startPrefetch(targetPath,result->stamp,token);
            }
            if(!lookaheadBusy&&pendingLookahead) {
                auto next=std::move(*pendingLookahead);pendingLookahead.reset();
                startLookahead(std::move(next));
            }
        });

        std::function<std::optional<std::filesystem::path>(int,std::stop_token)> discover;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks)discover=testHooks->discover;
#endif
        QFuture<std::optional<Neighbour>> future = QtConcurrent::run(navigationPool, [navCopy = std::move(request.navigator), direction=request.direction, cancelToken,discover=std::move(discover)]() mutable -> std::optional<Neighbour> {
            if (cancelToken.stop_requested()) return std::nullopt;
            navCopy.setCancellation(cancelToken);
            const auto found=discover?discover(direction,cancelToken):navCopy.folder(direction);
            if(!found)return std::nullopt;
            const QString file=displayPath(*found);
            if(glancelot::detail::isOnlineOnly(*found)&&!glancelot::detail::OpenedOnline::has(file,fs_watch::contentVersion(*found)))return std::nullopt; // reading it ahead would download it
            const auto stamp=glancelot::detail::fileStamp(file);
            return Neighbour{*found,stamp.file?QStringLiteral("%1:%2:").arg(stamp.size).arg(stamp.modified.toMSecsSinceEpoch())+file:QString{}};
        });
        futureWatcher->setFuture(future);
    }
    // `unreadable`: the worker read the file and refused it, rather than running out of memory, time or luck.
    // `canPass`: the same file may open later without changing. `memory`: there was no room for it.
    // `offering`: only its content is missing here, and a press brings it.
    void fail(const QString& given,bool unreadable=false,bool canPass=false,bool memory=false,bool offering=false) {
        // The file may have been replaced before the late first look, so read it once more. Not after a timeout or for want of memory.
        if(!std::exchange(lateLook,{}).isEmpty()&&(unreadable||!canPass)){readAgain();return;}
        // E4: never blame the file when its drive is away.
        const bool drive=(unreadable||canPass)&&!memory,lost=drive&&reachNow()==Reach::Lost;
        const QString message=lost?lostReason():given;
        const bool empty=observedFile&&(observedFile->directory||(observedFile->regular&&observedFile->size==0));
        failure={path,unreadable&&!canPass&&!lost&&!empty&&!offering?glancelot::RecoveryUx::formatItemOf(path):QString(),
            lost||((canPass||!unreadable||offering)&&!observedGone),drive,lost};
        if(lost)canPass=true;
        trace(qPrintable("failure: "+message));
        const bool background=quietDecode,again=rereading;
        const bool copying=copyRequest==CopyRequest::Waiting; if(copying)copyRequest=CopyRequest::None; // no copy waits for a photo that failed
        cancel(glancelot::perf::Failed);
        heldChanged();
        if(background&&!unreadable) { // the photo on screen was never in doubt
            loadMetadata(path,generation);
            if(shownBucket>0) { // but it is still scaled, and the refresh had taken the place of its full detail
                if(copying)copyRequest=CopyRequest::Waiting;
                refinementPending=true; decode(path,generation,true,Step::Refine);
            }
            return;
        }
        loading=false; imageReady=false;
        const auto notCopied=[&]{if(copying)status=QCoreApplication::translate("Status","Nothing was copied: %1").arg(memory?noMemoryForFull():noFull());};
        if((reloading||background||again)&&showsCurrentPath()) {
            const bool news=!reloadTold||reloadFailure!=message;
            reloadFailure=message;
            if(!again) { reloadTold=false; reloadTries=0; reloadSettle.start(kReloadSettleMs); notCopied(); emit q->stateChanged(); return; }
            if(canPass)retryLater();
            if(news)reportReloadFailure(); // the same reason again is not announced again
            return;
        }
        if(!again)reloadTries=0;
        shortOfMemory=memory?path:QString{};
        if(memory) {
            retryLater();
            if(again&&reloadFailure==message)return; // the error is on the canvas already
            reloadFailure=message; reloadTold=true;
        }
        status=message;
        const auto token=generation;
        emit q->viewCommand(QStringLiteral("open-failed")); // Main.qml keeps this reason: a later note replaces `status`
        if(token!=generation)return;
        notCopied();
        const bool hadPicture=!image.isNull();
        image=QImage{}; shownBucket=0; shownToken.clear(); displayManager.updateImage(path,image,generation); // the output follows the file even from one error to the next
        if(hadPicture)emit q->imageChanged();
        if(token!=generation)return;
        emit q->stateChanged();
    }
    bool fetching() const { return fetchRest.isActive()||online.active(); }
    // The worker says that the content of the photo is only online.
    void contentIsOnline() {
        lateLook.clear(); // nothing of it has been read yet
        const auto offerText=QCoreApplication::translate("Status","This photo is only online. Press F5 to download it.");
        if(quietDecode){fail(offerText);return;}
        if(reloading&&sameOnDisk&&showsCurrentPath()) { // only its content has left this computer: the picture on screen is still right
            cancel();
            loading=false;imageReady=true;shownGeneration=generation;status=firstTierStatus;
            displayManager.updatePhoto(path,photo(),generation);
            emit q->imageChanged();emit q->stateChanged();
            loadMetadata(path,generation);
            return;
        }
        if(wish==Wish::None||fetched==generation){offerContent(offerReason.isEmpty()?offerText:offerReason);return;}
        finishDecodeTrace(glancelot::perf::Failed);
        retire(decodeClient);
        fetchRest.start(wish==Wish::Now?0:int(std::max<qint64>(0,glancelot::detail::OnlineFetch::restMs-currentSince.elapsed())));
        tellRecovery(); // a held key goes past it (ui/HeldStep.qml)
    }
    // It isn't downloaded, for this reason, until somebody asks for it.
    void offerContent(const QString& message) { wish=Wish::None;offered=generation;offerReason=message;fail(message,true,false,false,true); }
    // Somebody asks for the photo that is open already, without opening it again.
    void wantContent() {
        if(wish!=Wish::None||(offered!=generation&&!loading))return;
        wish=Wish::Stay;offerReason.clear();
        if(offered!=generation)return; // the worker hasn't said yet where its content is
        offered=0;loading=true;
        fetchRest.start(0);
    }
    void startFetch() {
        const auto token=generation;
        QString program;QStringList arguments;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks){program=testHooks->decoderProgram;arguments=testHooks->decoderArguments;}
#endif
        online.start(path,program,arguments,{[this](qint64 bytes,qint64 total) {
            constexpr qint64 mega=1000*1000;
            if(total<2*mega)return;
            const auto now=QCoreApplication::translate("Status","Downloading this photo: %1 of %2 MB. Press Esc to stop.").arg(QLocale().toString(bytes/mega),QLocale().toString(total/mega));
            if(status!=now){status=now;emit q->stateChanged();}
        },[this,token] {
            fetched=token;status=QCoreApplication::translate("Status","Opening %1…").arg(glancelot::detail::displayName(QFileInfo(path).fileName()));
            emit q->viewCommand(QStringLiteral("fetch-ends"));
            if(token!=generation)return;
            emit q->stateChanged();
            decode(path,token,true);
        },[this](const QString& reason){offerContent(glancelot::detail::fetchReasonText(reason));}});
        if(!online.active())return; // it couldn't even start, and the reason is on screen
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks&&testHooks->workerStarted)testHooks->workerStarted(online.runningProcess(),"fetch",path);
#endif
        status=QCoreApplication::translate("Status","Downloading this photo. Press Esc to stop.");
        emit q->viewCommand(QStringLiteral("fetch-begins")); // Main.qml: the photo before it makes room, and Esc stops this
        if(token==generation)emit q->stateChanged();
    }
    void stopFetch() { if(fetching())offerContent(QCoreApplication::translate("Status","You stopped the download. Press F5 to download this photo.")); }
    void retryLater() { static constexpr int pace[]{2000,5000,15000}; reloadSettle.start(pace[std::min(reloadTries++,2)]); }
    bool showsCurrentPath() const { return !image.isNull()&&!path.isEmpty()&&fs_watch::key(shownPath)==fs_watch::key(path); }
    // Reads the photo on screen again after a change on disk. A retry the user asked for counts as an open.
    void reopen(const QString& target,bool manual=false,bool same=false) { sameOnDisk=same&&imageReady; reloadOpen=!manual&&showsCurrentPath(); keepReason=!manual&&fs_watch::key(target)==fs_watch::key(path); if(manual)nextWish=Wish::Now; q->open(target); }
    static constexpr int kReloadSettleMs=3000,kReloadWaitMs=2000;
    static bool windowShown() {
        const auto windows=QGuiApplication::topLevelWindows();
        return std::any_of(windows.begin(),windows.end(),[](const QWindow* w){return w->isVisible()&&!w->windowStates().testFlag(Qt::WindowMinimized);});
    }
    void rereadShown() {
        if(loading||imageReady||path.isEmpty()||!(showsCurrentPath()||shortOfMemory==path))return;
        // A step the person has asked for goes first, and nothing is read for a window nobody sees.
        if(navigationBusy||pendingNavigation||(reloadTold&&!windowShown())) { reloadSettle.start(kReloadWaitMs); return; }
        cancel(); cacheReuseAllowed=false; rereading=true; decode(path,generation);
    }
    void reportReloadFailure() {
        reloadTold=true;
        // From now on a command means the file that the message is about, not the one of the earlier picture.
        shownSeen=observedFile?fs_watch::seenFile(*observedFile):glancelot::SeenFile{};
        status=QCoreApplication::translate("Status","This photo changed on disk, and the new version can't be shown. %1").arg(reloadFailure);
        emit q->viewCommand(QStringLiteral("reload-failed")); emit q->stateChanged();
    }
    // The decoder process speaks fixed English for logs. This is what the person sees: what happened and what to do.
    // Whether what the worker says can pass without a change of the file.
    static bool passes(const QString& detail) {
        return detail.contains(QLatin1String("changed while decoding"))||detail.contains(QLatin1String("Cannot read this file"))||detail==QLatin1String(glancelot::detail::kOnlineOnly);
    }
    bool workerCanPass(const QString& detail) const {
        return passes(detail)&&!(detail.contains(QLatin1String("Cannot read this file"))&&observedFile&&observedFile->directory);
    }
    QString workerReason(const QString& detail) const {
        const auto has=[&](const char* text){return detail.contains(QLatin1String(text));};
        if(observedFile&&observedFile->regular&&observedFile->size==0)
            return QCoreApplication::translate("Status","This file is empty (0 bytes). Copy or download it again.");
        if(has("Cannot read this file")) {
            if(observedGone)return QCoreApplication::translate("Status","This file is no longer there. It may have been moved, renamed or deleted.");
            if(observedFile&&observedFile->directory)return QCoreApplication::translate("Status","This is a folder, not a photo. Open a photo inside it.");
            if(observedFile&&observedFile->known)
                return QCoreApplication::translate("Status","Glancelot can't read this file. Check that you have permission to open it and that no other program is using it.");
            return QCoreApplication::translate("Status","Glancelot can't reach this file. Check that it still exists, that its drive is connected and that you have permission to open it.");
        }
        if(has("changed while decoding"))
            return QCoreApplication::translate("Status","This file changed while it was opening. Open it again when the other program has finished saving.");
        if(has("256 MiB"))
            return QCoreApplication::translate("Status","This photo is too large. Glancelot opens photos of up to about 67 megapixels, and most JPEG photos of up to about 268.");
        if(!isSupportedImage(nativePath(path)))
            return QCoreApplication::translate("Status","Glancelot can't open this type of file. Choose a photo, such as a JPEG, PNG or camera RAW file.");
        if(has("32768 pixels"))
            return QCoreApplication::translate("Status","This photo is too large. Glancelot opens photos of up to 32,768 pixels on each side.");
        if(has("RAW preview"))
            return QCoreApplication::translate("Status","This RAW file has no preview that Glancelot can show, or it is damaged. Try another copy of the file.");
        if(has("alpha supports"))
            return QCoreApplication::translate("Status","This file isn't a photo Glancelot can read. It may be damaged, or its name may have the wrong extension.");
        if(has(glancelot::detail::kEndsEarly))
            return QCoreApplication::translate("Status","This photo can't be shown, because its file ends too early. Copy or download it again, or try another copy.");
        if(has(glancelot::detail::kNoValidSize))
            return QCoreApplication::translate("Status","This photo can't be shown, because its size can't be read. The file is damaged. Try another copy of it.");
        if(has("decode failed"))
            return QCoreApplication::translate("Status","This photo is damaged or incomplete. Try another copy of the file.");
        return unexpectedReason();
    }
    // C2A: the sidecars that differ, if nothing else does. A mark writes one, and that is no reason to list the folder and read the
    // photos again. No value also when a sidecar is gone.
    static std::optional<QStringList> onlySidecars(const fs_watch::Snapshot& before,const fs_watch::Snapshot& after) {
        const auto passing=[](const QString& entry) { // the names of copy_safety's temporary and kept files
            const auto name=QStringView(entry).mid(entry.lastIndexOf('/')+1);
            return name.size()==16&&(name.startsWith(QLatin1String(".~gl"))||name.startsWith(QLatin1String(".~gb")))&&name.endsWith(QLatin1String(".tmp"));
        };
        const auto sidecar=[](const QString& entry) { return entry.endsWith(QLatin1String(".xmp"),Qt::CaseInsensitive); };
        for(auto it=before.entries.cbegin();it!=before.entries.cend();++it)
            if(!after.entries.contains(it.key())&&!passing(it.key()))return std::nullopt;
        QStringList changed;
        for(auto it=after.entries.cbegin();it!=after.entries.cend();++it) {
            const auto old=before.entries.constFind(it.key());
            if((old!=before.entries.cend()&&*old==*it)||passing(it.key()))continue;
            if(!sidecar(it.key()))return std::nullopt;
            changed<<it->path;
        }
        return changed;
    }
    static QString unexpectedReason() { return QCoreApplication::translate("Status","Something went wrong while opening this photo. Open it again, or choose another photo."); }
    static QString memoryReason() { return QCoreApplication::translate("Status","There isn't enough free memory to open this photo. Close other programs, and it will open by itself."); }
    static QString stoppedReason() { return QCoreApplication::translate("Status","This photo could not be opened, because the decoder stopped. The file may be damaged. Try another copy of the file."); }
    static QString lostReason() { return QCoreApplication::translate("Status","Glancelot can't reach the folder of this photo. Check that its drive or network share is connected, then try again."); }
    // E4. Whether the folder that is shown can be reached, as far as the watcher knows.
    Reach reachNow() const {
        const QString folder=path.isEmpty()?displayPath(nav.snapshot().directory):QFileInfo(path).absolutePath();
        return !folder.isEmpty()&&lookedFolder==fs_watch::key(folder)?lookedReach:Reach::Well;
    }
    bool failedNow() const { return !path.isEmpty()&&!loading&&!imageReady&&image.isNull(); }
    // Where a person can go from a photo that could not be opened. "next" wins, but not into nowhere: a button that does nothing is
    // worse than none. "" also while the folder of the photo isn't listed yet.
    QString skipStep() {
        const auto& now=nav.snapshot();const auto& files=now.files.list();
        const int count=int(files.size()),row=now.row;
        if(row<0||row>=count||fs_watch::key(displayPath(now.current))!=fs_watch::key(path))return {};
        const bool loop=boundary=="loop",on=boundary=="continue"&&now.root.native()!=now.directory.native();
        // Without a filter the next one is right there. With one, every name may have to be looked at, so that happens once for each
        // place, and for more than a few names not on this thread; there is no button until it is known.
        const auto shown=shownOnly();
        const SkipPlace place{now.files,row,loop,filter.isActive()?filter.pattern:QString{},filter.caseSensitive,shown.marks?shown.marks->number:0};
        if(!(place==skipPlace)) {
            skipPlace=place;skipWay=0;const auto asked=++skipAsked;
            const auto find=[files=now.files,row,loop,shown] { // 1: on, -1: back, 2: nowhere
                const auto& list=files.list();const int all=int(list.size());
                const auto anyIn=[&](int from,int to){
                    for(int at=from;at<to;++at)if(shown.passes(list[std::size_t(at)]))return true;
                    return false;
                };
                return anyIn(row+1,all)||(loop&&anyIn(0,row))?1:anyIn(0,row)?-1:2;
            };
            if(!shown.active()||count<=kSkipAtOnce)skipWay=find();
            else glancelot::drive_look::ask(q,find,[this,asked](int way){if(asked==skipAsked){skipWay=way;tellRecovery();}});
        }
        return skipWay==1?QStringLiteral("next"):skipWay==-1?QStringLiteral("previous"):skipWay==2&&on?QStringLiteral("next"):QString();
    }
    void tellRecovery() {
        glancelot::RecoveryUx::Facts facts;
        if(!path.isEmpty()&&failure.path==path&&!imageReady&&image.isNull()) {
            facts.retryHelps=failure.helps;facts.formatItem=failure.formatItem;
            facts.skip=navigationBusy||pendingNavigation?recoveryUx.skip():skipStep(); // the folder is being listed again
        } else if(imageReady&&!failure.path.isEmpty()){failure={};skipPlace={};}
        facts.folderLost=reachNow()==Reach::Lost;
        facts.folderDenied=tab==Tab::Unavailable&&unavailableDenied;
        facts.onlyHidden=nav.snapshot().files.empty()&&nav.order()&&nav.order()->leftOut;
        facts.blank=path.isEmpty()&&(tab!=Tab::Unavailable||!recoveryUx.newest().own()); // an unavailable tab stays on screen while it is tried again
        facts.incomplete=shownFacts.incomplete&&showsCurrentPath();
        facts.downloads=loading&&fetching();
        recoveryUx.set(facts);
    }
    // After the watcher's look. The drive may turn out to be away only when the error is on screen already, and a photo that failed for
    // that reason opens by itself when its folder is back. It is the same photo, so nobody's view is taken away.
    void followFolder() {
        const auto reach=reachNow();
        if(failedNow()&&failure.path==path) {
            if(reach==Reach::Lost&&failure.drive&&!failure.lost) {
                failure.lost=failure.helps=true;failure.formatItem.clear();
                status=lostReason();
                emit q->viewCommand(QStringLiteral("open-failed"));emit q->stateChanged();
                return;
            }
            if(reach==Reach::Well&&failure.lost) {
                // Not while somebody is on the way to another place. It is looked at again when that has ended.
                if(recoveryUx.moving()||navigationBusy||pendingNavigation||!navigationIntents.empty()){tellRecovery();return;}
                failure.lost=false;
                const AutomaticMove automatic(this);q->open(path);
                return;
            }
        }
        tellRecovery();
    }
    // Retry on a photo that failed. It doesn't wait for the watcher, which may hang on that very drive.
    void retryFailed() {
        // A tab that hasn't arrived is on its way until that move ends. So the whole way is tried again: a move of another kind would
        // leave it without an end, and what is on screen may be the previous tab's photo.
        if(away()){if(tab==Tab::Away&&!pendingImage.isEmpty())nextWish=Wish::Now;goToTarget();return;} // CLOUD-FILES: the person asks for it
        const AutomaticMove automatic(this);
        recoveryUx.begin(Move::Kind::Photo);
        glancelot::refreshSortKeys(q->directory());
        nextWish=Wish::Now;q->open(path);doubtOrder(); // an automatic move, but the person asks for it
        photoRetried=true;monitor->refresh(); // if it is gone, the next one opens
    }
    void observe(bool restart=false) {
        monitor->setScope(path.isEmpty()?displayPath(nav.snapshot().directory):QFileInfo(path).absolutePath(),path,restart);
    }
    void reconcileObservation() {
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks&&testHooks->deferReconciliation&&testHooks->deferReconciliation())return;
#endif
        if(!pendingObservation||navigationBusy||pendingNavigation||!navigationIntents.empty()||(recoveryUx.moving()&&!(recoveryUx.newest().kind==Move::Kind::Tab&&recoveryUx.newest().phase==Move::Phase::Asks)))return;
        auto value=std::move(*pendingObservation);pendingObservation.reset();
        if(value.scope!=monitor->generation())return;
        const AutomaticMove automatic(this); // F015: reopening or relisting what is shown never moves a tab
        monitor->acknowledge(value);
        const bool manual=value.forced&&std::exchange(retryRequested,false); // F5
        const bool retried=value.forced&&std::exchange(photoRetried,false);
        if(manual)for(const auto& folder:{value.directory,displayPath(nav.snapshot().directory)})if(!folder.isEmpty())glancelot::refreshSortKeys(folder);
        const auto& current=*value.after;
        // Also by a look from before a step. What may have changed is settled by a complete look.
        const bool told=std::exchange(changedFolder,{})==fs_watch::key(value.directory);
        const bool seenToChange=told&&folderChange>=(current.complete?fs_watch::Change::Seen:fs_watch::Change::Unknown);
        const bool arriving=!manual&&fetching(); // what has changed is that its content comes in; the download ends with a decode
        const bool same=value.imageBefore.known&&value.imageAfter.known&&value.imageBefore.size==value.imageAfter.size&&value.imageBefore.modified==value.imageAfter.modified;
        // A proven original identity wins even when a new object already reused
        // its former pathname. Matching was performed on the monitor worker.
        if(!value.renamedDirectory.isEmpty()) {
            compare.renamed(value.directory,value.renamedDirectory);
            if(path.isEmpty())q->navigateDirectory(value.renamedDirectory);
            else reopen(QDir(value.renamedDirectory).filePath(QFileInfo(path).fileName()));
            return;
        }
        if(!current.complete) {
            // A parent identity match can prove a renamed directory even when its
            // previous spelling is now missing. Unknown/incomplete evidence cannot.
            if(current.missing&&value.parentBefore&&value.parentAfter) {
                if(value.before&&value.before->complete&&value.parentAfter->complete&&
                   !value.parentAfter->entries.contains(fs_watch::key(value.directory))) {
                    const QScopedValueRollback<bool> vanished(goneByItself,true);
                    if(!removedCovers(value.directory))q->reconcileRemovedPaths({value.directory});
                    return;
                }
            }
            setMonitorError(current.missing?"The watched folder is missing. Press F5 to retry or open another folder.":
                "Folder monitoring could not obtain a complete snapshot. Press F5 to retry.");
            // A bounded/failed membership scan cannot prove deletion or rename.
            // The independent current-file probe can still establish a revision,
            // and explicit refresh must remain useful in a larger directory.
            // Nothing is told of a folder that is as it was, or all of it would be listed and read again after every look.
            if(seenToChange||value.forced)emit q->filesInvalidated();
            const bool changed=value.imageBefore.known&&value.imageAfter.known&&!(value.imageBefore==value.imageAfter);
            if(value.forced||value.fileEvent||changed)orderDoubt=fs_watch::key(value.directory);
            if(!path.isEmpty()&&!arriving&&value.imageAfter.known&&((value.forced&&!retried)||value.fileEvent||changed)) {
                cache.clear();notifyCacheChanged();const auto target=path;reopen(target,manual,same);
            }
            return;
        }
        setMonitorError(value.coverage?QString{}:QStringLiteral("Folder monitoring is degraded; periodic refresh and F5 remain available."));
        if(!value.before&&!seenToChange&&!value.forced&&!value.fileEvent)return;
        const bool changed=seenToChange||(value.before&&value.before->entries!=current.entries); // `before` can be from before it was too large
        if(!changed&&!value.fileEvent&&!value.forced)return;
        if(changed&&!seenToChange&&!value.fileEvent&&!value.forced)
            if(const auto sidecars=onlySidecars(*value.before,current)) {
                culling.sidecarsChanged(*sidecars);
                // The photo itself can have changed between its opening and the first look at the folder, which both lists have then.
                const auto shown=current.entries.constFind(fs_watch::key(path));
                if(path.isEmpty()||shown==current.entries.cend()||!value.imageBefore.known||value.imageBefore==shown->revision)return;
            }
        orderDoubt=fs_watch::key(value.directory); // checkOrder() follows
        cache.clear();notifyCacheChanged();emit q->filesInvalidated();
        if(removedCovers(path)||removedCovers(path.isEmpty()?value.directory:QString{}))return;
        if(!path.isEmpty()) {
            const auto oldKey=fs_watch::key(path);
            if(!value.renamedImage.isEmpty()) {compare.openPhotoRenamed(value.renamedImage);reopen(value.renamedImage);return;}
            const auto at=current.entries.constFind(oldKey);
            if(at==current.entries.cend()) {
                const QScopedValueRollback<bool> vanished(goneByItself,true);
                q->reconcileRemovedPaths({path});return;
            }
            // Windows case-only renames keep the same lookup key. Publish the
            // directory's actual spelling so navigation still finds the current row.
            if(path!=at->path&&fs_watch::key(path)==fs_watch::key(at->path)) {
                reopen(at->path);return;
            }
            // The folder's entries can be older than the photo on screen. What counts is whether that one has changed.
            const bool revisionChanged=value.imageBefore.known?!(value.imageBefore==at->revision):value.before&&value.before->entries.contains(oldKey)&&
                !(value.before->entries[oldKey].revision==at->revision);
            if(!arriving&&(revisionChanged||value.fileEvent||(value.forced&&!retried))) {
                const auto target=path;reopen(target,manual,same);return;
            }
        }
        // Unrelated membership changes only have the folder listed again, without reopening the unchanged current image.
    }
    // What an observation says about the folder's order, whichever photo it was made for.
    void noteFolder(const fs_watch::Observation& value) {
        if(!value.after)return;
        folderLook=value.after;
        const auto folder=fs_watch::key(value.directory);
        const auto& revision=value.after->revision;
        if(revision.known) { seenStamp=seenFolder==folder?std::max(seenStamp,revision.modified):revision.modified; seenFolder=folder; }
        // Of a folder that is too large to compare, only the event is known. And a file system that keeps no time of change (FAT)
        // can't say whether anything happened between the listing and the first look, so one more listing makes sure.
        if((value.folderEvent&&!value.after->complete)||(value.newFolder&&revision.known&&revision.changed==0))orderDoubt=folder;
        if(value.looked) {
            // The folder answers again, or it does after a first failure. While it answers and still can't be listed, only the
            // pause counts.
            const bool well=revision.known&&!value.after->missing,back=lookedFolder!=folder||!lookedWell||orderFailures==1;
            lookedFolder=folder;lookedWell=well;
            const auto& above=value.parentAfter;
            lookedReach=well?Reach::Well:above&&above->revision.known&&(value.after->missing||!above->entries.contains(folder))?Reach::Gone:Reach::Lost; // E4
            if(well&&back&&orderFailures>0&&folder==folderKey(nav.snapshot().directory))hurryOrder();
        }
        if(value.forced)hurryOrder(); // F5
        if(value.scope!=monitor->generation())checkOrder(); // else after reconcileObservation()
    }
    void doubtOrder() { orderNow=true;orderDoubt=folderKey(nav.snapshot().directory);checkOrder(); }
    // UX-17. The folder is listed again at once, in the background. A listing that is on its way began before the switch, so it isn't
    // taken, and another one follows.
    void listHiddenItems(bool listed) {
        hiddenItems=listed;glancelot::setHiddenItemsListed(listed);
        if(nav.order()&&(nav.orderStale()||orderBusy||freshOrder))doubtOrder();
    }
    // The next listing doesn't wait for the pause. Only one that is due already begins now.
    void hurryOrder() { orderNow=true;if(orderDue.isActive())refreshOrder(); }
    void settleOrder() {
        const auto& known=nav.order();
        if(!known||!known->recent||settlingSerial==known->serial)return;
        settlingSerial=known->serial;
        int wait=kOrderSettleMs;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks&&testHooks->orderSettleMs>0)wait=testHooks->orderSettleMs;
#endif
        orderSettle.start(wait);
    }
    // What a step has seen counts like a report, or a change during a listing would wait for the next step. `nav` forgets it when it
    // takes an order.
    void noteStep() {
        const auto seen=nav.stampSeen();
        if(!seen)return;
        const auto folder=folderKey(nav.snapshot().directory);
        seenStamp=seenFolder==folder?std::max(seenStamp,seen):seen;seenFolder=folder;
    }
    // Has the folder listed again if something says that the known order is out of date.
    void checkOrder() {
        const auto& known=nav.order();
        if(!known)return;
        settleOrder();noteStep();
        const auto folder=folderKey(known->directory);
        const bool changed=seenFolder==folder&&known->stamp<seenStamp&&askedStamp<seenStamp;
        const bool stale=nav.orderStale()&&askedSerial!=known->serial;
        if(orderDoubt!=folder&&!changed&&!stale)return;
        orderDoubt.clear();askedSerial=known->serial;
        if(seenFolder==folder)askedStamp=seenStamp;
        // A pause that runs now is the long one after a success. A listing that waits to be taken may have the rest already.
        if(known->failed&&orderFailures==0&&!orderBusy&&!freshOrder)orderNow=true;
        refreshOrder();
    }
    void refreshOrder(bool completes=false) {
        const auto known=nav.order();
        if(!known)return;
        orderCompletes=orderCompletes||completes;
        if(completes&&orderFailures==0)orderNow=true; // somebody waits for the whole order
        if(orderBusy){orderAgain=true;return;}
        if(!orderNow&&!orderPause.hasExpired()) {
            if(!orderDue.isActive())orderDue.start(int(orderPause.remainingTime())+1);
            return;
        }
        orderDue.stop();orderNow=false;orderClock.start();
        orderBusy=true;orderAgain=false;
        using Order=std::shared_ptr<const glancelot::FolderOrder>;
        auto* watcher=new QFutureWatcher<Order>(q);
        const auto wanted=orderGeneration;
        QObject::connect(watcher,&QFutureWatcher<Order>::finished,q,[this,watcher,wanted] {
            auto order=watcher->future().takeResult();watcher->deleteLater();
            if(wanted!=orderGeneration)return;
            orderBusy=false;
            const bool failed=!order||order->failed;
            orderFailures=failed?orderFailures+1:0;
            auto pause=glancelot::relistPause(orderFailures,orderClock.elapsed());
#ifdef GLANCELOT_FS_WATCH_TESTING
            if(!failed&&testHooks&&testHooks->orderRestMs>0)pause=testHooks->orderRestMs;
#endif
            orderPause.setRemainingTime(pause);
            if(!failed&&order->hiddenListed==hiddenItems) { freshOrder=std::move(order);freshCompletes=freshCompletes||(orderCompletes&&!orderAgain);if(!orderAgain)orderCompletes=false; }
            if(orderAgain||failed)refreshOrder(); // after the pause
            takeFreshOrder();
        });
        // Not on the navigation worker: steps go on meanwhile.
        watcher->setFuture(QtConcurrent::run(sortKeyPool,[known,stop=orderStop.get_token()]()->Order{
            auto order=glancelot::listFolder(known->directory,known->sort,stop);
            if(!order||order->failed||order->files!=known->files)return order;
            auto same=std::make_shared<glancelot::FolderOrder>(*order); // takeFreshOrder() sees at once that nothing has changed
            same->files=known->files;
            return same;
        }));
    }
    // Another folder or another order is shown: what is being listed is of no use any more.
    void dropOrderRefresh() {
        orderStop.request_stop();orderStop=std::stop_source{};++orderGeneration;
        orderBusy=orderAgain=orderCompletes=freshCompletes=false;freshOrder.reset();
        askedStamp=askedSerial=0;
        orderDue.stop();orderSettle.stop();orderPause=QDeadlineTimer();orderNow=false;orderFailures=0;settlingSerial=0;
    }
    // Gives the new listing to `nav`, on the navigation worker, because finding the photo in it takes time in a large folder. Steps
    // that come meanwhile wait those few milliseconds.
    void takeFreshOrder() {
        if(!freshOrder||navigationBusy||pendingNavigation||!navigationReady||!nav.order())return;
        const auto& known=*nav.order();
        if(freshOrder->serial<=known.serial||freshOrder->sort!=nav.sort()||freshOrder->directory.native()!=known.directory.native()) {
            const bool taken=freshOrder->serial==known.serial,completes=std::exchange(freshCompletes,false);
            freshOrder.reset();
            if(!taken){if(completes){orderCompletes=true;refreshOrder();}else checkOrder();} // a step has found out more since it began
            if(known.failed&&!orderBusy){orderNow=true;refreshOrder();} // the rest of a broken order doesn't wait for the pause
            return;
        }
        if(!freshCompletes&&nav.snapshot().row>=0&&freshOrder->files.same(known.files)&&freshOrder->partial==known.partial) {
            // The same photos in the same places: nobody needs to hear of it.
            const auto order=std::exchange(freshOrder,nullptr);
            noteStep();nav.adopt(order);checkOrder();
            return;
        }
        // It is let go only when `nav` has it: a photo that is opened meanwhile drops the result of this job.
        submitNavigation({generation,++navigationGeneration,true,[copy=nav,order=freshOrder,completes=freshCompletes]() mutable {
            const bool taken=copy.adopt(order);
            NavigationResult result{std::move(copy),std::nullopt};result.sortCompletion=result.orderComplete=completes&&taken;return result;
        }});
    }
    static QString noFull() { return QCoreApplication::translate("Status","the photo could not be read in full detail."); }
    static QString tooLargeForFull() { return QCoreApplication::translate("Status","the photo is too large to be shown in full detail."); }
    static QString noMemoryForFull() { return QCoreApplication::translate("Status","there isn't enough free memory for full detail."); }
    static QString smallReference() { return QCoreApplication::translate("Status","The reference shows a smaller version of this photo. There isn't enough image memory for full detail."); }
    void setMonitorError(const QString& message) {
        if(message==monitorError&&(message.isEmpty()||directoryError==message))return;
        const bool owns=directoryError.isEmpty()||directoryError==monitorError;
        monitorError=message;
        // A successful background observation must not erase an explicit failed
        // address visit, which belongs to the user's navigation request.
        if(owns) {
            directoryError=message;if(!message.isEmpty())status=message;
            emit q->stateChanged();
        }
    }
    // The bucket a Fit decode aims at: the longest side of the largest open window, in physical pixels.
    static int viewBucket() {
        using glancelot::detail::DecodeLadder;
        qreal edge=DecodeLadder::instance().viewEdge;
        if(edge<=0) {
            for(const auto* window:QGuiApplication::topLevelWindows())
                if(window->isVisible())edge=std::max(edge,std::max(window->width(),window->height())*window->devicePixelRatio());
            const auto* screen=QGuiApplication::primaryScreen();
            if(edge<=0&&screen)edge=std::max(screen->size().width(),screen->size().height())*screen->devicePixelRatio();
        }
        return DecodeLadder::bucketFor(int(std::ceil(edge)));
    }
    // The apply rule of docs/contracts/DECODE-TIER.md. A result of another generation never gets this far (DecodeClient).
    // Whether this is more than what is shown. A RAW file has two steps of one tier: its preview scaled, then whole.
    bool better(DecodeTier tier,int bucket) const {
        return tierRank(tier)>tierRank(shownTier)||(tier==shownTier&&bucket==0&&shownBucket>0);
    }
    bool mayApply(DecodeTier tier,int bucket,bool refresh) const {
        if(shownGeneration!=generation||image.isNull())return true;
        return better(tier,bucket)||(refresh&&tier==shownTier&&bucket==shownBucket);
    }
    glancelot::PhotoImage photo() const {
        if(image.isNull())return {};
        glancelot::PhotoImage value{image,shownSource,shownGeneration,shownRevision,shownTier};
        value.sourceToken=shownContents;
        if(shownBucket>0)value.moreDetail=[viewer=QPointer<ViewerController>(q),token=shownGeneration,revision=shownRevision] {
            // Queued: a canvas asks while it changes its view.
            if(viewer)QMetaObject::invokeMethod(viewer,[viewer,token,revision]{
                if(!viewer)return;
                if(viewer->d->generation==token)viewer->d->wantDetail();else viewer->d->wantHeldDetail(revision);
            },Qt::QueuedConnection);
        };
        return value;
    }
    static QString lowMemory() { return QCoreApplication::translate("Status","There isn't enough free memory for full detail. Close other programs, and it will appear by itself."); }
    // Someone zoomed past a photo that is scaled because memory was short. (While its full detail is on the way there is
    // nothing to do: it is the only decode, and it is never started again.)
    void wantDetail() {
        if(!detailRefused||retryDetail()||status==lowMemory())return;
        detailStatus=status=lowMemory();emit q->stateChanged();
    }
    // The memory for a step that shows the photo the user opened, and for a decode that runs beside one or for a photo that
    // is not on screen (startEarlyFull, decodeHeld). Those go first in the queue, but must not press other programs.
    static quint64 openAllowance(qint64 held) { return glancelot::detail::DecodeLadder::instance().allowance(glancelot::detail::DecodeClient::memoryAllowance(JobPriority::Foreground,held)); }
    static quint64 strictAllowance(qint64 held=0) { return glancelot::detail::DecodeLadder::instance().allowance(glancelot::detail::DecodeClient::memoryAllowance(JobPriority::Prefetch,held)); }
    // What handlers.fits asks, before there is a worker: the whole photo beside the one on screen. What the codec of a pinned
    // photo keeps isn't known here, so that comes with the probe.
    bool wholeFits(QSize whole,quint64 allowance,qint64 held=0) const {
        const glancelot::detail::DecodeClient::Need need{qint64(whole.width())*whole.height()*4,held};
        return need.total()+quint64(image.sizeInBytes())<=allowance;
    }
    bool retryDetail() {
        if(!detailRefused||loading||decoding())return false;
        if(!wholeFits(shownSource,openAllowance(shownHeld),shownHeld))return false;
        detailRefused=false;detailRetrying=refinementPending=true;detailRetry.stop();
        decode(path,generation,true,Step::Refine);
        return true;
    }
    // What names the contents of a file across two decodes: its path with its proven revision, or else, where the system
    // can't prove one, with its size and time of change.
    static QString contentsOf(const QString& file,const QString& sourceToken,const QString& stamp={}) {
        if(!sourceToken.isEmpty())return sourceToken+":"+file;
        return stamp.isEmpty()?QString{}:"stamp:"+stamp+":"+file;
    }
    static QString contentsOf(const QString& file,const glancelot::detail::DecodeClient::Result& result) {
        return contentsOf(file,result.sourceToken,result.message.value("fileStamp").toString());
    }
    bool idle() const { return !loading&&!refinementPending&&!decoding()&&!fullClient.active(); }
    // The photos that are held have changed, or their turn may have come.
    void heldChanged() {
        QMetaObject::invokeMethod(q,[this]{
            if(status==smallReference()&&!displayManager.referencePhoto().isScaled()){status=firstTierStatus;emit q->stateChanged();}
            if(heldClient.active()&&!heldDelivered) { // released while it was being decoded: nobody waits for it now
                const auto held=displayManager.scaledHeld();
                if(std::none_of(held.begin(),held.end(),[this](const auto& one){return one.photo.revision==heldRevision;}))
                    retire(heldClient,[this]{afterHeld();});
            }
            if(idle())startHeld();
        },Qt::QueuedConnection);
    }
    // Starts the decode of a photo that is held scaled. False if there is none to start.
    bool startHeld(bool onlyWanted=false) {
        if(heldClient.active()||afterEnding)return true; // a decode that waits goes first
        const auto held=displayManager.scaledHeld();
        bool waiting=false;
        for(const bool wanted:{true,false}) {
            if(onlyWanted&&!wanted)break;
            for(const auto& one:held) {
                const auto& photo=one.photo;
                // The photo on screen has its own way to full detail. One whose contents have no name can't be proven the same.
                if((photo.revision==heldWanted)!=wanted||photo.identity==generation||photo.sourceToken.isEmpty()||heldLost.contains(photo.revision)||!wholeAllowed(photo.size()))continue;
                if(heldBackoff||!one.fits||!wholeFits(photo.size(),strictAllowance())){waiting=true;continue;}
                if(unsettledMs()>0) {
                    QTimer::singleShot(unsettledMs(),q,[this,token=generation]{if(token==generation&&idle())scheduleLookahead();});
                    return true;
                }
                decodeHeld(one.path,photo);
                return true;
            }
        }
        if(waiting&&!heldRetry.isActive())heldRetry.start(std::max(heldRetry.interval(),glancelot::detail::DecodeLadder::instance().memoryRetryMs));
        return false;
    }
    void decodeHeld(const QString& file,const glancelot::PhotoImage& photo) {
        cancelLookahead();
        heldRevision=photo.revision;heldDelivered=false;
        glancelot::detail::DecodeClient::Request request{file,1,JobPriority::Foreground};
        request.tier=wholeKey(file).tier;
        const auto over=[this](bool lost){if(lost)heldLost.insert(heldRevision);retire(heldClient,[this]{afterHeld();});};
        glancelot::detail::DecodeClient::Handlers handlers;
        handlers.fits=[this](const glancelot::detail::DecodeClient::Need& need,quint64) {
            const quint64 allowance=strictAllowance(need.held);
            const quint64 others=(decodeClient.active()?decodeClient.need().total():0)+(fullClient.active()?fullClient.need().total():0);
            const quint64 needed=need.total()+others+quint64(image.sizeInBytes());
            if(needed>allowance)return false;
            if(needed+quint64(cache.bytes())>allowance){cache.clear();notifyCacheChanged();}
            return true;
        };
        handlers.failed=[this,over](glancelot::detail::DecodeFailure failure,const QString&) {
            using glancelot::detail::DecodeFailure;
            const bool memory=failure==DecodeFailure::Headroom||failure==DecodeFailure::Admission||failure==DecodeFailure::TransferBuffer;
            if(memory)heldBackoff=true;
            over(!memory);
        };
        handlers.timedOut=[this,over]{over(!heldDelivered);};
        handlers.processError=[this,over](QProcess::ProcessError){over(!heldDelivered);};
        handlers.exited=[this](int,QProcess::ExitStatus){if(!heldDelivered)heldLost.insert(heldRevision);notifyIoStatsChanged();afterHeld();};
        handlers.decoded=[this,file,photo](glancelot::detail::DecodeClient::Result result) {
            heldDelivered=true;
            heldClient.acknowledge();
            if(result.pixels.isNull()){heldBackoff=true;return;}
            // Another picture than the one that was pinned never takes its place.
            if(contentsOf(file,result)!=photo.sourceToken||result.sourceSize!=photo.size()){heldLost.insert(photo.revision);return;}
            glancelot::PhotoImage full{std::move(result.pixels),photo.sourceSize,photo.identity,photo.revision,result.tier};
            full.sourceToken=photo.sourceToken;
            if(!displayManager.refineHeld(full)){heldBackoff=true;return;}
            heldCancels=0;heldRetry.stop();heldRetry.setInterval(0);
            if(heldWanted==photo.revision)heldWanted=0;
            if(std::exchange(heldSaidMemory,false)&&status==lowMemory()){status=firstTierStatus;emit q->stateChanged();}
        };
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks) {
            request.program=testHooks->decoderProgram;request.leadingArguments=testHooks->decoderArguments;
            handlers.started=[this,file](QProcess* process){if(testHooks->workerStarted)testHooks->workerStarted(process,"held",file);};
        }
#endif
        heldClient.start(std::move(request),std::move(handlers));
    }
    void afterHeld() {
        if(loading||decoding()||fullClient.active()||heldClient.active())return;
        if(refinementPending)decode(path,generation,true,Step::Refine); // it may have waited for this memory
        else if(imageReady&&navigationReady)scheduleLookahead();
        else startHeld();
    }
    // Someone zoomed past the pixels of a photo that is pinned or held.
    void wantHeldDetail(quint64 revision) {
        for(const auto& held:displayManager.scaledHeld()) {
            if(held.photo.revision!=revision)continue;
            if(!wholeAllowed(held.photo.size()))return; // there is no more
            heldWanted=revision;heldLost.remove(revision);heldBackoff=false;
            if((!held.fits||!wholeFits(held.photo.size(),strictAllowance()))&&status!=lowMemory()){heldSaidMemory=true;status=lowMemory();emit q->stateChanged();}
            startWantedSoon();
            return;
        }
    }
    void startWantedSoon() {
        QTimer::singleShot(unsettledMs(),q,[this,token=generation]{if(token==generation&&!loading&&unsettledMs()==0)startHeld(true);});
    }
    void show(QImage pixels,DecodeTier tier,int bucket,const glancelot::detail::DecodeFacts& about,const QString& sourceToken,const QString& contents) {
        if(shownGeneration!=generation||shownToken.isEmpty()||shownToken!=sourceToken||!better(tier,bucket))++shownRevision;
        image=std::move(pixels);shownTier=tier;shownBucket=bucket;shownSource=about.sourceSize;shownColour=about.colour;shownFacts=about.file;shownPictures=about.pictures;shownHeld=about.held;shownSeen=about.seen;
        shownPath=path;shownToken=sourceToken;shownContents=contents;shownGeneration=generation;refinementPending=bucket>0;
    }
    // One decode at a time: the whole photo starts when the worker of the step before is gone.
    void continueInFull(Step step) {
        retire(decodeClient,[this,token=generation,step]{
            if(token==generation&&!decoding()&&(step!=Step::Refine||refinementPending))decode(path,token,true,step);
        });
    }
    // Other jobs hold the memory that decodes share. Unlike too little free memory, that passes: go on once there is room. Until
    // then no decoder starts only to be refused. It has its place meanwhile, as a first step that waits.
    void refineWhenAdmitted() {
        waitingPlace=glancelot::detail::admitIoJob(JobPriority::Foreground,0,path);
        retire(decodeClient,[this,token=generation,booked=probedBytes]{ // this session's own lease is back by now, so it can't wake itself
            if(token!=generation)return;
            const auto resume=[this,token,booked]{
                if(token!=generation)return; // it was on its way when the photo was left: detailWake can be the next one's
                const bool wanted=refinementPending&&!decoding();
                if(wanted&&!roomFor(booked))return; // something small has ended
                QObject::disconnect(detailWake);
                if(afterEnding)return; // a first step waits by now, and the place is its own
                const auto place=std::move(waitingPlace); // until the decoder has one
                if(wanted)decode(path,token,true,Step::Refine);
            };
            // Listen first: the last of the other jobs may end on its own thread between the two.
            QObject::disconnect(detailWake);
            detailWake=QObject::connect(&IoScheduler::instance(),&IoScheduler::admissionAvailable,q,resume,Qt::QueuedConnection);
            resume();
        });
    }
    void finishCopy() {
        if(copyRequest==CopyRequest::Waiting){copyRequest=CopyRequest::None;q->copyImageBitmap();}
    }
    void reportDroppedCopy() {
        if(copyRequest!=CopyRequest::Dropped)return; // one that still waits for this photo goes on waiting
        copyRequest=CopyRequest::None;
        status=QCoreApplication::translate("Status","Nothing was copied: you moved to another photo first.");
    }
    // The Fit stays, and the status says why it is all there is.
    void endRefinement(const QString& reason,bool memory=false) {
        const bool again=std::exchange(detailRetrying,false)&&memory;
        detailRefused=memory;
        if(memory) {
            const int first=glancelot::detail::DecodeLadder::instance().memoryRetryMs;
            detailRetry.start(again?std::min(detailRetry.interval()*2,60000):first);
        }
        trace(qPrintable("refinement ended: "+reason));
        refinementPending=false;finishDecodeTrace(glancelot::perf::Failed);
        const auto token=generation;
        const auto released=[this,token]{if(token==generation&&!loading&&imageReady&&navigationReady)scheduleLookahead();};
        if(decodeClient.active())retire(decodeClient,released);
        else {decodeClient.cancel();QMetaObject::invokeMethod(q,released,Qt::QueuedConnection);} // it has ended by itself
        if(!again)detailStatus=status=QCoreApplication::translate("Status","Scaled preview: %1").arg(reason);
        if(std::exchange(copyRequest,CopyRequest::None)!=CopyRequest::None)status=QCoreApplication::translate("Status","Nothing was copied: %1").arg(reason);
        emit q->imageChanged();emit q->stateChanged();
    }
    // Puts a decoded tier on screen, if the apply rule lets it, and says what follows from that.
    void apply(glancelot::detail::DecodeClient::Result result,quint64 token,const QString& source,bool refine,bool refresh) {
        if (result.pixels.isNull()) { if(refine)endRefinement(noMemoryForFull(),true); else fail(memoryReason(),false,true,true); return; }
        if (!refine&&outdated(result.sourceToken)) return;
        rereading=false;
        if (!mayApply(result.tier,result.edge,refresh)) { // the same once more
            finishDecodeTrace(glancelot::perf::Stale);
            if(!refinementPending)decodeClient.stopDeadline(); // the whole photo still waits for this worker to end
            decodeClient.acknowledge();
            return;
        }
        const auto about=facts(result);
        // Two tiers of one proven revision are one photo, so they agree on its size.
        if (refine&&!result.sourceToken.isEmpty()&&result.sourceToken==shownToken&&about.sourceSize!=shownSource) { endRefinement(noFull()); return; }
        const auto contents=contentsOf(path,result);
        show(std::move(result.pixels),result.tier,result.edge,about,result.sourceToken,contents);
        // Pixels that are too large to keep leave a good Fit of the same revision in place; an unproven revision leaves nothing.
        cache.insert({source,result.tier,result.edge},image,result.sourceToken,about);
        if (result.sourceToken.isEmpty()) cache.removeSource(source);
        notifyCacheChanged();
        finishDecodeTrace(glancelot::perf::None,std::uint64_t(image.sizeInBytes()));
        loading=false; imageReady=true; offerReason.clear();
        if(!refinementPending)decodeClient.stopDeadline(); // a Fit's worker must end too: the whole photo waits for it
        const auto described=colourNotice(about);
        if(refine ? status==firstTierStatus||(detailRetrying&&status==detailStatus) : !std::exchange(quietDecode,false))status=described;
        if(!refine){firstTierStatus=described;notePosition(path);reportDroppedCopy();}
        detailRetrying=false;
        decodeClient.acknowledge();
        displayManager.updatePhoto(path, photo(), generation);
        if(const auto reference=displayManager.referencePhoto();!refinementPending&&reference.isScaled()&&photo().hasMoreDetailThan(reference))status=smallReference();
        if(!refine)observe();
        emit q->imageChanged(); emit q->stateChanged();
        if(token==generation&&!refinementPending)finishCopy();
        if(token==generation)scheduleLookahead();
        if(token==generation&&refinementPending&&heldWanted)startWantedSoon();
        if(token==generation&&!refine)loadMetadata(path,token);
    }
    // Starts the whole photo while its Fit is still being decoded, if there is memory for both. Its result waits for the step
    // that the ladder would start next, which then takes it instead of starting a decode (takeEarlyFull). If this one fails or
    // is refused, nobody hears of it: that step runs as if there had been none.
    void startEarlyFull(const QString& file,quint64 token) {
        if(earlyWanted!=token||token!=generation||earlyFull||fullClient.active()||heldClient.active()||!decodeClient.active()||
           IoScheduler::instance().effectiveStorageType(file)==glancelot::StorageDeviceType::Rotational)return; // two readers slow a hard disk down
        glancelot::detail::DecodeClient::Request request{file,token,JobPriority::Foreground};
        request.tier=wholeKey(file).tier;
        const auto over=[this,file,token]{
            retire(fullClient);
            if(token==generation&&earlyStep){const auto step=*std::exchange(earlyStep,std::nullopt);decode(file,token,true,step);}
        };
        glancelot::detail::DecodeClient::Handlers handlers;
        handlers.failed=[over](glancelot::detail::DecodeFailure,const QString&){over();};
        handlers.timedOut=over;
        handlers.processError=[over](QProcess::ProcessError){over();};
        handlers.exited=[this,over,token](int,QProcess::ExitStatus){
            notifyIoStatsChanged();
            if(earlyStep)over();
            else if(token==generation&&!earlyFull&&!loading&&imageReady&&navigationReady)scheduleLookahead();
        };
        handlers.fits=[this,fit=decodeClient.need().total()](const glancelot::detail::DecodeClient::Need& need,quint64) {
            return need.total()+fit+quint64(image.sizeInBytes())+quint64(cache.bytes())<=strictAllowance(need.held);
        };
        handlers.decoded=[this,file,token](glancelot::detail::DecodeClient::Result result) {
            fullClient.stopDeadline();fullClient.acknowledge();
            if(result.pixels.isNull())return; // exited() follows
            earlyFull=EarlyFull{token,std::move(result)};
            if(earlyStep){const auto step=*std::exchange(earlyStep,std::nullopt);decode(file,token,true,step);}
        };
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks) {
            request.program=testHooks->decoderProgram;request.leadingArguments=testHooks->decoderArguments;
            handlers.started=[this,file](QProcess* process){if(testHooks->workerStarted)testHooks->workerStarted(process,"decode",file);};
        }
#endif
        fullClient.start(std::move(request),std::move(handlers));
    }
    int unsettledMs() const {
        const auto wait=glancelot::detail::DecodeLadder::instance().settleMs;
        return currentSince.isValid()?int(std::max<qint64>(0,wait-currentSince.elapsed())):0;
    }
    // True if the whole photo that this step wants is there, and now shown, or on its way.
    bool takeEarlyFull(const QString& file,quint64 token,Step step) {
        if(earlyFull&&earlyFull->generation!=token)earlyFull.reset(); // cancel() has done that already: never another photo's pixels
        if(earlyFull) {
            auto early=std::move(*std::exchange(earlyFull,std::nullopt));
            apply(std::move(early.result),token,wholeKey(file).source,step==Step::Refine,false);
            return true;
        }
        if(!fullClient.active())return false;
        earlyStep=step;
        return true;
    }
    void decode(QString file,quint64 token,bool fresh=false,Step step=Step::First) {
        if(token!=generation||file!=path)return;
        trace("decode:begin");
        stopWaiting();
        cancelLookahead();
        if(step==Step::Refine&&!wholeAllowed(shownSource)){endRefinement(tooLargeForFull());return;}
        if(step!=Step::First) {
            if(takeEarlyFull(file,token,step))return;
        } else if(shownGeneration!=token||image.isNull())currentSince.start();
        // What a try before this one left behind would start the whole photo before this Fit has its memory. The probe sets it again.
        forgetEarly();scaledOnly.reset();
        if(step==Step::Refine&&unsettledMs()>0) { // the Fit is on screen; wait to see whether the user stays
            QTimer::singleShot(unsettledMs(),q,[this,file,token]{
                if(token==generation&&refinementPending&&!decoding())decode(file,token,true,Step::Refine);
            });
            return;
        }
        const bool refine=step==Step::Refine;
        // Pixels of this very selection are on screen but not proven current (EN-11): the new ones may replace an equal tier,
        // and never start below it.
        const bool refresh=!refine&&shownGeneration==token&&!image.isNull();
        const auto key=[&] {
            glancelot::perf::ScopedSpan lookup(glancelot::perf::Stage::CacheLookup,token);
            auto wanted=wholeKey(file);
            if(step==Step::First) {
                if(refresh){wanted.tier=shownTier;wanted.sizeBucket=shownBucket;}
                else if(glancelot::detail::DecodeLadder::instance().enabled){if(wanted.tier==DecodeTier::Full)wanted.tier=DecodeTier::Fit;wanted.sizeBucket=viewBucket();}
            }
            return wanted;
        }();

        const bool revisionOnly=!fresh&&cacheReuseAllowed&&cache.contains(key);
        if(!refine)lastDecodeCacheHit = false;
        perfGeneration = token; perfQueued = glancelot::perf::detail::begin();
        perfRevisionProbe=revisionOnly;
        perfDecoding = -1; perfFlags = perfFirstDecode ? glancelot::perf::Cold : glancelot::perf::None;
        perfFirstDecode = false;
        glancelot::detail::DecodeClient::Request request{file,token,JobPriority::Foreground,revisionOnly,true};
        request.tier=key.tier;request.edge=key.sizeBucket;
        const bool scaled=key.sizeBucket>0&&!revisionOnly;
        if(scaled&&step==Step::First)request.ahead=&decoderAhead;
        glancelot::detail::DecodeClient::Handlers handlers;
        if(scaled)handlers.raiseToFull=[this,token](const glancelot::detail::DecodeClient::Probe& photo) {
            using glancelot::detail::DecodeLadder;
            if(!wholeAllowed(photo.sourceSize)){scaledOnly=token;return false;} // neither now nor beside it
            // A photo that has to be decoded only once is, unless there is memory for the scaled one and none for the whole.
            if(!DecodeLadder::pays(photo))return !photo.scales||photo.size==photo.sourceSize||wholeFits(photo.sourceSize,openAllowance(photo.held),photo.held);
            if(DecodeLadder::instance().beside) { // later in any case: the Fit gets its memory and its answer first
                earlyWanted=token;
                earlyTimer.start(unsettledMs());
            }
            return false;
        };
        handlers.outputReady=[]{trace("decode:message");};
        handlers.started=[this,token,revisionOnly,file](QProcess* process) {
#ifdef GLANCELOT_FS_WATCH_TESTING
            if(testHooks&&testHooks->workerStarted)testHooks->workerStarted(process,revisionOnly?"revision":"decode",file);
            if(token!=generation||!decodeClient.owns(process))return;
#else
            Q_UNUSED(process);Q_UNUSED(file);
#endif
            if(revisionOnly){perfDecoding=perfQueued;perfQueued=-1;return;}
            glancelot::perf::detail::finish(glancelot::perf::Stage::DecodeQueue,token,perfQueued,perfFlags);
            perfQueued = -1; perfDecoding = glancelot::perf::detail::begin();
        };
        // Somebody waits for this decode, or it is a quiet refresh that took the place of the full detail of a scaled photo.
        const auto awaited=[this]{return loading||rereading||(quietDecode&&shownBucket>0);};
        handlers.failed=[this,refine,scaled,step,token,file,fresh](glancelot::detail::DecodeFailure failure,const QString& detail) {
            using glancelot::detail::DecodeFailure;
            trace(qPrintable("failure detail: "+QString::number(int(failure))+" "+detail));
            if(failure==DecodeFailure::WorkerError&&detail==QLatin1String(glancelot::detail::kOnlineOnly)&&!refine){contentIsOnline();return;}
            const bool memory=failure==DecodeFailure::Headroom||failure==DecodeFailure::Admission||failure==DecodeFailure::TransferBuffer;
            if(refine&&failure==DecodeFailure::Admission){refineWhenAdmitted();return;} // no limit and no message: a first step is shown
            const auto wait=[&] {
                afterEnding=[this,file,token,fresh,step]{decode(file,token,fresh,step);};
                waitingPlace=glancelot::detail::admitIoJob(JobPriority::Foreground,0,file);
                endingWait.start();
                retire(decodeClient);
                compare.giveWay();
            };
            if(failure==DecodeFailure::Admission&&endingBytes>0&&roomForProbed(endingBytes)){wait();return;}
            if(memory&&heldClient.active()) {
                // A pinned photo has the memory. The photo on screen goes first, but its full detail can wait until that is done.
                if(refine)retire(decodeClient,[this]{afterHeld();});
                else {
                    retire(decodeClient);
                    retire(heldClient,[this,token,file,step]{if(token==generation&&!decoding())decode(file,token,true,step);});
                }
                return;
            }
            if(refine){endRefinement(memory?noMemoryForFull():noFull(),memory);return;}
            if(failure==DecodeFailure::Admission){wait();return;} // only another large job can be in its way. Those end soon, or give way
            if(scaled&&!memory&&failure!=DecodeFailure::ProtocolMismatch&&scaledOnly!=token){continueInFull(Step::FullInstead);return;}
            switch(failure) {
            case DecodeFailure::WorkerError: fail(workerReason(detail),true,workerCanPass(detail)); return;
            case DecodeFailure::Headroom:
            case DecodeFailure::Admission:
            case DecodeFailure::TransferBuffer: fail(memoryReason(),false,true,true); return;
            case DecodeFailure::ProtocolMismatch: fail(QCoreApplication::translate("Status","The part of Glancelot that reads photos is from another version. Install Glancelot again.")); return;
            case DecodeFailure::ControlLimit:
            case DecodeFailure::InvalidResponse:
            case DecodeFailure::InvalidRevision:
            case DecodeFailure::InvalidAllocation:
            case DecodeFailure::InvalidSourceToken:
            case DecodeFailure::InvalidTier:
            case DecodeFailure::InvalidGeometry:
            case DecodeFailure::UnknownResponse: fail(unexpectedReason()); return;
            }
        };
        handlers.timedOut=[this,refine]{
            if(refine){endRefinement(noFull());return;}
            if(refinementPending){continueInFull(Step::Refine);return;} // the Fit is on screen; only its worker would not end
            fail(QCoreApplication::translate("Status","Opening this photo timed out. Its drive may be slow or disconnected. Open it again, or choose another photo."),false,true);
        };
        handlers.processError=[this,file,refine,scaled,awaited,token](QProcess::ProcessError error){
            if(refine){if(refinementPending)endRefinement(noFull());return;}
            if(refinementPending)return; // exited() follows and goes on
            if(scaled&&error!=QProcess::FailedToStart&&scaledOnly!=token){continueInFull(Step::FullInstead);return;}
            // A second try, after the late first look at the folder, has nothing new to say. But no exited() follows, so end it
            // here, or its deadline would replace the reason on screen.
            if(error==QProcess::FailedToStart&&!awaited()&&!quietDecode){retire(decodeClient);return;}
            // Windows takes about 32,000 characters for a program and its arguments.
            if(awaited()&&error==QProcess::FailedToStart&&file.size()>30000) fail(QCoreApplication::translate("Status","The path of this photo is too long. Shorten the name of a folder above it, then open it again."));
            else if(awaited()) fail(error==QProcess::FailedToStart ? QCoreApplication::translate("Status","A part of Glancelot is missing (glancelot-decoder), so photos can't be opened. Install Glancelot again.") : stoppedReason());
        };
        handlers.exited=[this,token,file,refine,scaled,awaited](int code,QProcess::ExitStatus exit) {
            notifyIoStatsChanged();
            if(refinementPending) { // its Fit is on screen: go on to the whole photo, or say that there will be none
                if(refine)endRefinement(noFull());
                else decode(file,token,true,Step::Refine);
                return;
            }
            if(scaled&&awaited()&&scaledOnly!=token){decode(file,token,true,Step::FullInstead);return;} // ended without a picture
            if (awaited()) fail(exit==QProcess::CrashExit || code!=0 ? stoppedReason() : unexpectedReason());
            else if (imageReady && navigationReady) { scheduleLookahead(); }
        };
        // Include decoder source/converted buffers, what the codec keeps, shared transfer and parent copy.
        handlers.fits=[this,refine](const glancelot::detail::DecodeClient::Need& need,quint64 allowance) {
            probedBytes=glancelot::detail::bookedBytes(need.bytes,need.held);
            const auto& ladder=glancelot::detail::DecodeLadder::instance();
            const quint64 most=ladder.allowance(allowance,!refine);
            allowance=ladder.allowance(allowance); // the cached photos go first, also where only a container is short
            const quint64 needed=need.total()+quint64(image.sizeInBytes());
            if(heldClient.active()&&needed+heldClient.need().total()>most)return false; // failed() makes room
            if (needed+quint64(cache.bytes())>allowance) { cache.clear();notifyCacheChanged(); if (needed>most) return false; }
            return true;
        };
        handlers.revision=[this,token,key,file](const QString& sourceToken) {
            if(outdated(sourceToken))return;
            glancelot::detail::DecodeCacheKey hit;glancelot::detail::DecodeFacts about;
            const QImage reused=cache.reuse(key,sourceToken,&hit,&about);
            finishDecodeTrace(glancelot::perf::None);
            const auto copying=copyRequest; // the same photo, loaded again: a copy that waits for it still does
            cancel(); // Retire this process before callbacks can select another image.
            copyRequest=copying;
            if(reused.isNull()) {
                if(cache.removeSource(key.source))notifyCacheChanged();
                if(token==generation)decode(file,token,true);
                return;
            }
            const auto hitStart=glancelot::perf::detail::begin();
            const auto contents=contentsOf(path,sourceToken);
            show(reused,hit.tier,hit.sizeBucket,about,sourceToken,contents);lastDecodeCacheHit=true;loading=false;imageReady=true;
            firstTierStatus=status=colourNotice(about);notePosition(path);reportDroppedCopy();
            glancelot::perf::detail::finish(glancelot::perf::Stage::Decode,token,hitStart,
                glancelot::perf::Flag::CacheHit,std::uint64_t(image.sizeInBytes()));
            displayManager.updatePhoto(path, photo(), generation);
            observe();notifyCacheChanged();emit q->imageChanged();emit q->stateChanged();
            if(token==generation)scheduleLookahead();
            if(token==generation)loadMetadata(path,token);
            if(token==generation&&refinementPending&&!decoding())decode(file,token,true,Step::Refine);
            else if(token==generation&&!refinementPending)finishCopy();
        };
        handlers.decoded=[this,token,key,refine,refresh](glancelot::detail::DecodeClient::Result result) {
            apply(std::move(result),token,key.source,refine,refresh);
        };
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks) {
            request.program=testHooks->decoderProgram;
            request.leadingArguments=testHooks->decoderArguments;
        }
#endif
        if(decodeClient.active())retire(decodeClient); // start() would stop it too, but its share wouldn't be counted
        decodeClient.start(std::move(request),std::move(handlers));
        trace("decode:started");
    }
    // E4. The one thread of the jobs, and one more for each that hangs. The search for the next folder ahead has its own (F-123).
    void roomForNavigation() { stepPool->setMaxThreadCount(1+stuckRuns); }
    void passStuckNavigation() {
        if(!navigationBusy)return;
        if(!navigationStarted->load()) { stuckNavigation.start(stuckMs); return; } // it has no thread yet, so it doesn't hang
        if(!pendingNavigation&&navigationSequence==navigationGeneration)return; // somebody waits for just this one
        if(stuckRuns>=kMostStuck){stuckNavigation.start(stuckMs);return;}
        ++stuckRuns;++navigationRun;roomForNavigation();
        navigationBusy=false;
        if(!pendingNavigation) {
            serveStep();
            if(!navigationBusy){reconcileObservation();if(failure.lost)followFolder();}
            emit q->stateChanged();
            return;
        }
        auto pending=std::move(*pendingNavigation);pendingNavigation.reset();
        submitNavigation(std::move(pending));
    }
    void serveStep() {
        if(navigationBusy||pendingNavigation||!navigationReady||navigationIntents.empty()||recoveryUx.moving())return;
        if(recoveryUx.newest().kind!=Move::Kind::Step)noteUserMove(Move::Kind::Step);
        const auto intent=navigationIntents.front();navigationIntents.pop_front();navigate(intent.first,intent.second);
    }
    void submitNavigation(NavigationJob job) {
        trace("navigation:submit");
        cancelLookahead();
        // At most one running job and one replacement pending job, including rapid open storms.
        if (navigationBusy) { pendingNavigation=std::move(job); if(!stuckNavigation.isActive())stuckNavigation.start(stuckMs); return; }
        navigationBusy=true;
        const auto run=++navigationRun;
        const auto started=std::make_shared<std::atomic_bool>(false);navigationStarted=started;
        navigationSequence=job.sequence;stuckNavigation.start(stuckMs);
        auto* future=new QFutureWatcher<NavigationResult>(q);
        const auto token=job.token,sequence=job.sequence;
        const bool scanJob=job.scan;
        const QString emptyMessage=job.emptyMessage;
        QObject::connect(future,&QFutureWatcher<NavigationResult>::finished,q,[this,future,token,sequence,scanJob,emptyMessage,run]{
            trace("navigation:finished");
            if(run!=navigationRun) { future->deleteLater(); --stuckRuns; roomForNavigation(); return; } // E4: it hung, and nobody waits for it
            auto result=future->result(); future->deleteLater(); navigationBusy=false; navigationSettling=true;
            if (token==generation && sequence==navigationGeneration) {
                // E4: the newest move has arrived, before anything that follows is taken for the previous tab's. Or it fails below.
                const bool moved=recoveryUx.isListedBy(sequence),own=recoveryUx.newest().own();
                if(moved&&(result.destination||(result.directoryVisit?!result.directoryFailed:own&&!result.navigator.snapshot().directory.empty())))recoveryUx.end(End::Arrived);
                if(result.directoryVisit) {
                    directoryError=result.directoryFailed?result.message:QString{};
                    if(result.directoryFailed) { status=result.message; emit q->stateChanged(); }
                    else if(!result.destination) {
                        ++generation; cancel();
                        path.clear(); image=QImage{}; imageReady=false; loading=false; metadataModel.clear();
                        displayManager.updateImage(QString(), QImage(), generation);
                        lastDecodedPath.clear();
                        const auto visited=displayPath(result.navigator.snapshot().directory);
                        if(tab==Tab::Settled||settlesIn(visited)) { // F015: a reconcile's visit of another folder never settles a switch
                            pendingImage.clear(); setTab(Tab::Settled);
                            pendingFolder=visited;
                            positionRetries=0;positionDirty=slot>0;
                            if(positionDirty)positionTimer.start();
                        }
                    }
                }
                const bool clearedImage=result.directoryVisit&&!result.directoryFailed&&!result.destination;
                const auto oldDir = displayPath(nav.snapshot().directory);
                const auto oldOrder=nav.order();
                nav=std::move(result.navigator); nav.setBoundary(boundaryValue(boundary));
                if(oldOrder&&nav.order()!=oldOrder&&(!nav.order()||nav.order()->directory!=oldOrder->directory||nav.order()->sort!=oldOrder->sort)) {
                    const bool wanted=orderBusy||freshOrder;
                    dropOrderRefresh();
                    // The reason for it may be younger than this listing. A folder that was left is listed when it is opened again.
                    if(wanted&&nav.order()&&nav.order()->directory==oldOrder->directory)orderDoubt=folderKey(oldOrder->directory);
                }
                if(result.orderComplete)freshCompletes=false; // said once
                observe();
                const auto newDir = displayPath(nav.snapshot().directory);
                const bool folderCrossed = !oldDir.isEmpty() && !newDir.isEmpty() && fs_watch::key(oldDir) != fs_watch::key(newDir); // E4: QDir would ask the drive
                if (folderCrossed && !filter.isPersistent() && filter.isActive()) {
                    filter.clear();
                    emit q->filterChanged();
                }
                if(clearedImage)emit q->imageChanged();
                holdSortKeys();
                navigationReady=true;
                // E4: on its way out, a tab's photo that was only tried is still the current one. open() below says where the view is now.
                if(!moved||!result.destination)emit q->stateChanged();
                emit q->currentStorageTypeChanged();
                if(!loading && imageReady) scheduleLookahead();
                if(result.folderLost) { lookedFolder=folderKey(nav.snapshot().directory); lookedWell=false; lookedReach=Reach::Lost; tellRecovery(); }
                if(result.destination) { if(result.step)nextWish=Wish::Stay; navigationOpen=true; q->open(displayPath(*result.destination)); navigationOpen=false; emit q->photoOpened(path,result.directoryVisit||result.firstPhoto); }
                else if(result.sortCompletion) {
                    // A partial order says so until the rest is in; that must not replace what has been said since.
                    if(nav.sortPartial())sortingFeedback=status=sortingStatus(nav.sort());
                    else if(!result.orderComplete||(!status.isEmpty()&&status==sortingFeedback))setSortFeedback(QString("Sorted by %1%2").arg(sortLabel(nav.sort().key),nav.sort().descending?" (reversed)":""));
                    emit q->stateChanged();
                }
                else if(scanJob && !result.message.isEmpty()) { status=result.message; emit q->stateChanged(); }
                else if(!scanJob) { status=!result.message.isEmpty() ? result.message : result.folderLost ? glancelot::RecoveryUx::lostFolderText() : emptyMessage.isEmpty() ? QString("Folder boundary reached. Change the boundary mode or choose another image.") : emptyMessage; emit q->stateChanged(); }
                if(recoveryUx.isListedBy(sequence)) { if(own)unavailableDenied=result.folderDenied; recoveryUx.end(End::Failed); }
                else if(result.directoryFailed)listAgain();
                if(!path.isEmpty()&&fs_watch::key(displayPath(nav.snapshot().current))==fs_watch::key(path))recoveryUx.found(path); // listed, so the drive has answered
                if(!result.destination && !navigationBusy && !pendingNavigation && needsResort()) startResort();
                takeFreshOrder(); // before the next step that waits, or a held key would keep it off for good
                serveStep();
            }
            if(!navigationBusy && pendingNavigation) { auto pending=std::move(*pendingNavigation); pendingNavigation.reset(); submitNavigation(std::move(pending)); }
            serveStep(); // E4: one that waited for a job which was dropped
            // What the app does by itself (a rename that is followed, a photo that is removed) has taken the place of the move's job. The
            // person still wants to go there.
            if(const auto move=recoveryUx.newest();!navigationBusy&&!pendingNavigation&&move.phase==Move::Phase::Lists) {
                settleSerial=openSerial;
                if(move.kind==Move::Kind::Search)searchFolder(move.folder,true);else listFolder(move.folder,true);
            }
            if(!navigationBusy)takeFreshOrder();
            showCompleteOrder();
            if(!navigationBusy)reconcileObservation();
            if(!navigationBusy&&failure.lost)followFolder(); // E4
            checkOrder();
            navigationSettling=false; emit q->stateChanged(); // the step has settled (R3-B1): the UI may now read a boundary from an unchanged filePath
        });
        std::function<void()> hold;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if(testHooks)hold=testHooks->beforeNavigation;
#endif
        future->setFuture(QtConcurrent::run(stepPool,[work=std::move(job.work),stepIn=job.stepIn,sequence,started,hold=std::move(hold)]() mutable { started->store(true); if(hold)hold(); glancelot::perf::detail::GenerationContext context(sequence); const glancelot::SortKeyScope scope(stepIn); return work(); }));
    }
    // Applies a new file order on the navigation worker (never the GUI thread); the current image stays current.
    // The navigator the UI shows can be older than a job that is still in flight, so a re-sort is only ever built
    // from an accepted navigator: immediately when idle, otherwise by the completion of the job already running.
    bool needsResort() const { return !nav.snapshot().current.empty() && !(nav.sort()==sortSpec); }
    void setSortFeedback(const QString& prefix) {
        sortFeedbackPrefix=prefix;
        sortFeedback=prefix+(sortSavePending?" for this session; saving settings is pending.":sortSaved?".":" for this session; settings could not be saved.");
        status=sortFeedback;
    }
    static QString noPhotos(const Navigator& folder) {
        return folder.order()&&folder.order()->leftOut?QCoreApplication::translate("Status","No supported images in this folder. Hidden photos were left out; you can show them in Settings, under Browsing."):QStringLiteral("No supported images in this folder.");
    }
    static QString sortLabel(glancelot::SortKey key) {
        return key==glancelot::SortKey::Captured?QCoreApplication::translate("Status","date taken"):key==glancelot::SortKey::Modified?QCoreApplication::translate("Status","date modified"):key==glancelot::SortKey::Dimensions?QCoreApplication::translate("Status","dimensions"):sortKeyName(key);
    }
    static QString sortingStatus(const glancelot::SortSpec& sort) {
        return QCoreApplication::translate("Status","Sorting by %1%2…").arg(sortLabel(sort.key),sort.descending?QCoreApplication::translate("Status"," (reversed)"):QString());
    }
    static QString folderKey(const std::filesystem::path& folder) { return folder.empty()?QString():fs_watch::key(displayPath(folder)); }
    // The order for a job that lists `folder`: the one that shows while the keys of a new one are being read there.
    glancelot::SortSpec orderFor(const std::filesystem::path& folder) const {
        return !sortKeyFolder.isEmpty()&&sortKeyFolder==folderKey(folder)&&sortKeyFolder==folderKey(nav.snapshot().directory)?nav.sort():sortSpec;
    }
    void holdSortKeys() {
        const auto folder=folderKey(nav.snapshot().directory);
        if(!sortKeyFolder.isEmpty()&&sortKeyFolder!=folder){sortKeyStop.request_stop();sortKeyFolder.clear();}
        const bool wanted=!folder.isEmpty()&&glancelot::detail::needsSortKeys(sortSpec.key);
        if(wanted?sortKeys&&sortKeys->folder()==folder:!sortKeys)return;
        const auto before=std::move(sortKeys); // until the next one is held
        sortKeysComplete=false;
        if(wanted)sortKeys=std::make_unique<glancelot::SortKeyLease>(displayPath(nav.snapshot().directory),[this]{sortKeysComplete=true;showCompleteOrder();});
    }
    // Takes the whole order for next/previous and the filmstrip.
    void showCompleteOrder() {
        if(!sortKeysComplete||navigationBusy||pendingNavigation||!navigationReady||!sortKeyFolder.isEmpty())return;
        sortKeysComplete=false;
        if(glancelot::detail::needsSortKeys(nav.sort().key))refreshOrder(true);
    }
    // Reads the keys for a new order of the folder that is shown. False if they are there already.
    bool readSortKeysFirst() {
        const auto folder=nav.snapshot().directory;const auto key=folderKey(folder);
        if(!glancelot::detail::needsSortKeys(sortSpec.key)||glancelot::sortKeysShown(displayPath(folder)))return false;
        if(sortKeyFolder==key)return true;
        sortKeyStop.request_stop();sortKeyStop=std::stop_source{};
        sortKeyFolder=key;
        auto* watcher=new QFutureWatcher<void>(q);
        const auto stop=sortKeyStop.get_token();
        QObject::connect(watcher,&QFutureWatcher<void>::finished,q,[this,watcher,stop] {
            watcher->deleteLater();
            if(stop.stop_requested())return;
            sortKeyFolder.clear();
            if(!navigationBusy&&navigationReady&&!pendingNavigation&&needsResort())resort();
        });
        watcher->setFuture(QtConcurrent::run(sortKeyPool,[folder,spec=sortSpec,stop]{glancelot::sortedImageFiles(folder,spec,stop);}));
        return true;
    }
    void startResort() { if(!readSortKeysFirst())resort(); }
    void resort() {
        navigationReady=false;
        Navigator copy=nav;
        copy.setCancellation(navigationStop.get_token());
        const auto next=sortSpec;
        submitNavigation({generation,++navigationGeneration,true,[copy,next]() mutable {
            copy.setSort(next);
            return NavigationResult{std::move(copy),std::nullopt,{},false,false,true};
        }});
    }
    void changeSort(const glancelot::SortSpec& next) {
        if (next==sortSpec) return;
        const auto previous=sortSpec;
        sortSpec=next;
        QJsonObject fields;
        if(next.key!=previous.key)fields["key"]=sortKeyName(next.key);
        if(next.descending!=previous.descending)fields["descending"]=next.descending;
        if(next.seed!=previous.seed || (next.key==SortKey::Shuffle && next.key!=previous.key))fields["seed"]=double(next.seed);
        for(auto it=fields.begin();it!=fields.end();++it)pendingSortFields[it.key()]=it.value();
        const auto pending=pendingSortFields;
        const auto deferred=std::make_shared<bool>(false);
        sortSaved=false;sortSavePending=true;
        const bool accepted=settings_detail::saveWithRetry(q,"sort",[pending](QJsonObject& object){
            auto stored=object.value("sort").toObject();for(auto it=pending.begin();it!=pending.end();++it)stored[it.key()]=it.value();object["sort"]=stored;
        },[this,deferred](SettingsStatus result){
            sortSavePending=false;sortSaved=result.ok();if(result.ok())pendingSortFields={};
            if(*deferred&&!sortFeedback.isEmpty()&&status==sortFeedback){setSortFeedback(sortFeedbackPrefix);emit q->stateChanged();}
        });
        if(!accepted)sortSavePending=false;
        *deferred=true;
        if (nav.snapshot().current.empty()) {
            setSortFeedback("File order updated");
            emit q->stateChanged(); return;
        }
        holdSortKeys();
        if(!glancelot::detail::needsSortKeys(next.key)&&!sortKeyFolder.isEmpty()){sortKeyStop.request_stop();sortKeyFolder.clear();}
        sortingFeedback=status=sortingStatus(next);
        emit q->stateChanged();
        if (!navigationBusy && navigationReady && !pendingNavigation) startResort();
    }
    void scan(const QString& file,quint64 token) {
        navigationReady=false;
        const auto oldRoot=nav.snapshot().root;
        navigationStop.request_stop(); navigationStop=std::stop_source{};
        const auto cancellation=navigationStop.get_token();
        Navigator fallback=away()?Navigator{}:nav;fallback.setCancellation(cancellation); // E4: the list of the previous tab isn't this one's
        const auto folder=nativePath(file).parent_path();
        const auto spec=orderFor(folder);
        const bool known=nav.order()&&spec==nav.sort()&&folderKey(folder)==folderKey(nav.snapshot().directory);
        submitNavigation({token,++navigationGeneration,true,[file,oldRoot,cancellation,spec,known,fallback=std::move(fallback)]() mutable {
            if(known) {
                Navigator copy=fallback;
                if(copy.openKnown(nativePath(file)))return NavigationResult{std::move(copy),std::nullopt};
            }
            Navigator result; std::error_code error;
            result.setCancellation(cancellation);
            result.setSort(spec); // nothing is listed yet, so this is free
            if(!result.open(nativePath(file),error)) {
                // E4: a photo that may not be read still has neighbours to go on to.
                Navigator beside;beside.setCancellation(cancellation);beside.setSort(spec);
                if(error!=std::errc::permission_denied||!beside.openDirectory(nativePath(file).parent_path(),error)||!beside.openKnown(nativePath(file)))
                    return NavigationResult{std::move(fallback),std::nullopt};
                result=std::move(beside);
            }
            if(!oldRoot.empty())result.setRoot(oldRoot);
            return NavigationResult{std::move(result),std::nullopt};
        }});
    }
    // Neither the folder nor the one above it is there, so it isn't the folder's fault. For a worker: it asks the drive.
    static bool outOfReach(const std::filesystem::path& folder) {
        const auto away=[](const std::filesystem::path& where){std::error_code error;return !std::filesystem::is_directory(glancelot::detail::systemPath(where),error);};
        return away(folder)&&away(folder.parent_path());
    }
    // Why a folder can't be shown: what happened, then what helps. For a worker: it asks the drive.
    static NavigationResult refusal(Navigator stays,const QString& folder) {
        std::error_code error;
        const std::filesystem::directory_iterator readable(glancelot::detail::systemPath(nativePath(folder)),error);
        const QString name=QFileInfo(folder).fileName(),shown=folder.isEmpty()?QCoreApplication::translate("Status","That folder"):glancelot::detail::displayName(name.isEmpty()?folder:name); // a drive has no name
        const bool denied=error==std::errc::permission_denied; // by the error, and the drive isn't blamed for it
        NavigationResult refused{std::move(stays),std::nullopt,(denied?QCoreApplication::translate("Status","Glancelot isn't allowed to read %1. Check its permissions, then try again.")
            :error&&!folder.isEmpty()&&outOfReach(nativePath(folder))?QCoreApplication::translate("Status","Glancelot can't reach %1. Check that its drive or network share is connected, then try again.")
            :QCoreApplication::translate("Status","%1 cannot be read. Check that it still exists and that you may open it.")).arg(shown),true,true};
        refused.folderDenied=denied;
        return refused;
    }
    // `move`: for the open move of the person, and not something that the app does by itself.
    void listFolder(const QString& folder,bool move,bool nowhere=false) {
        navigationIntents.clear();
        navigationStop.request_stop();navigationStop=std::stop_source{};
        const auto cancellation=navigationStop.get_token();
        Navigator copy=nav;copy.setCancellation(cancellation);
        const auto number=recoveryUx.newest().number;
        directoryError.clear();emit q->stateChanged();
        if(number!=recoveryUx.newest().number)return; // a listener has gone somewhere else
        submitNavigation({generation,++navigationGeneration,false,[copy,folder,sort=sortSpec,cancellation,nowhere]() mutable {
            glancelot::drive_look::before(folder); // E4
            Navigator target; target.setCancellation(cancellation); target.setSort(sort);
            std::error_code error;
            if(nowhere||!target.openDirectory(nativePath(folder),error))return refusal(std::move(copy),nowhere?QString():folder);
            // Keep an explicitly widened traversal scope for visits inside it. Visits
            // outside it still start a bounded scope at the requested directory.
            if (!copy.snapshot().root.empty()) target.setRoot(copy.snapshot().root);
            const auto current=target.snapshot().current;const QString message=noPhotos(target);
            return NavigationResult{std::move(target),current.empty()?std::nullopt:std::optional(current),message,true,false};
        },"No supported images in this folder."});
        if(move)recoveryUx.lists(navigationGeneration);
    }
    void searchFolder(const QString& folder,bool move) {
        navigationIntents.clear();
        // Newest folder request wins: stop whatever search or step is still running and start from a fresh token.
        navigationStop.request_stop(); navigationStop=std::stop_source{};
        Navigator copy=nav;
        const auto cancellation=navigationStop.get_token();
        copy.setCancellation(cancellation);
        submitNavigation({generation,++navigationGeneration,false,[copy,directory=nativePath(folder),cancellation]() mutable {
            glancelot::drive_look::before(displayPath(directory)); // E4
            // Bounded preorder search (500 folders): a huge or hostile tree cannot occupy the navigation thread.
            const auto found=firstImageInSubtree(directory,cancellation);
            if(found.image) {
                const auto previousRoot=copy.snapshot().root;
                const bool preserveRoot=insideRoot(displayPath(previousRoot),displayPath(directory));
                // Publish the destination and its navigation snapshot together, including child-folder visits.
                std::error_code error;
                if(!copy.open(*found.image,error))
                    return NavigationResult{std::move(copy),std::nullopt,"Folder contents changed or cannot be read. Try opening the folder again."};
                copy.setRoot(preserveRoot ? previousRoot : directory);
            }
            NavigationResult result{std::move(copy),found.image,{}}; result.firstPhoto=true;
            if(!found.image) {
                if(!found.accessible) return refusal(std::move(result.navigator),displayPath(directory));
                if(found.exhausted) result.message="No supported images found in the first 500 folders searched. Open a more specific folder.";
                else if(found.hidden) result.message=QCoreApplication::translate("Status","No supported images in that folder or its subfolders. Hidden files and folders were left out; you can show them in Settings, under Browsing.");
            }
            return result;
        },"No supported images in that folder or its subfolders."});
        if(move)recoveryUx.lists(navigationGeneration);
    }
    // Whether the step that opens `file` has settled it in `nav` already, so there is nothing left to look up.
    bool standsAt(const QString& file) const {
        const auto& now=nav.snapshot();
        return navigationReady&&!navigationBusy&&!pendingNavigation&&now.row>=0&&fs_watch::key(displayPath(now.current))==fs_watch::key(file)
            &&orderFor(now.directory)==nav.sort();
    }
    void navigate(int direction,bool folderOnly) {
        if(!navigationReady || navigationBusy) {
            glancelot::endSortKeyWait(); // the user wants to move on, not to wait for a folder's order
            if(navigationBusy&&navigationSequence!=navigationGeneration&&!stuckNavigation.isActive())stuckNavigation.start(stuckMs/3); // E4: nor for a job that was dropped
            if(navigationIntents.size()<32) navigationIntents.emplace_back(direction,folderOnly);
            else { status=QCoreApplication::translate("Status","Navigation queue full; release the key or wheel to catch up."); emit q->stateChanged(); }
            return;
        }
        cancelLookahead();
        Navigator copy=nav;
        const auto cancellation=navigationStop.get_token();
        copy.setCancellation(cancellation);
        submitNavigation({generation,++navigationGeneration,false,[copy=std::move(copy),direction,folderOnly,shown=shownOnly()]() mutable {
            // An active filter limits steps inside the folder (grid and traversal agreement).
            Navigator::Accept accept;
            const auto marks=folderOnly?glancelot::MarkPassPtr{}:shown.marks;
            if(shown.active())accept=[&shown](const std::filesystem::path& file){return shown.passes(file);};
            // C2B: with a filter by marks the step starts from the photo that is open, also when its own mark has just taken it out. And it
            // stops at a photo whose marks aren't known yet: what lies behind that one is perhaps not the next match, so the folder isn't left.
            // Of another folder no marks are known, so its first photo opens.
            const auto here=copy.snapshot().current;
            if(marks)accept=[&shown,&marks,&here,folder=here.parent_path()](const std::filesystem::path& file){
                return shown.passesName(file)&&(file==here||file.parent_path()!=folder||marks->shows(displayPath(file))||marks->isOpen(displayPath(file)));};
            const Navigator before=marks?copy:Navigator{};
            auto destination=folderOnly ? copy.folder(direction) : copy.stepKnown(direction,accept);
            if(marks&&destination&&destination->parent_path()==here.parent_path()&&!marks->shows(displayPath(*destination)))
                return NavigationResult{before,std::nullopt,*destination==here?QCoreApplication::translate("Status","No other photo here matches the filter.")
                    :QCoreApplication::translate("Status","The marks of this folder are still being read. Try again in a moment.")};
            NavigationResult result{std::move(copy),destination};result.step=true;
            if(!destination) { // E4: the end of the folder, or is the folder itself away?
                const auto& folder=result.navigator.snapshot().directory; // not by its time: the top folder of a FAT volume has none
                result.folderLost=!folder.empty()&&outOfReach(folder);
            }
            return result;
        },{},displayPath(nav.snapshot().directory)});
        recoveryUx.steps(navigationGeneration);stepJob=navigationGeneration;
    }
    // B9 (F057): adds the tabs of before a crash beside the open ones and goes to `active`, like a switch to any other tab. Returns what
    // doesn't fit in. What was opened since keeps its tab, and with nothing open the tabs take the window, as restoreWindow() does.
    QList<TabRecord> addTabs(const QList<TabRecord>& saved,int active) {
        const auto here=activeLocation(),target=saved.at(active);
        const bool nothing=tabList.isEmpty()&&here==TabRecord{};
        auto all=tabList.isEmpty()?QList<TabRecord>{here}:tabList;
        all[activeTabIndex]=here;
        if(nothing)all.clear();
        const auto room=recovery::MaxTabs-all.size();
        QList<TabRecord> fresh,left;
        for(const auto& record:saved)if(!all.contains(record))fresh.append(record);
        while(fresh.size()>room) { // the one that was active is the last to stay out
            const auto last=fresh.size()>1&&fresh.last()==target?fresh.size()-2:fresh.size()-1;
            left.prepend(fresh.takeAt(last));
        }
        all+=fresh;
        const auto index=int(all.indexOf(target));
        if(index<0)return left; // no room for any
        if(all.size()>1)tabList=all;
        if(!nothing){if(!q->activateTab(index)){positionDirty=slot>0;if(positionDirty)positionTimer.start();emit q->tabsChanged();}return left;}
        activeTabIndex=all.size()>1?index:0;
        compare.end();settleOn(target);
        positionDirty=slot>0;if(positionDirty)positionTimer.start();
        emit q->tabsChanged();
        goToTarget();
        return left;
    }
    // Declared last, so that it goes first.
    glancelot::RestoreOffer restoreOffer{q,{[this]{return glancelot::RestoreOffer::Now{safeMode,explicitPositionIntent,restoreRequested,!loading&&!q->navigating(),activeLocation()};},
                                            [this](const QList<TabRecord>& saved,int active){return addTabs(saved,active);}}};
};

ViewerController::ViewerController(QObject* parent):QObject(parent),d((glancelot::resource::configureProcessLedger(),std::make_unique<Private>(this))){ // E1: ledger budget construction first
    auto* culling=&d->culling; // C2A
    connect(this,&ViewerController::stateChanged,culling,&glancelot::CullingController::follow);
    connect(this,&ViewerController::imageChanged,culling,&glancelot::CullingController::follow);
    connect(&d->compare,&glancelot::CompareController::changed,culling,&glancelot::CullingController::follow); // C3
    connect(this,&ViewerController::filesInvalidated,culling,&glancelot::CullingController::folderChanged);
    connect(this,&ViewerController::configurationReloaded,culling,&glancelot::CullingController::loadSettings);
    // C2B: a filter by marks is a filter of the folder like the one by name, and a tag goes with its photo.
    connect(culling,&glancelot::CullingController::filterChanged,this,[this]{d->cancelLookahead();emit filterChanged();});
    connect(culling,&glancelot::CullingController::passChanged,this,[this]{if(d->failedNow())d->tellRecovery();});
    connect(&d->copyMoveService,&glancelot::CopyMoveService::pathsMutated,culling,[culling](const QStringList& from,const QStringList& to,bool moved){if(moved)culling->filesMoved(from,to);});
    culling->installOverlay();
}
ViewerController::~ViewerController()=default; // ~Private flushes the pending window position
int ViewerController::windowSlot() const{return d->slot;}
void ViewerController::setWindowSlot(int slot){
    if(slot<0||slot==d->slot)return;
    ++d->recoveryEpoch;
    if(d->recoverySession)d->retireRecovery();else d->writePosition();
    if(d->recoverySession&&d->recoverySession->snapshot().busy) {
        d->recoveryRetiring=true;d->pendingRecoveryClaim.reset();d->recoveryClaim={};
        d->slot=slot;d->positionDirty=false;d->positionTimer.stop();d->recoveryPoll.start();
        if(slot>0)d->replayPosition();
        emit stateChanged();return;
    }
    d->recoverySession.reset();d->recoveryClaim={};d->recoveryPoll.stop();
    d->recoveryRetiring=false;d->pendingRecoveryClaim.reset();
    d->recoveryResumeReady=false;d->recoveryFinalized=false;d->checkpointSequence=0;
    d->positionTimer.stop(); d->positionDirty=false;
    d->slot=slot;
    if(slot>0)d->replayPosition();
    emit stateChanged();
}
void ViewerController::setWindowClaim(const glancelot::WindowClaim& identity){
    const auto claim=glancelot::detail::WindowClaimAccess::get(identity);
    if(!claim||!claim->active.load()){d->pendingRecoveryClaim.reset();setWindowSlot(0);return;}
    if(!d->recoveryRetiring&&glancelot::detail::WindowClaimAccess::get(d->recoveryClaim)==claim)return;
    ++d->recoveryEpoch;
    if(d->recoverySession)d->retireRecovery();else d->writePosition();
    d->positionTimer.stop();d->recoveryPoll.stop();
    if(d->recoverySession&&d->recoverySession->snapshot().busy) {
        d->pendingRecoveryClaim=identity;d->recoveryRetiring=true;d->slot=0;d->positionDirty=false;
        d->recoveryPoll.start();emit stateChanged();return;
    }
    d->recoverySession.reset();d->recoveryClaim=identity;d->slot=claim->slot;d->checkpointSequence=0;
    d->recoveryRetiring=false;d->pendingRecoveryClaim.reset();
    d->positionDirty=false;d->recoveryResumeReady=false;d->recoveryFinalized=false;d->restoreRequested=false;
    d->beginFailureReported=false;d->reportedCheckpointFailure=0;
    d->recoverySession=std::make_unique<recovery::Session>(identity);d->recoveryPoll.start();
    if(d->tab!=Private::Tab::Settled||!d->lastDecodedPath.isEmpty())d->replayPosition();
    else if(d->navigationReady&&!d->recoveryUx.moving()&&!d->nav.snapshot().directory.empty()) {
        d->pendingImage.clear();d->pendingFolder=displayPath(d->nav.snapshot().directory);
        d->positionDirty=true;d->positionTimer.start();
    }
    emit stateChanged();
}
void ViewerController::keepDecoderReady(const QString& lockFile){d->decoderAhead.enable(lockFile);}
void ViewerController::setSafeMode(bool enabled){if(d->safeMode==enabled)return;d->safeMode=enabled;emit stateChanged();}
void ViewerController::flushWindowPosition(){d->writePosition();}
QObject* ViewerController::workspaceRestore() const{return &d->restoreOffer;} // B9 (F057)
void ViewerController::restoreWindow(){
    if(d->safeMode||d->explicitPositionIntent||d->slot<=0||!d->path.isEmpty()||d->restoreRequested)return;
    QString folder,image;
    QList<Private::TabRecord> tabs;int activeTab=0; // F015: validated by recovery::readTabs on every path
    if(d->recoverySession) {
        if(!d->recoveryResumeReady){d->restorePending=true;d->recoveryPoll.start();return;}
        folder=d->recoveryResume.folder;image=d->recoveryResume.image;
        tabs=d->recoveryResume.tabs;activeTab=d->recoveryResume.activeTab;
    }else {   // legacy no-claim read: the same validation as a claimed begin
        QJsonObject settings;if(!readSettings(settings).ok())return;
        const auto entry=settings.value("windows").toObject().value(QString::number(d->slot)).toObject();
        recovery::ResumeState legacy;legacy.folder=entry.value("folder").toString();legacy.image=entry.value("image").toString();
        recovery::readTabs(entry,legacy);
        folder=legacy.folder;image=legacy.image;tabs=legacy.tabs;activeTab=legacy.activeTab;
    }
    d->restorePending=false;
    if(folder.isEmpty()&&image.isEmpty())return;
    if(tabs.size()>=2) {   // F015: a saved tab set returns with its active tab; only that tab navigates now
        d->tabList=tabs;d->activeTabIndex=activeTab;
        emit tabsChanged();
    }
    d->settleOn({folder,image}); // until the restore lands, the active tab is the saved location
    d->restoreRequested=true;
    const auto token=d->generation,navigation=d->navigationGeneration,epoch=d->recoveryEpoch;
    const QPointer<ViewerController> alive(this);
    d->status=QCoreApplication::translate("Status","Restoring your last folder…");emit stateChanged();
    if(!alive||d->safeMode||d->explicitPositionIntent||epoch!=d->recoveryEpoch||token!=d->generation||navigation!=d->navigationGeneration)return;
    d->recoveryUx.begin(Private::Move::Kind::LastFolder,folder.isEmpty()?QFileInfo(image).absolutePath():folder,image);
    d->submitNavigation({d->generation,++d->navigationGeneration,false,[image=nativePath(image),folder=nativePath(folder),folderText=folder,cancellation=d->navigationStop.get_token()]() mutable {
        namespace fs=std::filesystem;
        std::optional<fs::path> destination;QString message;std::error_code ec;
        glancelot::drive_look::before(folderText);
        bool denied=false;
        if(image.empty()&&!folder.empty()) {
            Navigator target;target.setCancellation(cancellation);
            if(target.openDirectory(folder,ec)) {
                const auto current=target.snapshot().current;const QString message=Private::noPhotos(target);
                return Private::NavigationResult{std::move(target),current.empty()?std::nullopt:std::optional(current),message,true,false};
            }
        }
        // The saved image is only trusted inside a listable, link-free folder, like every other open.
        if(!image.empty()&&isSupportedImage(image)&&fs::is_regular_file(glancelot::detail::systemPath(image),ec)&&childFolders(image.parent_path(),cancellation).accessible) destination=image;
        else if(folder.empty()||!fs::is_directory(glancelot::detail::systemPath(folder),ec)) message="Your last folder for this window is unavailable: "+glancelot::detail::displayName(folderText)+". Open a photo to continue; the saved location is kept.";
        else if(!childFolders(folder,cancellation).accessible) {message="Your last folder for this window cannot be read (no access, or it is a link): "+glancelot::detail::displayName(folderText)+". The saved location is kept.";denied=true;}
        else {
            const auto files=imageFiles(folder,cancellation);
            if(!files.empty()) destination=files.front();
            else {
                message="Your last folder for this window has no supported images: "+glancelot::detail::displayName(folderText)+". The saved location is kept.";
                Navigator visited;visited.setCancellation(cancellation); // E4: the view names the folder
                if(visited.openDirectory(folder,ec))return Private::NavigationResult{std::move(visited),std::nullopt,message};
            }
        }
        // E4: a folder that can't be reached is shown like that of a tab, which can be retried and keeps its place.
        const bool unreached=!destination&&!folder.empty();
        Private::NavigationResult result{Navigator{},destination,message,unreached,unreached,false,destination&&*destination!=image};
        result.folderDenied=denied;
        return result;
    },""});
    d->recoveryUx.lists(d->navigationGeneration);d->tellRecovery();
}
QImage ViewerController::image() const{return d->image;}
// F040: the reference window and the MONITOR-OUTPUT pinned output are distinct pins held by the display manager under
// one retained-image budget. Pinning hands over the frame the canvas already shows (no decode) and never changes the
// selection or the output.
QImage ViewerController::referenceImage() const{return d->displayManager.referenceImage();}
glancelot::PhotoImage ViewerController::photo() const{return d->photo();}
glancelot::PhotoImage ViewerController::referencePhoto() const{return d->displayManager.referencePhoto();}
QString ViewerController::referenceName() const{const auto path=d->displayManager.referencePath();return path.isEmpty()?QString{}:QFileInfo(path).fileName();}
bool ViewerController::pinReference(){
    if(!d->imageReady||d->image.isNull())return false;
    auto& dm=d->displayManager;
    const bool replacing=!dm.referencePath().isEmpty();
    if(dm.setReferenceImage(d->path,d->photo(),d->generation))return true;
    // Refused by the retained-image budget. Say what did not happen and name what actually holds the memory; a held
    // output frame is off screen, so it is named rather than blaming the photos on screen. Main.qml shows this status.
    const auto say=[](const char* text){return QCoreApplication::translate("Status",text);};
    QString next;
    if(dm.isPresentationActive()&&dm.presentationModeString()==QLatin1String("comparison"))
        next=say("Close the comparison on the output to make room.");
    else if(dm.isPresentationActive()&&!dm.isPinned()&&dm.currentPath()!=d->path)
        next=say("Turn on Follow controller selection to release the output's held photo.");
    else if(!dm.pinnedPath().isEmpty())
        next=say("Unpin the output photo to make room.");
    else
        next=say("This photo is too large for the image memory budget.");
    d->status=(replacing?say("Not enough image memory to replace the reference photo. The open reference stays.")
                     :say("Not enough image memory to open the reference window."))+u' '+next;
    emit stateChanged();
    return false;
}
void ViewerController::clearReference(){d->displayManager.clearReferenceImage();}
QString ViewerController::filePath() const{return d->path;}
QString ViewerController::fileName() const{return QFileInfo(d->path).fileName();}
QString ViewerController::directory() const{return d->path.isEmpty()?displayPath(d->nav.snapshot().directory):QFileInfo(d->path).absolutePath();}
QString ViewerController::directoryError() const{return d->directoryError;}
bool ViewerController::directoryPending() const{return d->recoveryUx.moving();}
void ViewerController::copyDirectory() const{QGuiApplication::clipboard()->setText(directory());}
QVariant ViewerController::seenFiles(const QVariant& others) const {
    const auto seen=d->showsCurrentPath()?d->shownSeen:glancelot::SeenFile{};
    const auto other=glancelot::SeenFiles::from(others);
    const auto compared=d->compare.seen(); // C3: these are what the person looks at
    if(compared.isEmpty()&&!seen.known&&!others.isValid()&&!d->folderLook)return {};
    return QVariant::fromValue(glancelot::SeenFiles([shown=fs_watch::key(d->path),seen,compared,other,folder=d->folderLook](const QString& path) {
        const auto name=fs_watch::key(path);
        if(const auto pane=compared.constFind(name);pane!=compared.cend())return *pane;
        if(seen.known&&name==shown)return seen;
        if(const auto found=other.find(path);found.known)return found;
        if(!folder)return glancelot::SeenFile{};
        const auto entry=folder->entries.constFind(name);
        // As in the grid, two names can share a key, and only the one that is recorded is known.
        return entry==folder->entries.cend()||QDir::cleanPath(entry->path)!=QDir::cleanPath(path)?glancelot::SeenFile{}:fs_watch::seenFile(entry->revision);
    }));
}
bool ViewerController::copyFilePath(const QStringList& paths) {
    QStringList resolved;
    for (const QString& p : paths) {
        if (!p.trimmed().isEmpty()) {
            const QUrl url(p);
            resolved.append(url.isLocalFile() ? url.toLocalFile() : p);
        }
    }
    if (resolved.isEmpty()) {
        if (!d->path.isEmpty()) resolved.append(d->path);
        else if (!directory().isEmpty()) resolved.append(directory());
    }
    if (resolved.isEmpty()) {
        d->status = QStringLiteral("Nothing selected to copy path.");
        emit stateChanged();
        return false;
    }
    QStringList nativePaths;
    nativePaths.reserve(resolved.size());
    for (const QString& p : resolved) {
        nativePaths.append(QDir::toNativeSeparators(p));
    }
#ifdef Q_OS_WIN
    const QString newline = QStringLiteral("\r\n");
#else
    const QString newline = QStringLiteral("\n");
#endif
    const QString joinedText = nativePaths.join(newline);
    if (auto* clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(joinedText);
    }
    const int count = nativePaths.size();
    d->status = count == 1 ? QCoreApplication::translate("Status","Copied path to clipboard.") : QCoreApplication::translate("Status","Copied %1 paths to clipboard.").arg(count);
    emit stateChanged();
    return true;
}

bool ViewerController::copyFileUrls(const QStringList& paths) {
    QStringList resolved;
    for (const QString& p : paths) {
        if (!p.trimmed().isEmpty()) {
            const QUrl url(p);
            resolved.append(url.isLocalFile() ? url.toLocalFile() : p);
        }
    }
    if (resolved.isEmpty()) {
        if (!d->path.isEmpty()) resolved.append(d->path);
        else if (!directory().isEmpty()) resolved.append(directory());
    }
    if (resolved.isEmpty()) {
        d->status = QStringLiteral("Nothing selected to copy file.");
        emit stateChanged();
        return false;
    }
    if (std::ranges::any_of(resolved, [](const QString& p) { return name_guard::ambiguous({p}); })) { // a paste would take the neighbour
        d->status = name_guard::text();
        emit stateChanged();
        return false;
    }
    if (!glancelot::FileClipboard::copyFiles(resolved)) {
        d->status = QCoreApplication::translate("Status", "Nothing was copied, because another program is using the clipboard. Try again.");
        emit stateChanged();
        return false;
    }
    const int count = int(resolved.size());
    d->status = count == 1 ? QCoreApplication::translate("Status","Copied file to clipboard.") : QCoreApplication::translate("Status","Copied %1 files to clipboard.").arg(count);
    emit stateChanged();
    return true;
}

bool ViewerController::copyImageBitmap() {
    if (d->image.isNull()) {
        d->status = QStringLiteral("No image open to copy.");
        emit stateChanged();
        return false;
    }
    if (d->shownBucket > 0 && !d->refinementPending) d->retryDetail(); // the new attempt may be over when this returns
    if (d->shownBucket > 0 && !d->refinementPending) { // scaled, and there is no more to come
        d->status = QCoreApplication::translate("Status", "Nothing was copied: %1").arg(d->detailRefused ? Private::noMemoryForFull() : Private::wholeAllowed(d->shownSource) ? Private::noFull() : Private::tooLargeForFull());
        emit stateChanged();
        return false;
    }
    if (d->refinementPending) { // never a scaled picture: copy when the full detail is there
        d->copyRequest = Private::CopyRequest::Waiting;
        d->status = QCoreApplication::translate("Status", "Copying as soon as the photo is in full detail…");
        emit stateChanged();
        return true;
    }
    if (auto* clipboard = QGuiApplication::clipboard()) {
        for (int retry = 0; retry < 6; ++retry) {
            clipboard->setImage(d->image);
            if (!clipboard->image().isNull()) break;
            QThread::msleep(40);
        }
    }
    d->status = QStringLiteral("Copied image bitmap to clipboard.");
    emit stateChanged();
    return true;
}
bool ViewerController::revealInFileManager(const QString& path) {
    const auto request = ++d->revealRequest; // a refused one counts too: its message is the newest
    QString target = path;
    if (target.isEmpty()) {
        target = !d->path.isEmpty() ? d->path : directory();
    } else {
        const QUrl url(target);
        if (url.isLocalFile()) target = url.toLocalFile();
    }
    if (target.isEmpty()) {
        d->status = QCoreApplication::translate("Status","No photo or folder is open to reveal.");
        emit stateChanged();
        return false;
    }
    if (name_guard::ambiguous({target})) {
        d->status = name_guard::text();
        emit stateChanged();
        return false;
    }
    // The answer can take as long as the drive does. It is no news any more once another photo, folder or request is there.
    glancelot::PlatformIntegration::revealInFileManager(target).then(this, [this, request, photo = d->path, folder = directory()](bool opened) {
        if (opened || request != d->revealRequest || photo != d->path || folder != directory()) return;
        d->status = QCoreApplication::translate("Status","Could not open file manager.");
        emit stateChanged();
    });
    return true;
}
bool ViewerController::openTerminal(const QString& directory) {
    QString targetDir = directory;
    if (targetDir.isEmpty()) {
        targetDir = this->directory();
        if (targetDir.isEmpty() && !d->path.isEmpty()) {
            targetDir = QFileInfo(d->path).absolutePath();
        }
    } else {
        const QUrl url(targetDir);
        if (url.isLocalFile()) targetDir = url.toLocalFile();
    }
    if (targetDir.isEmpty()) {
        d->status = QCoreApplication::translate("Status","No folder is open to open a terminal.");
        emit stateChanged();
        return false;
    }
    const bool ok = glancelot::PlatformIntegration::openTerminal(targetDir);
    if (!ok) {
        d->status = name_guard::ambiguous({targetDir}) ? name_guard::text() : QCoreApplication::translate("Status","Could not open terminal.");
        emit stateChanged();
        return false;
    }
    return true;
}
QString ViewerController::status() const{return !d->safeMode?d->status:d->status.isEmpty()?QStringLiteral("Safe mode"):QStringLiteral("Safe mode · ")+d->status;}
bool ViewerController::loading() const{return d->loading;}
bool ViewerController::imageReady() const{return d->imageReady;}
bool ViewerController::navigating() const{return d->recoveryUx.moving()||d->navigationBusy||d->navigationSettling||d->pendingNavigation.has_value()||!d->navigationIntents.empty();}
bool ViewerController::isCurrentImage(const QString& path) const { return d->imageReady&&isOpenPhoto(path); }
bool ViewerController::isOpenPhoto(const QString& path) const {
    auto key=[](const QString& value){
        auto clean=QDir::cleanPath(QDir::fromNativeSeparators(value));
#ifdef Q_OS_WIN
        clean=clean.toCaseFolded();
#endif
        return clean;
    };
    return !d->path.isEmpty()&&key(path)==key(d->path);
}
int ViewerController::currentIndex() const{return d->nav.snapshot().row+1;}
int ViewerController::fileCount() const{return int(d->nav.snapshot().files.size());}
int ViewerController::imageWidth() const{return d->image.isNull()||d->shownSource.isEmpty()?d->image.width():d->shownSource.width();}
int ViewerController::imageHeight() const{return d->image.isNull()||d->shownSource.isEmpty()?d->image.height():d->shownSource.height();}
QString ViewerController::imageTier() const{return d->image.isNull()?QString{}:QString::fromLatin1(glancelot::decodeTierName(d->shownTier).data());}
bool ViewerController::imageFinal() const{return !d->refinementPending;}
QVariantMap ViewerController::imageColour() const{return d->image.isNull()?QVariantMap{}:d->shownColour;}
// ---- F015 tabs (shape A)
QVariantList ViewerController::tabs() const {
    QVariantList rows;
    if(d->tabList.size()<2) {
        // One tab has no strip, so the list is empty - except while that tab's folder is unavailable: the one row (the
        // tab's stored location) lets the view name the folder and offer Retry instead of the welcome screen.
        if(d->tab==Private::Tab::Unavailable) {
            const auto record=d->activeLocation();
            QString title=QFileInfo(record.folder).fileName();
            if(title.isEmpty())title=record.folder;
            rows.append(QVariantMap{{"title",title},{"folder",record.folder},{"image",record.image},{"active",true},{"unavailable",true}});
        }
        return rows;
    }
    for(int i=0;i<d->tabList.size();++i){
        const auto record=i==d->activeTabIndex?d->activeLocation():d->tabList[i];
        QString title=QFileInfo(record.folder).fileName();
        if(title.isEmpty())title=record.folder;
        rows.append(QVariantMap{{"title",title},{"folder",record.folder},{"image",record.image},{"active",i==d->activeTabIndex},
                             {"unavailable",i==d->activeTabIndex&&d->tab==Private::Tab::Unavailable}}); // round 3: its folder is unavailable
    }
    return rows;
}
int ViewerController::activeTab() const{return d->tabList.size()<2?0:d->activeTabIndex;}
bool ViewerController::newTab() {
    if(d->tabList.size()>=recovery::MaxTabs)return false;
    d->compare.end();
    const auto here=d->activeLocation();
    if(d->tabList.isEmpty())d->tabList.append(here);
    else d->tabList[d->activeTabIndex]=here;
    d->tabList.insert(d->activeTabIndex+1,here); // a copy of where you are, next to it
    ++d->activeTabIndex;
    d->positionDirty=d->slot>0;if(d->positionDirty)d->positionTimer.start();
    emit tabsChanged();return true;
}
bool ViewerController::activateTab(int index) {
    if(d->tabList.size()<2||index<0||index>=d->tabList.size()||index==d->activeTabIndex)return false;
    d->tabList[d->activeTabIndex]=d->activeLocation();
    d->activeTabIndex=index;
    d->compare.end();
    const auto target=d->tabList[index];
    // Until the target is noted, a checkpoint saves its stored location as the slot's position: every tab keeps its own.
    d->settleOn(target);
    d->positionDirty=d->slot>0;if(d->positionDirty)d->positionTimer.start();
    emit tabsChanged();
    d->goToTarget();
    return true;
}
bool ViewerController::closeTab(int index) {
    if(d->tabList.size()<2||index<0||index>=d->tabList.size())return false;
    d->tabList[d->activeTabIndex]=d->activeLocation();
    const bool closingActive=index==d->activeTabIndex;
    d->tabList.removeAt(index);
    if(index<d->activeTabIndex)--d->activeTabIndex;
    else if(closingActive)d->activeTabIndex=qMin(index,int(d->tabList.size())-1);
    const auto target=d->tabList[d->activeTabIndex];
    if(d->tabList.size()<2){d->tabList.clear();d->activeTabIndex=0;}
    if(closingActive){d->compare.end();d->settleOn(target);} // the closed tab's location is never saved again
    d->positionDirty=d->slot>0;if(d->positionDirty)d->positionTimer.start();
    emit tabsChanged();
    if(closingActive)d->goToTarget();
    return true;
}QVariantList ViewerController::commands() const{
    if(!d->language.changed&&!d->commandRows.isEmpty()&&d->commandRowsFor==d->bindings){
        d->commandRowsFor=d->bindings; // the same object again, which the next read compares at once
        return d->commandRows;
    }
    if(auto* app=QCoreApplication::instance())app->installEventFilter(&d->language);
    d->language.changed=false;
    QVariantList rows;
    for(const auto& cmd:registry){
        const QString id=QString::fromStdString(cmd.id),binding=d->bindings.value(id).toString();
        // `steps` are the portable key texts of the binding, one per press, so the UI can resolve chords itself.
        QStringList steps;
        const auto parsed=QKeySequence::fromString(binding,QKeySequence::PortableText);
        for(int i=0;i<parsed.count();++i)steps.append(QKeySequence(parsed[i]).toString(QKeySequence::PortableText));
        rows.append(QVariantMap{{"id",id},{"label",QCoreApplication::translate("Commands",cmd.label.c_str())},{"binding",binding},
            {"scope",QString::fromStdString(cmd.scope)},{"hold",cmd.hold},{"repeat",cmd.repeat},{"steps",steps}});
    }
    d->commandRowsFor=d->bindings;
    d->commandRows=rows;
    return rows;
}
QString ViewerController::boundaryMode() const{return d->boundary;}
QString ViewerController::wheelMode() const{return d->wheel;}
QVariantMap ViewerController::wheelModifiers() const{
    QVariantMap map{{"none",d->wheel},{"ctrl",d->wheelModifiers.value("ctrl").toString()},{"shift",d->wheelModifiers.value("shift").toString()}};
    const auto alt=d->wheelModifiers.value("alt").toString();
    map.insert("alt",validWheelAction(alt)?alt:d->wheel); // unset: Alt keeps behaving like the plain wheel
    return map;
}
bool ViewerController::setWheelModifier(const QString& modifier,const QString& action){
    if(!validWheelAction(action))return false;
    if(modifier=="none"){ // the plain wheel keeps its three-value setting
        if(action=="pan-horizontal")return false;
        setWheelMode(action);return true;
    }
    if(modifier!="ctrl"&&modifier!="shift"&&modifier!="alt")return false;
    d->wheelModifiers[modifier]=action;
    // Only this modifier is merged into the stored object, so another window's other modifiers and unknown keys survive.
    const QPointer<ViewerController> alive(this);
    const bool saved=settings_detail::saveWithRetry(this,"wheelModifiers/"+modifier,[modifier,action](QJsonObject& object){
        auto stored=object.value("wheelModifiers").toObject();
        stored[modifier]=action;object["wheelModifiers"]=stored;
    },[this,modifier,action](SettingsStatus result){
        if(!result.ok()&&d->wheelModifiers.value(modifier)==QJsonValue(action)) {
            d->status=QCoreApplication::translate("Status","Wheel behavior changed for this session; settings could not be saved.");
            emit stateChanged();
        }
    });
    if(!alive)return true;
    if(!saved)d->status=QCoreApplication::translate("Status","Wheel behavior changed for this session; settings could not be saved.");
    emit stateChanged();return true;
}
QString ViewerController::keyStep(int key,int modifiers) const{
    return glancelot::keys::stepFor(key,Qt::KeyboardModifiers(modifiers));
}
QString ViewerController::bindingProblem(const QString& id,const QString& sequence) const{
    if(!d->bindings.contains(id)||sequence.trimmed().isEmpty())return {};
    const auto parsed=QKeySequence::fromString(sequence,QKeySequence::PortableText);
    if(parsed.isEmpty())return QStringLiteral("That is not a key combination.");
    if(parsed.count()>2)return QStringLiteral("A shortcut is at most two key presses.");
    for(int i=0;i<parsed.count();++i)if(parsed[i]==QKeyCombination(Qt::NoModifier,Qt::Key_Escape))return QStringLiteral("Escape is reserved for closing views and cancelling a pending shortcut.");
    if(const auto* command=findCommand(id);command&&command->hold&&parsed.count()>1)return QStringLiteral("A hold shortcut is one key: it is released to restore the view.");
    const auto other=bindingConflict(id,sequence);
    if(!other.isEmpty()){
        const auto* command=findCommand(other);
        const QString label=command?QString::fromStdString(command->label):other;
        return QCoreApplication::translate("Status","Already used by “%1”. Clear that shortcut first, or choose another key.").arg(label);
    }
    return {};
}QString ViewerController::bindingConflict(const QString& id,const QString& sequence) const{
    if(!d->bindings.contains(id))return {};
    const auto parsed=QKeySequence::fromString(sequence,QKeySequence::PortableText);
    if(parsed.isEmpty())return {};
    for(auto it=d->bindings.begin();it!=d->bindings.end();++it)
        if(it.key()!=id&&bindingsCollide(id,parsed,it.key(),QKeySequence::fromString(it.value().toString(),QKeySequence::PortableText)))return it.key();
    return {};
}
void ViewerController::open(const QString& value){
    trace("open:begin");
    // Consume the caller's intent once: decode may wait for registration, while
    // a nested explicit open must not inherit the navigation-only cache policy.
    const bool fromNavigation=std::exchange(d->navigationOpen,false),reload=std::exchange(d->reloadOpen,false);
    if(!std::exchange(d->keepReason,false))d->offerReason.clear();
    auto wish=std::exchange(d->nextWish,std::nullopt).value_or(fromNavigation||d->automaticMoves>0?Private::Wish::None:Private::Wish::Now);
    if(!fromNavigation){d->explicitPositionIntent=true;d->restorePending=false;d->noteUserMove(Private::Move::Kind::Photo);}
    d->directoryError.clear();
    const QUrl url(value);const QString path=name_guard::absolutePath(url.isLocalFile()?url.toLocalFile():value);
    if(!fromNavigation) {
        d->navigationIntents.clear();
        const QString oldDir = directory();
        const QString newDir = QFileInfo(path).absolutePath();
        if (!oldDir.isEmpty() && !newDir.isEmpty() && fs_watch::key(oldDir) != fs_watch::key(newDir)) { // E4: QDir would ask the drive
            emit viewCommand(QStringLiteral("explicit-navigation")); // R4-N3, see the slideshow block in Main.qml
            if (!d->filter.isPersistent() && d->filter.isActive()) {
                d->filter.clear();
                emit filterChanged();
            }
        }
    }
    d->removedPaths.clear();
    if(wish==Private::Wish::None&&path==d->path&&d->loading)wish=d->wish; // loaded again while somebody waits for it
    const bool copyWaits=path==d->path&&d->copyRequest==Private::CopyRequest::Waiting;
    d->reloading=reload;d->reloadTold=false;d->shortOfMemory.clear();d->retryRequested=d->photoRetried=false;d->reloadSettle.stop();
    d->observedFile.reset();d->observedGone=false;
    if(d->reloading)d->shownPath=path; // a renamed photo keeps its picture
    ++d->generation; d->cancel(); ++d->openSerial; // F015: a tab switch settles only on an image opened after it began
    if(copyWaits)d->copyRequest=Private::CopyRequest::Waiting; // the photo that is loaded again is still the one to copy
    d->cacheReuseAllowed=fromNavigation;
    d->wish=wish;
    d->path=path;d->loading=true;d->imageReady=false;d->status=QCoreApplication::translate("Status","Opening %1…").arg(glancelot::detail::displayName(QFileInfo(path).fileName()));
    d->observe(true);d->pendingObservation.reset();
    d->decodeAwaitingBaseline=true;d->decodeStartedWithoutBaseline=false;d->decodeStart.start();
    emit stateChanged();
    if(!fromNavigation&&d->automaticMoves==0)emit photoOpened(path,false); // navigation and the tab code send their own
    if(!fromNavigation||!d->standsAt(path))d->scan(path,d->generation);
}
void ViewerController::preview(const QString& file,bool wanted){
    if(d->offered==d->generation&&!d->recoveryUx.moving()&&isOpenPhoto(file)){if(wanted)d->wantContent();return;}
    d->nextWish=wanted?Private::Wish::Stay:Private::Wish::None;
    open(file);
}
void ViewerController::next(){d->step(1,false);}void ViewerController::previous(){d->step(-1,false);}
void ViewerController::nextFolder(){d->step(1,true);}void ViewerController::previousFolder(){d->step(-1,true);}
void ViewerController::trigger(const QString& id){
    if(id=="next")next();else if(id=="previous")previous();else if(id=="next-folder")nextFolder();else if(id=="previous-folder")previousFolder();
    else if(id=="refresh"){if(d->tab==Private::Tab::Unavailable)d->retryTarget();else if(d->failedNow())d->retryFailed();else{d->retryRequested=true;d->observe();d->monitor->refresh();}} // F015: F5 retries an unavailable tab
    else if(id=="download-photo")d->wantContent();else if(id=="stop-download")d->stopFetch(); // from Main.qml; neither has a key of its own
    else if(id=="filmstrip")setFilmstripVisible(!d->filmstrip);
    else if(id=="sort"){const char* cycle[]={"name","modified","size","shuffle"};int at=0;for(int i=0;i<4;++i)if(sortKey()==cycle[i])at=i;setSortKey(cycle[(at+1)%4]);}
    else if(id=="sort-reverse")setSortDescending(!d->sortSpec.descending);
    else if(id=="tree")setTreeVisible(!d->tree);
    else if(id=="tab-new")newTab();else if(id=="tab-close")closeTab(d->tabList.size()<2?-1:d->activeTabIndex);
    else if(id=="tab-next"){if(d->tabList.size()>1)activateTab((d->activeTabIndex+1)%d->tabList.size());}
    else if(id=="tab-previous"){if(d->tabList.size()>1)activateTab((d->activeTabIndex+d->tabList.size()-1)%d->tabList.size());}
    else if(id=="clear-filter")clearFilter();
    else if(id=="toggle-filter-persistence")toggleFilterPersistence();
    // Storage profiles are I/O scheduler state with nothing for the view to do, so they are not re-broadcast.
    else if(id=="storage-profile-auto")setStorageProfile("auto");
    else if(id=="storage-profile-ssd")setStorageProfile("ssd");
    else if(id=="storage-profile-hdd")setStorageProfile("hdd");
    else if(id=="storage-profile-network")setStorageProfile("network");
    // Executed here only; the emit lets the view end the loupe as before any command (Main.qml has no branch for these).
    else if(id=="toggle-metadata") { toggleMetadata(); emit viewCommand(id); }
    else if(id=="animation-toggle-play-pause") { d->animationController.togglePlayPause(); emit viewCommand(id); }
    else if(id=="animation-next-frame") { d->animationController.nextFrame(); emit viewCommand(id); }
    else if(id=="animation-previous-frame") { d->animationController.previousFrame(); emit viewCommand(id); }
    else if(id=="animation-speed-up") { d->animationController.setSpeed(d->animationController.speed() * 1.5); emit viewCommand(id); }
    else if(id=="animation-speed-down") { d->animationController.setSpeed(d->animationController.speed() / 1.5); emit viewCommand(id); }
    else if(id=="animation-toggle-loop") { d->animationController.setLoop(!d->animationController.isLoop()); emit viewCommand(id); }
    else if(id=="quit"){if(receivers(SIGNAL(viewCommand(QString)))==0)QCoreApplication::quit();else emit viewCommand(id);} // C2A: the window closes as by its button, and may wait
    else if(id=="copy-path") {
        if(receivers(SIGNAL(viewCommand(QString))) == 0) copyFilePath();
        emit viewCommand(id);
    }
    else if(id=="copy-file") {
        if(receivers(SIGNAL(viewCommand(QString))) == 0) copyFileUrls();
        emit viewCommand(id);
    }
    else if(id=="copy-image") {
        if(receivers(SIGNAL(viewCommand(QString))) == 0) copyImageBitmap();
        emit viewCommand(id);
    }
    else if(id=="presentation-toggle") { togglePresentation(); emit viewCommand(id); }
    else if(id=="presentation-mirror") { d->displayManager.setPresentationMode("mirror"); emit viewCommand(id); }
    else if(id=="presentation-pin") { pinPresentationImage(); emit viewCommand(id); }
    else if(id=="presentation-compare") { d->displayManager.compareWithPinnedOrPrevious(); emit viewCommand(id); }
    else if(id=="presentation-fit") { cyclePresentationFit(); emit viewCommand(id); }
    else if(id.startsWith("presentation-view-")) { d->displayManager.outputViewportCommand(id.mid(18)); emit viewCommand(id); }
    else if(id=="presentation-close") { closePresentation(); emit viewCommand(id); }
    else if(d->bindings.contains(id))emit viewCommand(id);
}
QString ViewerController::bindingFor(const QString& id) const{return d->bindings.value(id).toString();}
bool ViewerController::setBinding(const QString& id,const QString& sequence){
    if(!d->bindings.contains(id))return false;
    const auto parsed=QKeySequence::fromString(sequence,QKeySequence::PortableText);
    const QString normalized=parsed.toString(QKeySequence::PortableText);
    if((!sequence.trimmed().isEmpty()&&normalized.isEmpty())||!usableShortcut(parsed)){d->status=QCoreApplication::translate("Status","That shortcut is invalid or uses Escape, which is reserved for closing views and dialogs.");emit stateChanged();return false;}
    if(const auto* command=findCommand(id);command&&command->hold&&parsed.count()>1){d->status=QCoreApplication::translate("Status","A hold shortcut is a single key: it is released to restore the view.");emit stateChanged();return false;}
    if(const auto other=bindingConflict(id,normalized);!other.isEmpty()){d->status=QCoreApplication::translate("Status","Shortcut conflicts with %1 (including chord prefixes). Clear it first.").arg(other);emit stateChanged();return false;}
    struct BindingSave {QJsonObject merged;QJsonValue rollback;QString conflict;std::optional<SettingsStatus> result;bool deferred{};};
    const auto pending=std::make_shared<BindingSave>();const auto before=d->bindings;
    pending->rollback=d->confirmedBindings.value(id);
    pending->merged=before;pending->merged[id]=normalized;
    settings_detail::saveWithRetry(this,"bindings/"+id,[pending,id,normalized,parsed](QJsonObject& object) {
        auto& merged=pending->merged;auto& conflict=pending->conflict;conflict.clear();
        auto stored=glancelot::bindings::migratedBindings(object.value("bindings").toObject());
        const auto persisted=glancelot::resolveCommandBindings(stored);
        if(persisted.valid)pending->rollback=persisted.effective.value(id);
        // Validate the effective map while holding the writer lock: another window may have
        // assigned this shortcut since our settings were loaded.
        for(auto it=stored.begin();it!=stored.end();++it)
            if(it.key()!=id&&merged.contains(it.key())&&it.value().isString())merged[it.key()]=persisted.valid?persisted.effective.value(it.key()):QJsonValue(it.value());
        for(auto it=merged.begin();it!=merged.end();++it)
            if(it.key()!=id&&bindingsCollide(id,parsed,it.key(),QKeySequence::fromString(it.value().toString(),QKeySequence::PortableText))){conflict=it.key();return;}
        if(!usableBindings(merged)){conflict="invalid saved shortcut map; reset default shortcuts";return;}
        stored[id]=normalized;object["bindings"]=stored;
    },[this,pending,before,id,normalized](SettingsStatus result){
        pending->result=result;
        if(!pending->conflict.isEmpty())d->confirmedBindings[id]=pending->rollback;
        else if(result.ok())d->confirmedBindings[id]=normalized;
        if(!pending->deferred||d->bindings.value(id)!=QJsonValue(normalized))return;
        if(!pending->conflict.isEmpty()) {
            d->bindings[id]=pending->rollback;
            d->status="Shortcut already assigned to "+pending->conflict+" in another window. Clear it first.";
        }
        else if(result.ok()) {
            // Bring in foreign changes only where no newer local edit exists.
            for(auto it=pending->merged.begin();it!=pending->merged.end();++it)
                if(it.key()!=id&&d->bindings.value(it.key())==before.value(it.key()))d->bindings[it.key()]=it.value();
            d->status="Shortcut saved.";
        }else d->status="Shortcut changed for this session; settings could not be saved.";
        const QPointer<ViewerController> alive(this);
        emit bindingsChanged();if(alive)emit stateChanged();
    });
    if(!pending->conflict.isEmpty()){d->status=QCoreApplication::translate("Status","Shortcut already assigned to %1 in another window. Clear it first.").arg(pending->conflict);emit stateChanged();return false;}
    if(pending->result&&pending->result->ok())d->bindings=pending->merged;
    d->bindings[id]=normalized;
    d->status=!pending->result?"Saving shortcut…":pending->result->ok()?"Shortcut saved.":"Shortcut changed for this session; settings could not be saved.";
    pending->deferred=true;
    emit bindingsChanged();emit stateChanged();return true;
}
void ViewerController::resetBindings(){for(const auto& cmd:registry)d->bindings[QString::fromStdString(cmd.id)]=QString::fromStdString(cmd.defaultBinding);const bool saved=d->save({"bindings"});d->status=saved?"Default shortcuts restored.":"Defaults restored for this session; settings could not be saved.";emit bindingsChanged();emit stateChanged();}
bool ViewerController::treeVisible() const{return d->tree;}
bool ViewerController::treePinned() const{return d->treePin;}
void ViewerController::setTreeVisible(bool value){if(d->tree==value)return;d->tree=value;if(!d->save({"tree"}))d->status=QCoreApplication::translate("Status","Folder tree setting changed; settings could not be saved.");emit stateChanged();if(value)emit treeShown();}
void ViewerController::setTreePinned(bool value){if(d->treePin==value)return;d->treePin=value;if(!d->save({"treePinned"}))d->status=QCoreApplication::translate("Status","Folder tree pin changed; settings could not be saved.");emit stateChanged();}
bool ViewerController::hiddenItemsShown() const{return d->hiddenItems;}
void ViewerController::setHiddenItemsShown(bool value){if(d->hiddenItems==value)return;d->listHiddenItems(value);if(!d->save({"hiddenItems"}))d->status=QCoreApplication::translate("Status","Hidden items setting changed; settings could not be saved.");emit stateChanged();}
void ViewerController::cancelDirectoryNavigation() {
    d->explicitPositionIntent=true;d->restorePending=false;
    if(!d->recoveryUx.end(Private::End::Cancelled)){d->directoryError.clear();emit stateChanged();}
    if(d->failure.lost)d->followFolder();
}
void ViewerController::navigateDirectory(const QString& value) {
    d->explicitPositionIntent=true;d->restorePending=false;
    // Pure textual normalization: filesystem validation runs only on the navigation worker.
    const QString base=directory().isEmpty()?QDir::currentPath():directory();
    const QString folder=QDir::cleanPath(QDir(base).absoluteFilePath(QDir::fromNativeSeparators(value)));
    const bool move=d->noteUserMove(Private::Move::Kind::Folder,folder);
    emit viewCommand(QStringLiteral("explicit-navigation")); // R4-N3, see the slideshow block in Main.qml
    d->listFolder(folder,move,value.isEmpty());
}
// F002: folders of the typed scope that start with the last typed segment. The listing runs off the UI thread, is
// cancelled by the next request, and its result is dropped when a newer request exists. Text only; nothing is created.
void ViewerController::completePath(const QString& text){
    d->completionStop.request_stop(); d->completionStop=std::stop_source{};
    const quint64 generation=++d->completionGeneration;
    const QString typed=QDir::fromNativeSeparators(text);
    const int cut=typed.lastIndexOf(QLatin1Char('/'));
    if(cut<0||typed.trimmed().isEmpty()){emit pathCompletions(text,{});return;}
    const QString scope=typed.left(cut+1),prefix=typed.mid(cut+1);
    const auto cancel=d->completionStop.get_token();
    auto* watcher=new QFutureWatcher<QStringList>(this);
    connect(watcher,&QFutureWatcher<QStringList>::finished,this,[this,watcher,text,generation]{
        const auto names=watcher->result();watcher->deleteLater();
        if(generation==d->completionGeneration)emit pathCompletions(text,names);
    });
    watcher->setFuture(QtConcurrent::run([scope,prefix,cancel]{
        QStringList names;
        const auto listing=childFolders(nativePath(scope),cancel,5000);
        for(const auto& folder:listing.folders){
            if(cancel.stop_requested())return QStringList{};
            const QString name=displayPath(folder.filename());
            if(name.startsWith(prefix,Qt::CaseInsensitive))names.append(name);
        }
        names.sort(Qt::CaseInsensitive);
        if(names.size()>20)names=names.mid(0,20);
        return names;
    }));
}
void ViewerController::openFolder(const QString& value){
    d->explicitPositionIntent=true;d->restorePending=false;
    d->cancelLookahead();
    const QUrl url(value);const QString folder=name_guard::absolutePath(url.isLocalFile()?url.toLocalFile():value);
    if(value.trimmed().isEmpty()||folder.isEmpty())return;
    const bool move=d->noteUserMove(Private::Move::Kind::Search,folder);const auto number=d->recoveryUx.newest().number;
    d->directoryError.clear();
    emit viewCommand(QStringLiteral("explicit-navigation")); // R4-N3, see the slideshow block in Main.qml
    d->status=Private::openingFolder(folder);emit stateChanged();
    if(number==d->recoveryUx.newest().number)d->searchFolder(folder,move);
}
bool ViewerController::canRaiseRoot() const {
    const auto root=d->nav.snapshot().root; const auto parent=root.parent_path();
    return !root.empty() && !parent.empty() && parent!=root;
}
void ViewerController::raiseRoot(){
    const auto root=d->nav.snapshot().root;const auto parent=root.parent_path();
    if(root.empty()||parent.empty()||parent==root)return;
    Navigator copy=d->nav;
    const auto cancellation=d->navigationStop.get_token();
    copy.setCancellation(cancellation);
    d->submitNavigation({d->generation,++d->navigationGeneration,true,[copy,parent]() mutable {
        copy.setRoot(parent);
        // The tree lists the whole computer, so state the widened traversal root where the user can see it.
        return Private::NavigationResult{std::move(copy),std::nullopt,"Navigation now covers "+displayPath(parent)};
    }});
}
void ViewerController::reconcileRemovedPaths(const QStringList& paths) {
    if(paths.isEmpty())return;
    d->removedPaths=paths;
    if(!d->goneByItself)d->culling.filesMoved(paths,{}); // C2B: what was deleted here. A photo that only went away may come back, with its tag
    d->compare.removed([this](const QString& file){return d->removedCovers(file);},!d->goneByItself);
    // Thumbnails and cached pixels of removed paths are stale; the grid and filmstrip relist (newest generation wins).
    d->cache.clear();d->notifyCacheChanged();
    emit filesInvalidated();
    d->doubtOrder();
    const QString folder=directory();
    const bool folderRemoved=d->removedCovers(folder);
    const bool imageRemoved=d->removedCovers(d->path);
    if(!folderRemoved&&!imageRemoved)return;
    // This window steps exactly once; a pending watcher reload or queued key repeat must not step again.
    d->pendingObservation.reset(); d->navigationIntents.clear();
    d->navigationStop.request_stop(); d->navigationStop=std::stop_source{};
    const auto cancellation=d->navigationStop.get_token();
    Navigator copy=d->nav; copy.setCancellation(cancellation);
    const auto sort=d->sortSpec;
    const bool anchored=imageRemoved&&!folderRemoved&&!d->nav.snapshot().current.empty()
        &&insideRoot(d->path,displayPath(d->nav.snapshot().current))&&insideRoot(displayPath(d->nav.snapshot().current),d->path);
    d->status=QStringLiteral("Updating after the move…");
    emit stateChanged();
    if(anchored) {
        // The removed photo keeps its sort position (deleted-current anchor): land on the next eligible image,
        // else the previous one, else show the folder itself.
        d->submitNavigation({d->generation,++d->navigationGeneration,false,[copy,sort,cancellation]() mutable {
            copy.dropMissingCurrent(); // the count is right at once
            auto destination=copy.stepKnown(1);
            if(!destination)destination=copy.stepKnown(-1);
            if(destination)return Private::NavigationResult{std::move(copy),destination};
            Navigator target; target.setCancellation(cancellation); target.setSort(sort); std::error_code error;
            if(target.openDirectory(copy.snapshot().directory,error))
                return Private::NavigationResult{std::move(target),std::nullopt,"No photos are left in this folder.",true,false};
            return Private::NavigationResult{std::move(copy),std::nullopt,"No photos are left in this folder.",true,true};
        },"No photos are left in this folder.",displayPath(d->nav.snapshot().directory)});
        return;
    }
    // The browsing folder (or an ancestor) is gone, or the image's navigation state is not settled: visit the nearest
    // existing ancestor. Existence is only ever tested here, on the navigation worker.
    const auto start=nativePath(folderRemoved ? folder : QFileInfo(d->path).absolutePath());
    d->submitNavigation({d->generation,++d->navigationGeneration,false,[copy,start,sort,cancellation,folderRemoved]() mutable {
        auto candidate=folderRemoved ? start.parent_path() : start;
        for(int depth=0;depth<256&&!candidate.empty()&&!cancellation.stop_requested();++depth) {
            Navigator target; target.setCancellation(cancellation); target.setSort(sort); std::error_code error;
            if(target.openDirectory(candidate,error)) {
                if(!copy.snapshot().root.empty())target.setRoot(copy.snapshot().root);
                const auto current=target.snapshot().current;const QString message=Private::noPhotos(target);
                return Private::NavigationResult{std::move(target),current.empty()?std::nullopt:std::optional(current),message,true,false};
            }
            const auto parent=candidate.parent_path();
            if(parent==candidate)break;
            candidate=parent;
        }
        return Private::NavigationResult{std::move(copy),std::nullopt,"The folder you were browsing is gone, and no folder above it can be opened.",true,true};
    },"No supported images in this folder."});
}
bool ViewerController::filmstripVisible() const{return d->filmstrip;}
const NavigationSnapshot& ViewerController::snapshot() const{return d->nav.snapshot();}
void ViewerController::setFilmstripVisible(bool value){if(d->filmstrip==value)return;d->filmstrip=value;if(!d->save({"filmstrip"}))d->status=QCoreApplication::translate("Status","Filmstrip setting changed; settings could not be saved.");emit stateChanged();}
QString ViewerController::sortKey() const{return sortKeyName(d->sortSpec.key);}
bool ViewerController::sortDescending() const{return d->sortSpec.descending;}
quint64 ViewerController::sortSeed() const{return d->sortSpec.seed;}
void ViewerController::setSortKey(const QString& key){
    auto next=d->sortSpec;
    if(key=="name")next.key=glancelot::SortKey::Name;
    else if(key=="modified")next.key=glancelot::SortKey::Modified;
    else if(key=="size")next.key=glancelot::SortKey::Size;
    else if(key=="captured")next.key=glancelot::SortKey::Captured;
    else if(key=="dimensions")next.key=glancelot::SortKey::Dimensions;
    else if(key=="shuffle"){if(next.key==glancelot::SortKey::Shuffle)return;next.key=glancelot::SortKey::Shuffle;next.seed=quint64(QDateTime::currentMSecsSinceEpoch())|1;}
    else return;
    d->changeSort(next);
}
void ViewerController::setSortDescending(bool descending){auto next=d->sortSpec;next.descending=descending;d->changeSort(next);}
void ViewerController::setBoundaryMode(const QString& value){if(value!="continue"&&value!="stop"&&value!="loop")return;d->boundary=value;d->nav.setBoundary(boundaryValue(value));if(!d->save({"boundary"}))d->status=QCoreApplication::translate("Status","Boundary mode changed; settings could not be saved.");emit stateChanged();}
void ViewerController::setWheelMode(const QString& value){if(value!="navigate"&&value!="zoom"&&value!="pan")return;d->wheel=value;if(!d->save({"wheel"}))d->status=QCoreApplication::translate("Status","Wheel behavior changed; settings could not be saved.");emit stateChanged();}
bool ViewerController::exactPixels() const { return d->exactPixels; }
void ViewerController::setExactPixels(bool on) {
    if (on == d->exactPixels) return;
    d->exactPixels = on;
    if (!d->save({"nearest"})) d->status = QCoreApplication::translate("Status", "Pixel display changed for this session; settings could not be saved.");
    emit stateChanged();
}
qreal ViewerController::textScale() const { return d->textScale; }
void ViewerController::setTextScale(qreal scale) {
    const qreal clamped = std::clamp(scale, 0.75, 2.0);
    if (qFuzzyCompare(clamped, d->textScale)) return;
    d->textScale = clamped;
    d->save({"textScale"});
    emit stateChanged();
}
bool ViewerController::highContrast() const { return d->highContrast; }
void ViewerController::setHighContrast(bool on) { if (on == d->highContrast) return; d->highContrast = on; d->save({"highContrast"}); emit stateChanged(); }
bool ViewerController::largeTargets() const { return d->largeTargets; }
void ViewerController::setLargeTargets(bool on) { if (on == d->largeTargets) return; d->largeTargets = on; d->save({"largeTargets"}); emit stateChanged(); }
bool ViewerController::reducedMotion() const { return d->reducedMotion; }
void ViewerController::setReducedMotion(bool reduced) {
    if (reduced == d->reducedMotion) return;
    d->reducedMotion = reduced;
    d->save({"reducedMotion"});
    emit stateChanged();
}
bool ViewerController::exportSettings(const QString& targetFilePath) {
    QString error;
    if (!glancelot::exportSettings(targetFilePath, &error)) {
        d->status = error.isEmpty() ? QStringLiteral("Could not export settings.") : error;
        emit stateChanged();
        return false;
    }
    d->status = QStringLiteral("Settings exported successfully.");
    emit stateChanged();
    return true;
}
bool ViewerController::importSettings(const QString& sourceFilePath) {
    QString error;
    glancelot::settings_detail::Imported imported;
    if (!glancelot::settings_detail::importSettings(sourceFilePath, &error, imported)) {
        d->status = error.isEmpty() ? QStringLiteral("Could not import settings.") : error;
        emit stateChanged();
        return false;
    }
    d->load();
    d->status = imported.leftOut == 0 ? QCoreApplication::translate("Status", "Settings imported.")
        : imported.leftOut == 1 ? QCoreApplication::translate("Status", "Settings imported. One entry in the file isn't a preference, so it was left out.")
                       : QCoreApplication::translate("Status", "Settings imported. %1 entries in the file aren't preferences, so they were left out.").arg(imported.leftOut);
    const auto add = [this](const QString& sentence) { d->status += QLatin1Char(' ') + sentence; };
    if (imported.wrongType) add(QCoreApplication::translate("Status", "Some settings in the file couldn't be read, so yours stayed."));
    if (imported.unreadableLayouts && !imported.layouts && !imported.keptLayouts) add(QCoreApplication::translate("Status", "The pane layouts in the file couldn't be read, so yours stayed."));
    else if (imported.unreadableLayouts) add(QCoreApplication::translate("Status", "Some pane layouts in the file couldn't be read, so yours stayed."));
    if (imported.layouts) add(QCoreApplication::translate("Status", "Imported pane layouts apply from the next window on."));
    if (!imported.presetsFile.isEmpty()) add(glancelot::settings_detail::presetsAsideText(imported.presetsFile));
    add(QCoreApplication::translate("Status", "Favorites, open tabs and display settings stay as they are on this computer."));
    {
        const QScopedValueRollback announced(glancelot::settings_detail::importAnnounced, true);
        emit configurationReloaded();
    }
    emit stateChanged();
    emit bindingsChanged();
    return true;
}
bool ViewerController::resetSection(const QString& sectionName) {
    QString error;
    if (!glancelot::resetSection(sectionName, &error)) {
        d->status = error.isEmpty() ? QStringLiteral("Could not reset section.") : error;
        emit stateChanged();
        return false;
    }
    d->load();
    d->status = QStringLiteral("Section reset to defaults.");
    emit configurationReloaded();
    emit stateChanged();
    emit bindingsChanged();
    return true;
}
bool ViewerController::resetAllSettings() {
    QString error;
    if (!glancelot::resetSection(QStringLiteral("all"), &error)) {
        d->status = error.isEmpty() ? QStringLiteral("Could not reset all settings.") : error;
        emit stateChanged();
        return false;
    }
    d->load();
    d->status = QStringLiteral("All settings reset to defaults.");
    emit configurationReloaded();
    emit stateChanged();
    emit bindingsChanged();
    return true;
}

QString ViewerController::filterPattern() const { return d->filter.pattern; }
void ViewerController::setFilterPattern(const QString& pattern) {
    if (d->filter.pattern == pattern) return;
    d->filter.pattern = pattern;
    emit filterChanged();
}
bool ViewerController::isFilterPersistent() const { return d->filter.isPersistent(); }
void ViewerController::setFilterPersistent(bool persistent) {
    const auto mode = persistent ? glancelot::FilterPersistence::Persistent : glancelot::FilterPersistence::Temporary;
    if (d->filter.persistence == mode) return;
    d->filter.persistence = mode;
    emit filterChanged();
}
bool ViewerController::hasFilter() const { return d->filter.isActive() || !d->culling.filter().isEmpty(); }
void ViewerController::setFilter(const QString& pattern, bool persistent) {
    const auto mode = persistent ? glancelot::FilterPersistence::Persistent : glancelot::FilterPersistence::Temporary;
    if (d->filter.pattern == pattern && d->filter.persistence == mode) return;
    d->cancelLookahead();
    d->filter.pattern = pattern;
    d->filter.persistence = mode;
    emit filterChanged();
}
void ViewerController::clearFilter() {
    d->culling.setFilter({}); // C2B
    if (!d->filter.isActive()) return;
    d->cancelLookahead();
    d->filter.clear();
    emit filterChanged();
}
void ViewerController::toggleFilterPersistence() {
    d->cancelLookahead();
    d->filter.persistence = d->filter.isPersistent() ? glancelot::FilterPersistence::Temporary : glancelot::FilterPersistence::Persistent;
    emit filterChanged();
}
qint64 ViewerController::decodedCacheBytes() const { return d->cache.bytes(); }
int ViewerController::decodedCacheCount() const { return d->cache.count(); }
bool ViewerController::isLastDecodeCacheHit() const { return d->lastDecodeCacheHit; }
void ViewerController::clearDecodedCache() { d->cancelLookahead(); d->cache.clear(); emit cacheChanged(); }

QString ViewerController::storageProfile() const {
    return d->storageProfile;
}

void ViewerController::setStorageProfile(const QString& profile) {
    const QString p = profile.trimmed().toLower();
    d->storageProfile = (p == "ssd" || p == "hdd" || p == "rotational" || p == "network") ? p : "auto";
    IoScheduler::instance().setProfile(parseStorageProfile(d->storageProfile));
    d->save({"storageProfile"});
    emit storageProfileChanged();
    emit currentStorageTypeChanged();
    emit ioStatsChanged();
}

QString ViewerController::currentStorageType() const {
    const QString dir = directory().isEmpty() ? QDir::currentPath() : directory();
    return QString::fromLatin1(storageDeviceTypeToString(IoScheduler::instance().effectiveStorageType(dir)));
}

int ViewerController::activeIoJobs() const {
    return IoScheduler::instance().activeJobCount();
}

qint64 ViewerController::admittedIoBytes() const {
    return IoScheduler::instance().admittedBytes();
}

QVariantMap ViewerController::photoFormats() const {
    QStringList patterns, names;
    for (const auto& known : detail::photoExtensions()) {
        const QString extension = QString::fromLatin1(known.extension.data(), qsizetype(known.extension.size()));
        patterns << "*" + extension << "*" + extension.toUpper(); // file dialogs tell the two apart on Linux
        const QString name = known.name.empty() ? QCoreApplication::translate("Status", "camera RAW") : QString::fromLatin1(known.name.data(), qsizetype(known.name.size()));
        if (!names.contains(name)) names << name;
    }
    const QString last = names.takeLast();
    return {{"patterns", patterns}, {"names", QCoreApplication::translate("Status", "%1 and %2").arg(names.join(", "), last)}};
}
QObject* ViewerController::recovery() const { return &d->recoveryUx; } // E4
MetadataModel* ViewerController::metadataModel() const {
    return &d->metadataModel;
}

glancelot::AnimationController* ViewerController::animationController() const {
    return &d->animationController;
}

bool ViewerController::isMetadataVisible() const {
    return d->metadataVisible;
}

void ViewerController::setMetadataVisible(bool visible) {
    if (d->metadataVisible == visible) return;
    d->metadataVisible = visible;
    emit metadataVisibleChanged();
}

void ViewerController::toggleMetadata() {
    setMetadataVisible(!d->metadataVisible);
}


glancelot::MutationService* ViewerController::mutationService() const {
    return &d->mutationService;
}

void ViewerController::reconcileRenamedPath(const QString& oldPath, const QString& newPath) {
    if(oldPath.isEmpty()||newPath.isEmpty())return;
    d->culling.filesMoved({oldPath},{newPath}); // C2B
    const Private::AutomaticMove automatic(d.get()); // F015: following a rename never moves a tab
    const auto old=QDir::cleanPath(QDir::fromNativeSeparators(oldPath));
    const auto replacement=QDir::cleanPath(QDir::fromNativeSeparators(newPath));
    const auto remap=[&](const QString& value) -> QString {
        if(fs_watch::key(value)==fs_watch::key(old))return replacement;
        if(!value.isEmpty()&&insideRoot(old,value)) {
            const auto prefix=old.endsWith('/')?old:old+'/';
            return QDir::cleanPath(replacement+'/'+value.mid(prefix.size()));
        }
        return {};
    };
    d->compare.renamed(old,replacement);
    d->cache.clear();d->notifyCacheChanged();
    const auto image=remap(d->path);
    const auto folder=remap(directory());
    if(!image.isEmpty()){d->nextWish=d->loading?d->wish:Private::Wish::None;open(image);} // a new name is no wish for its content
    else if(!folder.isEmpty())navigateDirectory(folder);
    else {d->observe();d->monitor->refresh();}
    d->doubtOrder();
    emit filesInvalidated();
}

void ViewerController::reconcileCreatedFolder(const QString& folderPath) {
    Q_UNUSED(folderPath);
    emit filesInvalidated();
}


glancelot::CopyMoveService* ViewerController::copyMoveService() const {
    return &d->copyMoveService;
}

glancelot::SidecarService* ViewerController::sidecarService() const {
    return &d->sidecarService;
}

QObject* ViewerController::culling() const { return &d->culling; }

QObject* ViewerController::compare() const { return &d->compare; }
QObject* ViewerController::restartReport() const { return d->restartReport; }
void ViewerController::setRestartReport(QObject* report) {
    if (d->restartReport == report) return;
    d->restartReport = report;
    emit restartReportChanged();
}

glancelot::DisplayManager* ViewerController::displayManager() const {
    return &d->displayManager;
}

bool ViewerController::isPresentationActive() const {
    return d->displayManager.isPresentationActive();
}

QString ViewerController::presentationMode() const {
    return d->displayManager.presentationModeString();
}

void ViewerController::togglePresentation() {
    d->displayManager.togglePresentation();
}

void ViewerController::openPresentation(const QString& displayId, const QString& mode) {
    auto m = glancelot::PresentationMode::Mirror;
    if (mode == QStringLiteral("pinned")) m = glancelot::PresentationMode::Pinned;
    else if (mode == QStringLiteral("comparison")) m = glancelot::PresentationMode::Comparison;
    d->displayManager.openPresentation(displayId, m);
}

void ViewerController::setPresentationFitMode(const QString& mode) {
    d->displayManager.setOutputFitMode(mode);
}

void ViewerController::cyclePresentationFit() {
    static const QStringList order{QStringLiteral("shrink"), QStringLiteral("fit"), QStringLiteral("fill")};
    const int i = order.indexOf(d->displayManager.outputFitMode());
    d->displayManager.setOutputFitMode(order[(i + 1) % order.size()]);
}

void ViewerController::closePresentation() {
    d->displayManager.closePresentation();
}

void ViewerController::pinPresentationImage() {
    d->displayManager.pinCurrentImage();
}

void ViewerController::unpinPresentationImage() {
    d->displayManager.unpin();
}
