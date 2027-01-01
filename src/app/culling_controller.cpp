#include "culling_controller.hpp"
#include "../core/system_path.hpp"
#include "asset_group_internal.hpp"
#include "directory_scan.hpp"
#include "glancelot/settings_file.hpp"
#include "metadata_keys.hpp"
#include "mutation_journal.hpp"
#include "settings_retry.hpp"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonObject>
#include <QKeyEvent>
#include <QSet>
#include <QThreadPool>
#include <QWindow>
#include <algorithm>
#include <atomic>
#include <deque>
#include <iterator>
#include <mutex>
#include <stop_token>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace glancelot {
namespace {
namespace fs = std::filesystem;
using directory_scan::keyFor;
using sidecar::Code;
constexpr int kReadFirst = 256, kReadMost = 2048; // sidecars asked for at once. The rows on screen use the same thread in between
constexpr int kInsideBatch = 64;                  // photos whose headers are read before the next wish is looked at
constexpr int kFewPhotos = 16;
constexpr int kFolderMs = 300;                    // the first photo of a folder shows before its marks are read
constexpr int kFailureMs = 250;                   // failures this close together are one notice
constexpr int kFailureAgainMs = 2000;             // and while more of a large selection is written, the notice changes no faster than this
constexpr int kLookingMs = 600;                   // how long a search goes on before it says so
constexpr int kAskAgainMs = 500, kAskAgainMostMs = 30000; // for a sidecar that can't be read now; the wait doubles
constexpr int kAsks = 8;                          // about a minute and a half. A save takes no longer
// The service says nothing about a write until all its photos are done. So a large selection goes to it in portions: the first marks are
// safe early, and each portion that ends is a sign that the drive works.
constexpr int kPortion = 200;
constexpr int kAhead = 3;                         // portions that the service has at once, so that it never waits for the next one
constexpr int kMostHeld = 100000;                 // photos that wait here. A single command is always taken
constexpr int kStalledMs = 60000;                 // without such a sign. The service gives up on its worker long before
constexpr std::size_t kReasons = 3;               // different reasons that one notice gives
constexpr int kKeptNames = 5;                     // files that one notice names
constexpr quint64 kNoScanCode = quint64(1) << 32;
const QString kAdvanceKey = QStringLiteral("cullingAdvance");

QString nameOf(const QString& path) { return QFileInfo(path).fileName(); } // text only
QString stemKeyOf(const QString& path) {
    const QFileInfo info(path);
    return keyFor(info.path() + QLatin1Char('/') + assets::detail::splitAssetName(info.fileName(), assets::SidecarStyle::None).stem);
}

struct LabelName { const char* id; QString name, initial; }; // two letters where one would mean two colours
LabelName nameOf(const xmp::Marks& marks) {
    switch (marks.label) {
    case xmp::Label::Red: return {"red", QCoreApplication::translate("Culling", "Red"), QCoreApplication::translate("Culling", "R", "initial of Red")};
    case xmp::Label::Orange: return {"orange", QCoreApplication::translate("Culling", "Orange"), QCoreApplication::translate("Culling", "O", "initial of Orange")};
    case xmp::Label::Yellow: return {"yellow", QCoreApplication::translate("Culling", "Yellow"), QCoreApplication::translate("Culling", "Y", "initial of Yellow")};
    case xmp::Label::Green: return {"green", QCoreApplication::translate("Culling", "Green"), QCoreApplication::translate("Culling", "G", "initial of Green")};
    case xmp::Label::Blue: return {"blue", QCoreApplication::translate("Culling", "Blue"), QCoreApplication::translate("Culling", "B", "initial of Blue")};
    case xmp::Label::Pink: return {"pink", QCoreApplication::translate("Culling", "Pink"), QCoreApplication::translate("Culling", "Pi", "initial of Pink")};
    case xmp::Label::Purple: return {"purple", QCoreApplication::translate("Culling", "Purple"), QCoreApplication::translate("Culling", "Pu", "initial of Purple")};
    case xmp::Label::Custom: { // another program's own word
        const QString word = marks.labelText.simplified();
        return {"custom", word, word.left(1).toUpper()};
    }
    default: return {"", {}, {}};
    }
}

std::optional<xmp::Edit> editFor(const QString& command) {
    xmp::Edit edit;
    if (command.size() == 6 && command.startsWith(QLatin1String("rate-"))) {
        const int stars = command.at(5).digitValue();
        if (stars < 0 || stars > 5) return std::nullopt;
        edit.stars = stars;
    } else if (command == QLatin1String("flag-pick")) edit.flag = xmp::Flag::Pick;
    else if (command == QLatin1String("flag-reject")) edit.flag = xmp::Flag::Reject;
    else if (command == QLatin1String("flag-none")) edit.flag = xmp::Flag::None;
    else if (command == QLatin1String("label-red")) edit.label = QStringLiteral("Red");
    else if (command == QLatin1String("label-yellow")) edit.label = QStringLiteral("Yellow");
    else if (command == QLatin1String("label-green")) edit.label = QStringLiteral("Green");
    else if (command == QLatin1String("label-blue")) edit.label = QStringLiteral("Blue");
    else return std::nullopt;
    return edit;
}
QString describe(const QString& command, const xmp::Edit& edit) {
    if (edit.stars) return *edit.stars == 0 ? QCoreApplication::translate("Culling", "No stars") : *edit.stars == 1 ? QCoreApplication::translate("Culling", "1 star") : QCoreApplication::translate("Culling", "%1 stars").arg(*edit.stars);
    if (edit.flag) return *edit.flag == xmp::Flag::Pick ? QCoreApplication::translate("Culling", "Picked") : *edit.flag == xmp::Flag::Reject ? QCoreApplication::translate("Culling", "Rejected") : QCoreApplication::translate("Culling", "Mark removed");
    if (edit.label && edit.label->isEmpty()) return QCoreApplication::translate("Culling", "Label removed");
    return command == QLatin1String("label-red") ? QCoreApplication::translate("Culling", "Red label") : command == QLatin1String("label-yellow") ? QCoreApplication::translate("Culling", "Yellow label")
         : command == QLatin1String("label-green") ? QCoreApplication::translate("Culling", "Green label") : QCoreApplication::translate("Culling", "Blue label");
}
// ---- what the user is told about single photos ---------------------------------------------------------------------------
enum class About { Lost, KeptOver, KeptUnchecked };  // the mark was taken back; or it is saved, and another program's sidecar is kept
struct Reason { QString name, text; };               // the first photo it happened to
struct Told {
    About about{};
    int id{};
    QString first{};                                 // the name of the first photo
    QStringList keys{};
    std::vector<Reason> reasons{};
    QStringList kept{};                              // the names of the files that are kept
};
// One text about all of these, which are about the same.
QString say(const std::vector<Told>& parts) {
    Told all;
    QSet<QString> photos, kept;
    for (const Told& one : parts) {
        all.about = one.about;
        if (all.first.isEmpty()) all.first = one.first;
        for (const QString& key : one.keys) photos.insert(key);
        for (const Reason& reason : one.reasons)
            if (all.reasons.size() < kReasons && std::none_of(all.reasons.begin(), all.reasons.end(), [&reason](const Reason& known) { return known.text == reason.text; }))
                all.reasons.push_back(reason);
        for (const QString& name : one.kept) {
            if (kept.contains(name)) continue;
            kept.insert(name);
            if (all.kept.size() < kKeptNames) all.kept << name;
        }
    }
    const int others = int(photos.size()) - 1;
    const QString number = QStringLiteral("%L1").arg(others);
    if (all.about == About::Lost) {
        QString text = others <= 0 ? QCoreApplication::translate("Culling", "The mark for %1 wasn't saved.").arg(all.first)
                     : others == 1 ? QCoreApplication::translate("Culling", "The marks for %1 and 1 other photo weren't saved.").arg(all.first)
                                   : QCoreApplication::translate("Culling", "The marks for %1 and %2 other photos weren't saved.").arg(all.first, number);
        if (all.reasons.size() == 1) return text + QLatin1Char(' ') + all.reasons.front().text;
        for (const Reason& reason : all.reasons) text += QLatin1Char('\n') + QCoreApplication::translate("Culling", "%1: %2").arg(reason.name, reason.text);
        return text;
    }
    QString names = all.kept.join(QStringLiteral(", "));
    if (const qsizetype more = kept.size() - all.kept.size(); more > 0) names += QLatin1Char(' ') + QCoreApplication::translate("Culling", "and %L1 more").arg(more);
    if (all.about == About::KeptOver)
        return others <= 0 ? QCoreApplication::translate("Culling", "Another program saved the sidecar file of %1 at the same moment. Your mark is saved. The other version is kept beside it as %2.").arg(all.first, names)
             : others == 1 ? QCoreApplication::translate("Culling", "Another program saved the sidecar files of %1 and 1 other photo at the same moment. Your marks are saved. The other versions are kept beside them: %2.").arg(all.first, names)
                           : QCoreApplication::translate("Culling", "Another program saved the sidecar files of %1 and %2 other photos at the same moment. Your marks are saved. The other versions are kept beside them: %3.").arg(all.first, number, names);
    return others <= 0 ? QCoreApplication::translate("Culling", "Your mark for %1 is saved. The earlier sidecar file is kept beside it as %2, because Glancelot couldn't check it for changes of another program.").arg(all.first, names)
         : others == 1 ? QCoreApplication::translate("Culling", "Your marks for %1 and 1 other photo are saved. Glancelot couldn't check the earlier sidecar files for changes of another program, so they are kept beside the new ones: %2.").arg(all.first, names)
                       : QCoreApplication::translate("Culling", "Your marks for %1 and %2 other photos are saved. Glancelot couldn't check the earlier sidecar files for changes of another program, so they are kept beside the new ones: %3.").arg(all.first, number, names);
}
// ---- what is shared with the workers. They can outlive the controller, if a drive hangs ---------------------------------
struct Link {
    std::mutex mutex;
    QObject* receiver{};                // null once the controller is gone
    std::atomic<quint64> clock{0};      // counts the writes that settled. What was read before one says nothing about its photos
};
template <typename Call> void post(const std::shared_ptr<Link>& link, Call call) {
    const std::lock_guard lock(link->mutex);
    if (link->receiver) QMetaObject::invokeMethod(link->receiver, std::move(call), Qt::QueuedConnection);
}
struct Listing {
    std::vector<QString> keys, paths;   // in the order of next and previous
    QHash<QString, int> rows;           // by key
    std::vector<QString> stemOf;        // the key of its folder and "IMG", for IMG.jpg
    QHash<QString, std::vector<int>> stems; // the photos that IMG.xmp could belong to, by that key
};
struct Folder {
    quint64 id{};
    std::vector<fs::path> files;
    std::atomic<int> from{-1};           // the row to go on with, or -1 to go on as before
    std::stop_source stop;
    // The worker's own; its jobs run one after the other.
    std::shared_ptr<const Listing> listing;
    std::vector<char> insideDone;       // also set where the sidecar decides
};
struct InsideRow { QString key; std::optional<std::int8_t> rating; };

// The next rows that aren't done, from where the user is and around.
std::vector<int> takeRows(Folder& folder, std::vector<char>& done, int most, int& at) {
    std::vector<int> rows;
    const int count = int(done.size());
    if (count == 0) return rows;
    if (const int wish = folder.from.exchange(-1); wish >= 0) at = std::min(wish, count - 1);
    for (int seen = 0; seen < count && int(rows.size()) < most; ++seen, at = (at + 1) % count) {
        if (done[std::size_t(at)]) continue;
        done[std::size_t(at)] = 1;
        rows.push_back(at);
    }
    return rows;
}
// The ratings inside these photos, for those that have one. A photo that can't be read has none.
std::vector<InsideRow> readInside(const std::vector<std::pair<QString, QString>>& photos, MetaPass pass, std::stop_token stop) {
    std::vector<InsideRow> found;
    std::vector<MetaFile> files;
    for (const auto& [key, path] : photos) {
        std::error_code error;
        const fs::directory_entry entry(detail::systemPath(assets::detail::nativePath(path)), error);
        const auto size = error ? std::uintmax_t(0) : entry.file_size(error);
        const auto modified = error ? fs::file_time_type() : entry.last_write_time(error);
        if (error) found.push_back({key, std::nullopt});
        else files.push_back({path, key, size, std::int64_t(modified.time_since_epoch().count())});
    }
    loadMetaKeys(files, pass, stop, [](const QString&) {});
    for (const MetaFile& file : files) {
        const auto keys = knownMetaKeys(file.key, file.size, file.modified);
        found.push_back({file.key, keys ? keys->rating : std::nullopt});
    }
    return found;
}
}

struct CullingController::Private {
    struct Photo {
        QString path;                   // as it is passed to the service, always the same
        xmp::Marks marks{};             // of the sidecars
        bool hasStars{}, hasFlag{}, hasLabel{};
        bool starsInDoubt{}, flagInDoubt{}, labelInDoubt{}; // the sidecars disagree about it, or one contradicts itself
        bool looked{}, asked{};         // the sidecars have been read, or are being read for this photo alone
        bool insideKnown{};
        std::optional<std::int8_t> inside{};
        quint64 settled{};              // the clock when its last write ended
        bool counted{};                 // in `reviewed`
    };
    struct Read { quint64 at{}; bool changedOnDisk{}; };
    struct Search { QString fromPath, from, current; int at{}; };
    struct Sent { quint64 command{}; QStringList photos{}; };                    // the service has it
    struct Held { quint64 id{}, command{}; int part{}; QStringList photos{}; xmp::Edit edit{}; }; // it follows when there is room
    struct Unread { QString path; int asked{}; QDeadlineTimer due{}; };

    CullingController* q;
    SidecarService& service;
    const Viewer viewer;
    const std::shared_ptr<Link> link = std::make_shared<Link>();
    // Heap-allocated, so that a job that hangs in the system can be left behind.
    QThreadPool* folderPool = new QThreadPool;  // one job at a time
    QThreadPool* photoPool = new QThreadPool;   // the ratings inside single photos, which don't wait for a folder

    QHash<QString, Photo> photos;               // by key; the folder's, and what was marked elsewhere and isn't written yet
    QString folderKey;
    std::size_t fileCount{};
    fs::path firstFile, middleFile, lastFile;   // with the count: whether the order is still the one that was listed
    std::shared_ptr<Folder> folder;
    std::shared_ptr<const Listing> listing;
    quint64 lastFolder{};
    bool sidecarsDone{}, insideDone{}, engaged{};
    int reviewed{}, revision{};
    QHash<quint64, Read> reads;
    QHash<quint64, Sent> sent;
    std::deque<Held> held;                      // oldest first. Nothing goes to the service past these, so the order of the marks stays
    QHash<QString, std::vector<std::pair<quint64, xmp::Edit>>> heldEdits; // the same by photo, oldest first
    QStringList lastPaths;                      // the photos of the last command in `held`
    quint64 lastHeld{}, lastCommand{};
    qsizetype heldPhotos{};
    bool handing{};                             // what the service says about a change is no news: the mark shows already
    QHash<QString, Unread> unread;              // by key: a sidecar is there and couldn't be read. The photo shows without it for now
    quint64 asking{};                           // the read that asks for some of them again
    QTimer folderTimer, failureTimer, lookingTimer, askTimer, stallTimer;
    std::optional<Search> search;
    Told failure, over{About::KeptOver}, unchecked{About::KeptUnchecked}; // what isn't told yet
    QElapsedTimer toldAt;                       // the last time
    Code lastCode{};                            // of the last one, for its reason
    QString lastWhy, lastHelp;
    std::vector<Told> told;                     // what a notice may still show
    int lastTold{};
    QString leaving;                            // the photo that keyboard advance has already left, while its picture still shows
    QString shownKey;
    QVariantMap shownMarks;
    QSet<quint64> keysDown;                     // by scan code, or by key code with kNoScanCode
    bool leftover{};                            // the key of the last press was down already
    bool advanceOn{}, saving{}, stalled{}, sessionEnding{}, queueClosed{};
    int stalledMs{kStalledMs}, portion{kPortion}, mostHeld{kMostHeld};

    Private(CullingController* owner, SidecarService& writes, Viewer hooks) : q(owner), service(writes), viewer(std::move(hooks)) {
        link->receiver = owner;
        folderPool->setMaxThreadCount(1);
        photoPool->setMaxThreadCount(2);
        for (QTimer* timer : {&folderTimer, &failureTimer, &lookingTimer, &askTimer, &stallTimer}) timer->setSingleShot(true);
        folderTimer.setInterval(kFolderMs);
        lookingTimer.setInterval(kLookingMs);
        QObject::connect(&folderTimer, &QTimer::timeout, owner, [this] { startFolder(); });
        QObject::connect(&failureTimer, &QTimer::timeout, owner, [this] { reportFailures(); });
        QObject::connect(&askTimer, &QTimer::timeout, owner, [this] { askAgain(); });
        QObject::connect(&stallTimer, &QTimer::timeout, owner, [this] { stalled = true; emit q->stalledChanged(); });
        QObject::connect(&lookingTimer, &QTimer::timeout, owner, [this] { emit q->notice(QCoreApplication::translate("Culling", "Looking for the next unreviewed photo…"), false); });
    }
    ~Private() {
        {
            const std::lock_guard lock(link->mutex);
            link->receiver = nullptr;
        }
        if (folder) folder->stop.request_stop();
        for (QThreadPool* pool : {folderPool, photoPool}) if (pool->waitForDone(1000)) delete pool;
    }

    // ---- the keys that are down
    void keyEvent(const QKeyEvent& event) {
        if (event.isAutoRepeat()) return;
        const quint64 key = event.nativeScanCode() ? event.nativeScanCode() : kNoScanCode | quint32(event.key());
        if (event.type() == QEvent::KeyRelease) {
            // Without a scan code, a key that went down as "!" comes up as "1". Better to forget all of them than to leave one stuck.
            if (!keysDown.remove(key) && (key & kNoScanCode)) keysDown.removeIf([](quint64 one) { return (one & kNoScanCode) != 0; });
            return;
        }
        // Each press asks for shortcuts first, and comes as a KeyPress only when there is none.
        if (event.type() == QEvent::ShortcutOverride) leftover = keysDown.contains(key);
        keysDown.insert(key);
    }
    // ---- one photo
    Photo& entry(const QString& path) { return entry(keyFor(path), path); }
    Photo& entry(const QString& key, const QString& path) { // making a key costs more than all the rest
        auto found = photos.find(key);
        if (found == photos.end()) {
            const int row = listing ? listing->rows.value(key, -1) : -1;
            found = photos.insert(key, Photo{});
            found->path = row < 0 ? path : listing->paths[std::size_t(row)];
        }
        return *found;
    }
    // All that isn't written yet, in the order of the keys.
    std::optional<xmp::Edit> pendingEdit(const QString& path) const {
        auto edit = service.pendingEdit(path);
        if (const auto own = heldEdits.constFind(path); own != heldEdits.constEnd())
            for (const auto& one : *own) edit = edit ? sidecar::combined(*edit, one.second) : one.second;
        return edit;
    }
    // What the user sees: the sidecar, else the rating inside the photo, with what isn't written yet on top.
    xmp::Marks effective(const Photo& photo) const {
        xmp::Marks marks = photo.marks;
        // What isn't certain doesn't show, and each mark stands for itself: stars that differ behind a rejection don't undo it.
        if (photo.starsInDoubt) marks.stars = marks.starsBeforeReject = 0;
        if (photo.flagInDoubt) marks.flag = xmp::Flag::None;
        if (photo.labelInDoubt) { marks.label = xmp::Label::None; marks.labelText.clear(); }
        if (!photo.hasStars && marks.flag != xmp::Flag::Reject && photo.inside) {
            if (*photo.inside > 0) marks.stars = *photo.inside;
            else if (*photo.inside < 0 && !photo.hasFlag) marks.flag = xmp::Flag::Reject;
        }
        if (const auto edit = pendingEdit(photo.path)) marks = sidecar::preview(marks, *edit);
        return marks;
    }
    bool isReviewed(const Photo& photo) const {
        const xmp::Marks marks = effective(photo);
        return marks.stars > 0 || marks.flag != xmp::Flag::None;
    }
    void recount(const QString& key, Photo& photo) {
        const bool now = listing && listing->rows.contains(key) && isReviewed(photo);
        if (now == photo.counted) return;
        photo.counted = now;
        reviewed += now ? 1 : -1;
    }
    void announce() {
        ++revision;
        emit q->marksChanged();
        showCurrent();
        emit q->progressChanged();
    }
    void showCurrent() {
        const QString path = viewer.shown();
        QVariantMap now;
        if (!path.isEmpty()) {
            now = q->marksOf(path);
            now.insert(QStringLiteral("path"), path);
            now.insert(QStringLiteral("name"), nameOf(path));
        }
        if (now == shownMarks) return;
        shownMarks = std::move(now);
        emit q->shownChanged();
    }

    // ---- reading
    // Takes what the sidecars said, unless a write has ended since they were read. True when that is news.
    bool take(const sidecar::PhotoMarks& said, quint64 at) {
        Photo& photo = entry(said.photo);
        if (photo.settled > at) return false;
        photo.looked = true;
        if (!said.known) { couldNotRead(photo.path); return false; } // what was known stays for now
        const bool news = !(photo.marks == said.marks) || photo.hasStars != said.hasStars || photo.hasFlag != said.hasFlag || photo.hasLabel != said.hasLabel
            || photo.starsInDoubt != said.starsInDoubt || photo.flagInDoubt != said.flagInDoubt || photo.labelInDoubt != said.labelInDoubt;
        photo.marks = said.marks;
        photo.hasStars = said.hasStars;
        photo.hasFlag = said.hasFlag;
        photo.hasLabel = said.hasLabel;
        photo.starsInDoubt = said.starsInDoubt;
        photo.flagInDoubt = said.flagInDoubt;
        photo.labelInDoubt = said.labelInDoubt;
        if (said.rating()) photo.inside.reset(); // the keys that were read may have had the sidecar's rating, through the overlay
        recount(keyFor(said.photo), photo);
        return news;
    }
    // The same, and true when the grid has to read the photo's row again.
    bool takeRow(const sidecar::PhotoMarks& said, quint64 at, bool changedOnDisk) {
        const QString key = keyFor(said.photo);
        const bool news = take(said, at);
        const bool waited = said.known && unread.remove(key);
        if (!waited && !(news && changedOnDisk)) return false;
        MetadataKeyCache::instance().invalidate(key);
        return true;
    }
    quint64 readAgain(const QStringList& paths, bool changedOnDisk = false) {
        if (paths.isEmpty()) return 0;
        const quint64 id = service.read(paths);
        if (id) reads.insert(id, {link->clock.load(), changedOnDisk});
        return id;
    }
    // There is a sidecar, and it can't be read now, perhaps because another program is saving it. The file watcher may have told of it
    // too early, so it is asked for again. So many at once are no save but a drive that is gone, and a refresh asks then.
    void couldNotRead(const QString& path) {
        const QString key = keyFor(path);
        if (unread.contains(key) || unread.size() >= kReadMost) return;
        unread.insert(key, {path, 0, QDeadlineTimer(kAskAgainMs)});
        planAsking();
    }
    void planAsking() {
        if (asking || unread.isEmpty()) return; // the answer goes on
        qint64 wait = kAskAgainMostMs;
        for (const Unread& one : std::as_const(unread)) wait = std::min(wait, one.due.remainingTime());
        askTimer.start(int(wait));
    }
    void askAgain() {
        QStringList now;
        for (auto one = unread.begin(); one != unread.end();) {
            if (!one->due.hasExpired()) { ++one; continue; }
            if (one->asked == kAsks) {          // no save takes this long. Whoever shows the photo next asks from the beginning
                MetadataKeyCache::instance().invalidate(one.key());
                one = unread.erase(one);
                continue;
            }
            now << one->path;
            one->due.setRemainingTime(std::min(kAskAgainMs << ++one->asked, kAskAgainMostMs));
            ++one;
        }
        asking = readAgain(now);
        planAsking();
    }
    void sidecarsRead(quint64 id, const std::vector<sidecar::PhotoMarks>& marks) {
        const auto read = reads.constFind(id);
        if (read == reads.constEnd()) return;
        const Read asked = *read;
        reads.erase(read);
        bool stale = false;
        for (const auto& said : marks) stale = takeRow(said, asked.at, asked.changedOnDisk) || stale;
        if (id == asking) { asking = 0; planAsking(); }
        if (stale) emit q->ratingsStale();
        announce();
        continueSearch();
    }
    void insideRead(const std::vector<InsideRow>& rows) {
        for (const InsideRow& row : rows) {
            const auto photo = photos.find(row.key);
            if (photo == photos.end()) continue;
            photo->insideKnown = true;
            const bool decided = photo->hasStars || (photo->hasFlag && photo->marks.flag == xmp::Flag::Reject);
            photo->inside = decided ? std::nullopt : row.rating;
            recount(row.key, *photo);
        }
        announce();
        continueSearch();
    }
    void lookInside(std::vector<std::pair<QString, QString>> wanted) {
        if (wanted.empty()) return;
        photoPool->start([this, link = link, wanted = std::move(wanted)] {
            auto rows = readInside(wanted, MetaPass::Window, {});
            post(link, [this, rows = std::move(rows)] { insideRead(rows); }); // runs only while the controller is there
        });
    }

    // ---- the folder
    bool listedOrderHolds(const std::vector<fs::path>& files) const {
        return files.size() == fileCount && (files.empty()
            || (files.front() == firstFile && files[files.size() / 2] == middleFile && files.back() == lastFile));
    }
    void startFolder() {
        folderTimer.stop();
        if (!viewer.settled()) { folderTimer.start(); return; } // the list is about to be replaced
        const auto& files = viewer.files();
        if (folder) folder->stop.request_stop();
        fileCount = files.size();
        firstFile = files.empty() ? fs::path() : files.front();
        middleFile = files.empty() ? fs::path() : files[files.size() / 2];
        lastFile = files.empty() ? fs::path() : files.back();
        sidecarsDone = insideDone = false;
        // The files may be others now. What was read counts until it is read again, but the grid's own reading is newer.
        for (Photo& photo : photos) photo.insideKnown = false;
        if (const auto shown = photos.constFind(shownKey); shown != photos.constEnd()) lookInside({{shownKey, shown->path}});
        folder = std::make_shared<Folder>();
        folder->id = ++lastFolder;
        folder->files = files;
        const QString current = viewer.current();
        folderPool->start([this, link = link, folder = folder, read = service.reader(), current] { readFolder(this, link, *folder, folder, read, current); });
    }
    void leaveFolder() {
        photos.removeIf([this](QHash<QString, Photo>::iterator photo) { return photo.key() != shownKey && !pendingEdit(photo->path); });
        for (Photo& photo : photos) photo.counted = false;
        if (folder) folder->stop.request_stop();
        folder.reset();
        listing.reset();
        sidecarsDone = insideDone = false;
        fileCount = 0;
        firstFile = middleFile = lastFile = fs::path();
        reviewed = 0;
        engaged = false;
        endSearch();
        announce();
    }
    // The folder's worker. `d` is only passed on: it may be gone, and then post() does nothing.
    static void readFolder(Private* d, const std::shared_ptr<Link>& link, Folder& work, const std::shared_ptr<Folder>& folder,
                           const SidecarService::Reader& read, const QString& current) {
        const std::stop_token stop = work.stop.get_token();
        const auto listing = std::make_shared<Listing>();
        listing->keys.reserve(work.files.size());
        listing->paths.reserve(work.files.size());
        listing->stemOf.reserve(work.files.size());
        for (const fs::path& file : work.files) {
            if (stop.stop_requested()) return;
            const QString path = directory_scan::displayPath(file), key = keyFor(path);
            const int row = int(listing->keys.size());
            listing->keys.push_back(key);
            listing->paths.push_back(path);
            listing->rows.insert(key, row);
            listing->stemOf.push_back(stemKeyOf(path));
            listing->stems[listing->stemOf.back()].push_back(row);
        }
        work.files = {};
        work.listing = listing;
        work.insideDone.assign(listing->keys.size(), 0);
        int at = std::max(0, listing->rows.value(keyFor(current), 0));
        post(link, [d, id = work.id, listing = std::shared_ptr<const Listing>(listing)] { d->listed(id, listing); });

        std::vector<char> done(listing->keys.size(), 0);
        for (int most = kReadFirst;; most = std::min(most * 2, kReadMost)) {
            const std::vector<int> rows = takeRows(work, done, most, at);
            if (rows.empty()) break;
            QStringList asked;
            for (const int row : rows) asked << listing->paths[std::size_t(row)];
            const quint64 before = link->clock.load();
            std::vector<sidecar::PhotoMarks> marks = read(asked, stop);
            if (stop.stop_requested()) return;
            if (marks.size() != rows.size()) {  // the service is closing, or has too much to do: nothing is known
                marks.clear();
                for (const QString& path : std::as_const(asked)) marks.push_back({path});
            }
            for (std::size_t i = 0; i < rows.size(); ++i)
                if (marks[i].rating()) work.insideDone[std::size_t(rows[i])] = 1;
            post(link, [d, id = work.id, before, marks = std::move(marks)] { d->folderRead(id, before, marks); });
        }
        post(link, [d, folder] { d->folderDone(folder); });
    }
    static void readFolderInside(Private* d, const std::shared_ptr<Link>& link, Folder& work) {
        const std::stop_token stop = work.stop.get_token();
        for (int at = 0;;) {
            const std::vector<int> rows = takeRows(work, work.insideDone, kInsideBatch, at);
            if (rows.empty()) break;
            std::vector<std::pair<QString, QString>> wanted;
            for (const int row : rows) wanted.emplace_back(work.listing->keys[std::size_t(row)], work.listing->paths[std::size_t(row)]);
            auto found = readInside(wanted, MetaPass::Folder, stop);
            if (stop.stop_requested()) return;
            post(link, [d, id = work.id, found = std::move(found)] { if (d->isCurrent(id)) d->insideRead(found); });
        }
        post(link, [d, id = work.id] {
            if (!d->isCurrent(id)) return;
            d->insideDone = true;
            emit d->q->progressChanged();
            d->continueSearch();
        });
    }
    bool isCurrent(quint64 id) const { return folder && folder->id == id; }
    void listed(quint64 id, const std::shared_ptr<const Listing>& now) {
        if (!isCurrent(id)) return;
        listing = now;
        if (search) search->at = 0;
        for (auto photo = photos.begin(); photo != photos.end(); ++photo) recount(photo.key(), photo.value());
        emit q->progressChanged();
        continueSearch();
    }
    void folderRead(quint64 id, quint64 at, const std::vector<sidecar::PhotoMarks>& marks) {
        if (!isCurrent(id)) return;
        bool stale = false;
        for (const auto& said : marks) stale = takeRow(said, at, false) || stale;
        if (stale) emit q->ratingsStale();
        announce();
        continueSearch();
    }
    void folderDone(const std::shared_ptr<Folder>& done) {
        if (!isCurrent(done->id)) return;
        sidecarsDone = true;
        if (engaged) startInside();
        else if (reviewed > 0) engage();        // it was culled before, so its progress is of interest
        emit q->progressChanged();
        continueSearch();
    }
    // Culling has begun here. Only now is it worth reading the header of every photo, for ratings that a camera or a program wrote there.
    void engage() {
        if (engaged) return;
        engaged = true;
        if (sidecarsDone) startInside();
        emit q->progressChanged();
    }
    void startInside() {
        folderPool->start([this, link = link, folder = folder] { readFolderInside(this, link, *folder); });
    }

    // ---- writing
    void hold(const QStringList& paths, const xmp::Edit& edit) {
        // Another key for the same selection changes the portions that are still here, as the service does with a single photo's.
        const bool again = !held.empty() && paths == lastPaths;
        if (!again) {
            ++lastCommand;
            lastPaths = paths;
        }
        for (int part = 0; qsizetype(part) * portion < paths.size(); ++part) {
            const auto known = !again ? held.end()
                : std::find_if(held.begin(), held.end(), [&](const Held& one) { return one.command == lastCommand && one.part == part; });
            if (known != held.end()) {
                known->edit = sidecar::combined(known->edit, edit);
                for (const QString& path : std::as_const(known->photos)) heldEdits[path].back().second = known->edit; // no later command has one
                continue;
            }
            held.push_back({++lastHeld, lastCommand, part, paths.mid(qsizetype(part) * portion, portion), edit});
            for (const QString& path : std::as_const(held.back().photos)) heldEdits[path].emplace_back(lastHeld, edit);
            heldPhotos += held.back().photos.size();
        }
    }
    void letGo(const Held& one) {
        for (const QString& path : one.photos) {
            const auto edits = heldEdits.find(path);
            if (edits == heldEdits.end()) continue;
            std::erase_if(*edits, [&one](const auto& edit) { return edit.first == one.id; });
            if (edits->empty()) heldEdits.erase(edits);
        }
        heldPhotos -= one.photos.size();
    }
    // These marks won't be written, so the photos show what they had.
    void takeBack(const Held& one, Code code, const QString& why, const QString& help) {
        letGo(one);
        for (const QString& path : one.photos) {
            const QString key = keyFor(path);
            fail(key, path, code, why, help);
            recount(key, entry(key, path));
        }
    }
    // Gives the service as much as it should have. Each write that ends calls it again.
    void handOver() {
        if (queueClosed) return;
        qsizetype open = 0;
        for (const auto& write : std::as_const(sent)) open += write.photos.size();
        const bool before = std::exchange(handing, true);
        while (!held.empty() && (open == 0 || open + held.front().photos.size() <= qsizetype(kAhead) * portion)) {
            const quint64 id = service.write(held.front().photos, held.front().edit);
            if (id == 0 && open > 0) break;     // there is room when one of them has ended
            const Held one = std::move(held.front());
            held.pop_front();
            if (id == 0) {
                takeBack(one, Code::Cancelled, {}, QCoreApplication::translate("Culling", "Too many changes are waiting to be saved. Try again in a moment."));
                continue;
            }
            letGo(one);
            sent[id] = {one.command, one.photos};
            open += one.photos.size();
        }
        handing = before;
    }
    void finished(const sidecar::WriteResult& result) {
        const quint64 command = sent.take(result.id).command;
        const quint64 now = ++link->clock;
        QStringList again;
        QSet<QString> written;
        bool landed = false;
        const auto keep = [this](Told& about, const QString& key, const sidecar::PhotoResult& one) {
            if (about.keys.isEmpty()) about.first = nameOf(one.photo);
            about.keys << key;
            about.kept << nameOf(one.detail);
            tellSoon();
        };
        for (const auto& one : result.photos) {
            const QString key = keyFor(one.photo);
            Photo& photo = entry(key, one.photo);
            photo.settled = now;
            if (sidecar::landed(one.code) && one.marks) {
                landed = true;
                photo.marks = *one.marks;
                photo.hasStars = one.hasStars;
                photo.hasFlag = one.hasFlag;
                photo.hasLabel = one.hasLabel;
                photo.starsInDoubt = one.starsInDoubt;
                photo.flagInDoubt = one.flagInDoubt;
                photo.labelInDoubt = one.labelInDoubt;
                photo.looked = true;
                written.insert(key);
                unread.remove(key);
                if (one.code == Code::WrittenOverEdit) keep(over, key, one);
                if (one.code == Code::WrittenNotChecked) keep(unchecked, key, one);
            } else {
                if (one.code != Code::Missing && one.code != Code::BadPath && one.code != Code::Cancelled) again << photo.path;
                if (one.code != Code::Cancelled && !sidecar::landed(one.code)) fail(key, one.photo, one.code, result.why, one.help);
            }
            recount(key, photo);
        }
        // Nothing of this portion could be tried, because the helper program doesn't answer or nothing can be recorded. The rest of the
        // command would only wait for the same, each portion as long as this one.
        const auto& last = result.photos;
        const bool hopeless = !last.empty() && (last.front().code == Code::WorkerFailed || last.front().code == Code::Unrecorded)
            && std::all_of(last.begin(), last.end(), [&last](const sidecar::PhotoResult& one) { return one.code == last.front().code; });
        if (hopeless && command != 0) {
            std::vector<Held> rest;
            const auto from = std::stable_partition(held.begin(), held.end(), [command](const Held& one) { return one.command != command; });
            std::move(from, held.end(), std::back_inserter(rest));
            held.erase(from, held.end());
            for (const Held& one : rest) takeBack(one, last.front().code, result.why, last.front().help);
        }
        handOver();
        // The marks are saved, and the drive isn't well. The service says it once for each folder, so it stays until it has been read.
        if (!result.note.isEmpty()) emit q->notice(result.note, true, true);
        // A RAW file and its JPEG usually share a sidecar. What it says for the other one depends on that one's own files, so it is asked.
        if (listing) {
            QSet<QString> stems;
            for (const QString& key : std::as_const(written)) {
                const int known = listing->rows.value(key, -1);
                const QString stem = known < 0 ? stemKeyOf(key) : listing->stemOf[std::size_t(known)];
                if (stems.contains(stem)) continue;
                stems.insert(stem);
                for (const int row : listing->stems.value(stem)) {
                    const QString& other = listing->keys[std::size_t(row)];
                    if (written.contains(other)) continue;
                    MetadataKeyCache::instance().invalidate(other);
                    again << entry(listing->paths[std::size_t(row)]).path;
                }
            }
        }
        readAgain(again);
        if (landed) emit q->ratingsStale();
        emit q->unsavedChanged();
        watchWrites(!hopeless || last.front().code != Code::WorkerFailed); // a helper that doesn't answer is no sign of a drive that works
        if (sent.isEmpty() && untold()) failureTimer.start(kFailureMs);
        followSaving();
        // pendingChanged() follows at once and tells the views.
    }
    // A write began, or one finished: `progress`.
    void watchWrites(bool progress) {
        const bool open = service.writesPending();
        if (open && !progress && (stalled || stallTimer.isActive())) return;
        stallTimer.stop();
        if (open) stallTimer.start(stalledMs);
        if (!std::exchange(stalled, false)) return;
        emit q->stalledChanged();
    }
    void followSaving() {
        const bool now = !queueClosed && (service.writesPending() || !held.empty() || untold());
        if (now == saving) return;
        saving = now;
        emit q->savingChanged();
    }
    bool untold() const { return !failure.keys.isEmpty() || !over.keys.isEmpty() || !unchecked.keys.isEmpty(); }
    void tellSoon() {
        if (failureTimer.isActive()) return;
        const bool more = !sent.isEmpty() && toldAt.isValid() && toldAt.elapsed() < kFailureAgainMs;
        failureTimer.start(more ? kFailureAgainMs : kFailureMs);
    }
    void tell(Told part) {
        if (part.keys.isEmpty()) return;
        part.id = ++lastTold;
        const QString text = say({part});
        const int id = part.id;
        const QString about = part.about == About::Lost ? QStringLiteral("lost") : part.about == About::KeptOver ? QStringLiteral("kept over") : QStringLiteral("kept unchecked");
        told.push_back(std::move(part));
        emit q->told(id, text, about);
    }
    void fail(const QString& key, const QString& path, Code code, const QString& why, const QString& help) {
        const bool first = failure.keys.isEmpty();
        if (first) failure.first = nameOf(path);
        failure.keys << key;
        if (first || ((code != lastCode || why != lastWhy || help != lastHelp) && failure.reasons.size() < kReasons)) {
            failure.reasons.push_back({nameOf(path), remedy(code, why, help)}); // say() drops one that is there twice
            lastCode = code;
            lastWhy = why;
            lastHelp = help;
        }
        tellSoon();
    }
    static QString remedy(Code code, const QString& why, const QString& help) {
        if (!help.isEmpty()) return help;
        switch (code) {
        case Code::Changed: return QCoreApplication::translate("Culling", "Another program changed the sidecar file at the same moment. The photo shows that program's marks now. Mark it again to replace them.");
        case Code::Missing: return QCoreApplication::translate("Culling", "The photo isn't there any more.");
        case Code::BadPath: return QCoreApplication::translate("Culling", "Its name can't have a sidecar file. Rename the photo, then mark it again.");
        case Code::NotAFile: return QCoreApplication::translate("Culling", "Its sidecar is a link or a folder, and Glancelot only writes to ordinary files.");
        case Code::ReadOnly: return QCoreApplication::translate("Culling", "The sidecar file is write-protected. Allow changes to the .xmp file, then mark the photo again.");
        case Code::Unreadable: return QCoreApplication::translate("Culling", "The folder or the sidecar file can't be read. Check that the drive is connected and that you may open the folder.");
        case Code::Refused: return QCoreApplication::translate("Culling", "The sidecar file has content that Glancelot can't change safely. Change the mark in the program that made the file.");
        case Code::Unrecorded: return mutation_journal::unrecordedText(why);
        case Code::WorkerFailed: return QCoreApplication::translate("Culling", "Glancelot's helper program didn't answer. Mark the photo again.");
        default: return QCoreApplication::translate("Culling", "The drive refused it. Check that it has free space and that you may write to the folder, then mark the photo again.");
        }
    }
    void reportFailures() {
        if (!untold()) return;
        toldAt.start();
        for (Told* part : {&over, &unchecked, &failure}) tell(std::exchange(*part, Told{part->about}));
        followSaving();
    }

    // ---- the next photo without a mark
    enum class State { Unknown, Reviewed, Unreviewed };
    State stateOf(int row) const {
        const auto photo = photos.constFind(listing->keys[std::size_t(row)]);
        const bool known = photo != photos.constEnd();
        if (known && isReviewed(*photo)) return State::Reviewed;
        if ((!known || !photo->looked) && !sidecarsDone) return State::Unknown;
        return (known && (photo->insideKnown || photo->hasStars)) || insideDone ? State::Unreviewed : State::Unknown;
    }
    void continueSearch() {
        if (!search || !listing) return;
        const int count = int(listing->keys.size());
        const int start = search->from.isEmpty() ? -1 : listing->rows.value(search->from, -1);
        const auto passes = [this](int row) { return viewer.passes(nameOf(listing->paths[std::size_t(row)])); };
        for (int row = std::max(start + 1, search->at); row < count; ++row) {
            search->at = row;
            if (!passes(row)) continue;
            const State state = stateOf(row);
            if (state == State::Reviewed) continue;
            if (state == State::Unknown) { if (folder) folder->from = row; return; } // the worker goes on there
            const QString path = listing->paths[std::size_t(row)], from = search->fromPath;
            endSearch();
            emit q->unreviewedFound(path, from);
            return;
        }
        int before = 0;
        bool certain = true;                    // what was skipped may not have been read yet, and nobody waits for that
        for (int row = 0; row <= start; ++row) {
            if (!passes(row)) continue;
            const State state = stateOf(row);
            if (state == State::Unknown) certain = false;
            else if (state == State::Unreviewed && row < start) ++before;
        }
        const bool itself = start >= 0 && passes(start) && stateOf(start) == State::Unreviewed;
        endSearch();
        if (!certain) {
            emit q->noneUnreviewed(QCoreApplication::translate("Culling", "No unreviewed photo after this one."));
            return;
        }
        emit q->noneUnreviewed(before > 0 ? QCoreApplication::translate("Culling", "No unreviewed photo after this one. Still unreviewed before it: %1.").arg(before)
                             : itself ? QCoreApplication::translate("Culling", "This is the last photo that isn't reviewed.") : QCoreApplication::translate("Culling", "Every photo here has been reviewed."));
    }
    void endSearch() { search.reset(); lookingTimer.stop(); }
};

CullingController::CullingController(SidecarService& service, Viewer viewer, QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this, service, std::move(viewer))) {
    connect(&service, &SidecarService::marksRead, this, [this](quint64 id, const std::vector<sidecar::PhotoMarks>& marks) { d->sidecarsRead(id, marks); });
    connect(&service, &SidecarService::finished, this, [this](const sidecar::WriteResult& result) { d->finished(result); });
    connect(&service, &SidecarService::pendingChanged, this, [this](const QStringList& paths) {
        if (d->handing) return;
        for (const QString& path : paths) {
            const QString key = keyFor(path);
            d->recount(key, d->entry(key, path));
        }
        d->announce();
    });
    connect(&service, &SidecarService::writesPendingChanged, this, [this] { d->followSaving(); });
    // After the service, which has made its last writes then. Nothing is left to wait for.
    if (auto* app = QCoreApplication::instance()) connect(app, &QCoreApplication::aboutToQuit, this, [this] { d->queueClosed = true; d->followSaving(); });
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        app->installEventFilter(this);
        connect(app, &QGuiApplication::focusWindowChanged, this, [this] { d->keysDown.clear(); }); // the release goes to another window, or nowhere
    }
#ifndef QT_NO_SESSIONMANAGER
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::commitDataRequest, this, [this] { finishForSessionEnd(); });
#endif
    loadSettings();
}
CullingController::~CullingController() = default;

int CullingController::revision() const { return d->revision; }
QVariantMap CullingController::shown() const { return d->shownMarks; }
bool CullingController::advance() const { return d->advanceOn; }
bool CullingController::progressKnown() const { return d->engaged && d->listing && d->sidecarsDone; }
bool CullingController::counting() const { return d->engaged && !d->insideDone; }
bool CullingController::saving() const { return d->saving; }
bool CullingController::stalled() const { return d->stalled; }
void CullingController::setStalledAfterForTesting(int ms) { d->stalledMs = ms; }
void CullingController::setPortionForTesting(int photos, int mostHeld) { d->portion = photos; d->mostHeld = mostHeld; }
bool CullingController::sessionEnding() const { return d->sessionEnding; }
int CullingController::unsaved() const {
    QSet<QString> photos;                       // that the service has, and nothing waits for them here
    for (const auto& write : std::as_const(d->sent)) for (const QString& path : write.photos) if (!d->heldEdits.contains(path)) photos.insert(path);
    return int(photos.size() + d->heldEdits.size());
}
void CullingController::finishForSessionEnd() {
    if (!d->saving || d->sessionEnding) return;
    d->sessionEnding = true;
    emit sessionEndingChanged();
#ifdef Q_OS_WIN
    // Without a reason, Windows ends a program that hasn't answered after five seconds. With one, it shows the reason and lets the user
    // choose whether to wait.
    HWND window = nullptr;
    for (const QWindow* top : QGuiApplication::topLevelWindows())
        if (!window && top->isVisible() && !top->transientParent()) window = reinterpret_cast<HWND>(top->winId());
    const QString reason = QCoreApplication::translate("Culling", "Saving your marks…");
    if (window) ShutdownBlockReasonCreate(window, reinterpret_cast<const wchar_t*>(reason.utf16()));
#endif
    // However long it takes: only the person, or the system for them, decides that the marks aren't worth the wait.
    QEventLoop loop;                            // the writes report to this thread. Closing the window ends it too, through quit()
    connect(this, &CullingController::savingChanged, &loop, [this, &loop] { if (!d->saving) loop.quit(); });
    loop.exec();
#ifdef Q_OS_WIN
    if (window) ShutdownBlockReasonDestroy(window);
#endif
    d->sessionEnding = false;
    emit sessionEndingChanged();
}
int CullingController::reviewed() const { return d->reviewed; }
int CullingController::total() const { return d->listing ? int(d->listing->keys.size()) : 0; }

void CullingController::setAdvance(bool on) {
    if (on == d->advanceOn) return;
    d->advanceOn = on;
    emit advanceChanged();
    settings_detail::saveWithRetry(this, kAdvanceKey, [on](QJsonObject& settings) { settings[kAdvanceKey] = on; }, [this](SettingsStatus status) {
        if (!status.ok()) emit notice(QCoreApplication::translate("Culling", "Going on after a mark is changed for this session. The setting could not be saved."), true);
    });
}
void CullingController::loadSettings() {
    QJsonObject settings;
    const bool on = readSettings(settings).ok() && settings.value(kAdvanceKey).toBool(false);
    if (on == d->advanceOn) return;
    d->advanceOn = on;
    emit advanceChanged();
}
void CullingController::installOverlay() {
    setRatingOverlay([read = d->service.reader(), link = d->link, d = d.get()](const QString& photo) -> std::optional<std::int8_t> {
        const auto said = read({photo}, {});
        if (!said.empty() && said.front().known) {
            const auto& one = said.front();     // as effective() has it
            const bool stars = one.hasStars && !one.starsInDoubt;
            if (one.hasFlag && one.marks.flag == xmp::Flag::Reject && !one.flagInDoubt) return std::int8_t(-1);
            if (one.hasStars) return std::int8_t(stars ? one.marks.stars : 0);
            return std::nullopt;
        }
        post(link, [d, photo] { d->couldNotRead(photo); }); // the row has the rating inside the photo until then
        return std::nullopt;
    });
}

QVariantMap CullingController::marksOf(const QString& path) const {
    const auto found = d->photos.constFind(keyFor(path));
    QVariantMap result{{QStringLiteral("picked"), false}, {QStringLiteral("rejected"), false}, {QStringLiteral("label"), QString()},
                       {QStringLiteral("labelInitial"), QString()}, {QStringLiteral("labelId"), QString()}, {QStringLiteral("conflicting"), false}};
    if (found == d->photos.constEnd()) return result;
    const xmp::Marks marks = d->effective(*found);
    const auto edit = d->pendingEdit(found->path);
    const bool rejected = marks.flag == xmp::Flag::Reject;
    result[QStringLiteral("picked")] = marks.flag == xmp::Flag::Pick;
    result[QStringLiteral("rejected")] = rejected;
    result[QStringLiteral("conflicting")] = (found->starsInDoubt && !rejected && !(edit && edit->stars)) || (found->flagInDoubt && !(edit && edit->flag))
        || (found->labelInDoubt && !(edit && edit->label));
    const LabelName label = nameOf(marks);
    result[QStringLiteral("label")] = label.name;
    result[QStringLiteral("labelInitial")] = label.initial;
    result[QStringLiteral("labelId")] = QString::fromLatin1(label.id);
    if (rejected || found->hasStars || found->insideKnown || (found->hasFlag && found->marks.flag == xmp::Flag::Reject) || (edit && edit->stars))
        result[QStringLiteral("rating")] = rejected ? -1 : marks.stars;
    result[QStringLiteral("onlyInside")] = !found->hasStars && !found->hasFlag && !(edit && (edit->stars || edit->flag));
    return result;
}
QString CullingController::toldSince(int id) {
    const auto first = std::find_if(d->told.begin(), d->told.end(), [id](const Told& one) { return one.id == id; });
    if (first == d->told.end()) return {};
    const About about = first->about;
    std::erase_if(d->told, [id, about](const Told& one) { return one.about == about && one.id < id; }); // that notice was closed
    std::vector<Told> same;
    std::copy_if(d->told.begin(), d->told.end(), std::back_inserter(same), [about](const Told& one) { return one.about == about; });
    return say(same);
}
bool CullingController::isMark(const QString& command) const { return editFor(command).has_value(); }
bool CullingController::isLeftover(const QString& command) const { return d->leftover && (isMark(command) || command == QLatin1String("next-unreviewed")); }
bool CullingController::eventFilter(QObject* watched, QEvent* event) {
    const auto type = event->type();
    // At the window, and not once more at each item that the window gives it to.
    if ((type == QEvent::ShortcutOverride || type == QEvent::KeyPress || type == QEvent::KeyRelease) && watched->isWindowType()) d->keyEvent(*static_cast<const QKeyEvent*>(event));
    return QObject::eventFilter(watched, event);
}

int CullingController::mark(const QString& command, const QStringList& photos) {
    auto edit = editFor(command);
    if (!edit || photos.isEmpty()) return 0;
    if (photos.size() > SidecarService::kMaxPhotos) {
        emit notice(QCoreApplication::translate("Culling", "Nothing was marked. Select at most %L1 photos at a time.").arg(SidecarService::kMaxPhotos), true);
        return 0;
    }
    d->engage();
    // All of it or nothing, so that the selection doesn't get the mark in some places only.
    if (d->heldPhotos > 0 && d->heldPhotos + photos.size() > d->mostHeld) {
        const QString tooMany = QCoreApplication::translate("Culling", "Too many changes are waiting to be saved. Try again in a moment.");
        for (const QString& path : photos) d->fail(keyFor(path), path, Code::Cancelled, {}, tooMany);
        d->followSaving();
        return 0;
    }
    std::vector<QString> keys;
    keys.reserve(std::size_t(photos.size()));
    for (const QString& path : photos) {
        keys.push_back(keyFor(path));
        d->entry(keys.back(), path);
    }
    const auto photoOf = [this](const QString& key) -> const Private::Photo& { return *d->photos.constFind(key); };
    if (edit->label && std::all_of(keys.begin(), keys.end(), [&, wanted = command.mid(6)](const QString& key) { return wanted == QLatin1String(nameOf(d->effective(photoOf(key))).id); }))
        edit->label = QString();
    QStringList plain, overruled;
    std::vector<std::pair<QString, QString>> inside;
    for (const QString& key : keys) {
        const Private::Photo& photo = photoOf(key);
        // A rejection that is only inside the photo would still show under a pick, unless the sidecar says something about the stars.
        const bool overrules = edit->flag && *edit->flag != xmp::Flag::Reject && !photo.hasStars && photo.marks.flag != xmp::Flag::Reject && photo.inside && *photo.inside < 0;
        (overrules ? overruled : plain) << photo.path;
        if (!photo.insideKnown && inside.size() <= kFewPhotos) inside.emplace_back(key, photo.path);
    }
    // Known before the write ends, the rating inside keeps showing while the grid reads its row again.
    if (inside.size() <= kFewPhotos) d->lookInside(std::move(inside));
    if (!plain.isEmpty()) d->hold(plain, *edit);
    xmp::Edit withStars = *edit;
    if (!withStars.stars) withStars.stars = 0;
    if (!overruled.isEmpty()) d->hold(overruled, withStars);
    d->handOver();
    for (const QString& key : keys) d->recount(key, *d->photos.find(key));
    d->announce();
    emit unsavedChanged();
    d->watchWrites(false);
    d->followSaving();
    if (!d->service.writesPending()) return 0;  // it takes no more, because the app is closing
    const bool adds = edit->label ? !edit->label->isEmpty() : edit->stars ? *edit->stars > 0 : *edit->flag != xmp::Flag::None;
    emit marked(describe(command, *edit), photos.front(), int(photos.size()));
    return adds && d->advanceOn ? 2 : 1;
}
bool CullingController::markShown(const QString& command, bool mayAdvance) {
    const QString path = d->viewer.shown();
    const int done = path.isEmpty() ? 0 : mark(command, {path});
    if (done == 0) return false;
    const QString key = keyFor(path);
    if (mayAdvance && done == 2 && d->leaving != key && keyFor(d->viewer.current()) == key) {
        d->leaving = key;
        d->viewer.next();
    }
    return true;
}
void CullingController::findUnreviewed(const QString& from) {
    follow();                                        // the folder may have changed a moment ago
    if (d->viewer.files().empty() && d->viewer.settled()) {
        emit noneUnreviewed(QCoreApplication::translate("Culling", "There are no photos in this folder."));
        return;
    }
    d->search = Private::Search{from, keyFor(from), keyFor(d->viewer.current())};
    d->engage();
    if (d->folderTimer.isActive()) d->startFolder(); // nobody waits for the first photo any more
    d->lookingTimer.start();
    d->continueSearch();
}

void CullingController::follow() {
    if (const QString folder = keyFor(d->viewer.folder()); folder != d->folderKey) {
        d->folderKey = folder;
        d->leaveFolder();
    }
    const QString shown = d->viewer.shown(), key = keyFor(shown), current = keyFor(d->viewer.current());
    if (!d->leaving.isEmpty() && (key != d->leaving || (current == d->leaving && d->viewer.settled()))) d->leaving.clear();
    if (d->search && d->search->current != current) d->endSearch();
    if (key != d->shownKey) {
        d->shownKey = key;
        if (!shown.isEmpty()) {
            Private::Photo& photo = d->entry(shown);
            if (!photo.looked && !photo.asked) { photo.asked = true; d->readAgain({photo.path}); }
            if (!photo.insideKnown) d->lookInside({{key, photo.path}});
        }
    }
    d->showCurrent();
    const auto& files = d->viewer.files();
    if (!files.empty() && !d->folderTimer.isActive() && !d->listedOrderHolds(files)) d->folderTimer.start();
}
void CullingController::folderChanged() { d->folderTimer.start(); }
void CullingController::sidecarsChanged(const QStringList& sidecars) {
    if (!d->listing) return;
    QStringList paths;
    for (const QString& file : sidecars) {
        const QString base = keyFor(file).chopped(4); // ".xmp"
        if (const int row = d->listing->rows.value(base, -1); row >= 0) paths << d->entry(d->listing->paths[std::size_t(row)]).path;
        else for (const int one : d->listing->stems.value(base)) paths << d->entry(d->listing->paths[std::size_t(one)]).path;
    }
    if (paths.size() > kReadMost) folderChanged();
    else d->readAgain(paths, true);
}
}
// Here and not in the library's common moc file, which every program takes in: the settings that this class needs are only in those
// that compile viewer_controller.cpp.
#include "moc_culling_controller.cpp"
