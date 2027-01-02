#include "culling_controller.hpp"
#include "display_text.hpp"
#include "../core/system_path.hpp"
#include "asset_group_internal.hpp"
#include "directory_scan.hpp"
#include "glancelot/asset_group.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/settings_file.hpp"
#include "kept_marks.hpp"
#include "metadata_keys.hpp"
#include "mutation_journal.hpp"
#include "settings_retry.hpp"
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLocale>
#include <QSessionManager>
#include <QSet>
#include <QThreadPool>
#include <QWindow>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <future>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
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
constexpr int kAhead = 3;                         // portions that the service has at once, so that it never waits for the next one
constexpr int kStalledMs = 60000;                 // without a finished portion. The service gives up on its worker long before
constexpr std::size_t kReasons = 3;               // different reasons that one notice gives
constexpr int kKeptNames = 5;                     // files that one notice names
constexpr quint64 kNoScanCode = quint64(1) << 32;
constexpr int kKeepMs = 3000;                     // MARKS-AT-FORCED-EXIT: what the app that closes gives the file with unsaved marks, all in all
constexpr int kKeepAfterMs = 1000;                // a mark that has waited so long is written into that file. At least so long lies between two saves of it
constexpr int kKeepShare = 10;                    // and so many times as long as the next one will take, see restMs()
constexpr int kKeepMostMs = 5000;                 // but never longer than this
constexpr int kKeepLessMs = 5000;                 // how soon what is saved by now goes from it, while others still wait
constexpr int kKeepAgainMs = 30000;               // after a save of it that didn't work
constexpr int kFileFirstMs = 2000;                // how long a sidecar waits for that file, and longer if its saves take long, see fileFirstMs()
constexpr int kFileFirstMostMs = 10000;           // but never longer than this while nothing goes on
constexpr int kMarksPerMs = 20;                   // that a save manages at least, before one of that size has been timed
constexpr int kLookMs = 5000;                     // how long an offer waits for the look at marks that can be saved by now
constexpr int kManyMarked = 1000;                 // photos in one command that aren't remembered one by one
constexpr int kCheckingMs = 500;                  // how long the look at kept marks goes on before it says so
constexpr int kSayDateDays = 7;                   // marks that were kept for so long are offered with their date
constexpr int kPassMs = 200;                      // C2B: how often the grid hears what the filter shows while the folder is read
const QString kAdvanceKey = QStringLiteral("cullingAdvance");
const QString kTag = QStringLiteral("toggle-tag"); // C2B

QString nameOf(const QString& path) { return QFileInfo(path).fileName(); } // text only
QString shownName(const QString& path) { return glancelot::detail::displayName(nameOf(path)); } // for sentences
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
        const QString word = glancelot::detail::displayLine(marks.labelText.simplified());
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
// The mark was taken back; or it is saved, and another program's sidecar is kept, or there are no stars because a file couldn't be read.
enum class About { Lost, KeptOver, KeptUnchecked, NoStars };
// What a command asks for, and what it makes up for when it is saved, as bits. Stars, a pick and U each end a rejection, so a rejection
// that was lost before them is of no interest any more.
struct Kinds {
    static constexpr int Stars = 1, Flag = 2, Label = 4, Reject = 8;
    int asked{}, makesUp{};
    explicit Kinds(const xmp::Edit& edit)
        : asked((edit.stars ? Stars : 0) | (edit.flag ? *edit.flag == xmp::Flag::Reject ? Reject : Flag : 0) | (edit.label ? Label : 0)),
          makesUp((edit.stars ? Stars | Reject : 0) | (edit.flag ? Flag | Reject : 0) | (edit.label ? Label : 0)) {}
    Kinds() = default;
    Kinds& operator|=(const Kinds& other) { asked |= other.asked; makesUp |= other.makesUp; return *this; }
};
// MARKS-AT-FORCED-EXIT: how a mark was given, for when it has to be kept. Each stands for itself, also where one write has several of them.
struct Line { quint64 order{}; xmp::Edit edit{}; qint64 at{}; SeenFiles seen{}; kept_marks::Before before{}; qint64 clock{}; };
struct Open { QString path, seenAs; Line line{}; };  // one that isn't saved: where the photo is now, and under which path the person saw it
// For the file, in the order of the keys. Any thread.
std::vector<kept_marks::Mark> toKeep(const std::vector<Open>& open) {
    std::vector<std::pair<quint64, kept_marks::Mark>> all;
    all.reserve(open.size());
    for (const auto& [path, seenAs, line] : open)
        all.emplace_back(line.order, kept_marks::Mark{QDir::cleanPath(QDir::fromNativeSeparators(path)), line.edit, line.at, line.seen.find(seenAs), line.before, line.clock});
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second.photo < b.second.photo; });
    std::vector<kept_marks::Mark> marks;
    marks.reserve(all.size());
    for (auto& one : all) marks.push_back(std::move(one.second));
    return marks;
}
bool isNothing(const xmp::Edit& edit) { return !edit.stars && !edit.flag && !edit.label; }
// These go into one write, so nobody will ever write what a later one replaces.
void append(std::vector<Line>& lines, const std::vector<Line>& later) {
    for (const Line& one : later) {
        for (Line& line : lines) {
            if (one.edit.stars) line.edit.stars.reset();
            if (one.edit.flag) line.edit.flag.reset();
            if (one.edit.label) line.edit.label.reset();
        }
        std::erase_if(lines, [](const Line& line) { return isNothing(line.edit); });
        lines.push_back(one);
    }
}
// This app has written `edit` after these marks were given, so what they saw goes on with it. Only with that: where the sidecar says something
// else now, somebody else has written too, and that must show when it is compared.
void goOn(std::vector<Line>& lines, const xmp::Edit& edit, const xmp::Marks& now) {
    for (Line& line : lines) {
        kept_marks::Before& before = line.before;
        const bool rejection = edit.flag && (!before.flag || before.flag == xmp::Flag::Reject || edit.flag == xmp::Flag::Reject);
        if (edit.stars) before.stars = edit.stars;
        else if (rejection && before.stars == 0 && std::max(now.stars, now.starsBeforeReject) > 0) before.stars.reset(); // from inside the photo, or somebody else's
        if (edit.flag) before.flag = edit.flag;
        else if (edit.stars && before.flag == xmp::Flag::Reject) before.flag = xmp::Flag::None;
        if (edit.label) before.label = edit.label;
    }
}
struct One {
    QString key, path;
    int reason{-1};                                  // in Told::reasons, if it is there
    quint64 mark{};                                  // which command it was,
    int lost{};                                      // and what of it is lost, as in Kinds. A later mark that is saved makes up for it
    QStringList before{};                            // the keys that the photo had until it was renamed or moved
    std::vector<Line> lines{};                       // what it was, unless it was refused at once
    QString now{};                                   // the path that the photo has got since
};
struct Told {
    About about{};
    int id{};
    std::vector<One> photos{};
    QStringList reasons{};
    QStringList kept{};                              // the names of the files that are kept
};
// One text about all of these, which are about the same. Empty when nothing is left of them.
QString say(const std::vector<Told>& parts) {
    About about{};
    QString first;
    QSet<QString> photos, kept;
    std::vector<std::pair<QString, QString>> reasons;  // the first photo that it happened to, and the text
    QStringList files;
    for (const Told& part : parts) {
        about = part.about;
        std::array<bool, kReasons> given{};
        for (const One& one : part.photos) {
            if (photos.isEmpty()) first = shownName(one.path);
            photos.insert(one.key);
            if (one.reason < 0 || std::exchange(given[std::size_t(one.reason)], true)) continue;
            const QString& text = part.reasons[one.reason];
            if (reasons.size() < kReasons && std::none_of(reasons.begin(), reasons.end(), [&text](const auto& known) { return known.second == text; }))
                reasons.emplace_back(shownName(one.path), text);
        }
        for (const QString& name : part.kept) {
            if (kept.contains(name)) continue;
            kept.insert(name);
            if (files.size() < kKeptNames) files << glancelot::detail::displayName(name);
        }
    }
    if (photos.isEmpty()) return {};
    const int others = int(photos.size()) - 1;
    const QString number = QStringLiteral("%L1").arg(others);
    if (about == About::Lost) {
        QString text = others <= 0 ? QCoreApplication::translate("Culling", "The mark for %1 wasn't saved.").arg(first)
                     : others == 1 ? QCoreApplication::translate("Culling", "The marks for %1 and 1 other photo weren't saved.").arg(first)
                                   : QCoreApplication::translate("Culling", "The marks for %1 and %2 other photos weren't saved.").arg(first, number);
        if (reasons.size() == 1) return text + QLatin1Char(' ') + reasons.front().second;
        for (const auto& [name, reason] : reasons) text += QLatin1Char('\n') + QCoreApplication::translate("Culling", "%1: %2").arg(name, reason);
        return text;
    }
    if (about == About::NoStars)
        return others <= 0 ? QCoreApplication::translate("Culling", "Your mark for %1 is saved without stars, because Glancelot can't read the stars in all of its files. If it had stars, set them again.").arg(first)
             : others == 1 ? QCoreApplication::translate("Culling", "Your marks for %1 and 1 other photo are saved without stars, because Glancelot can't read the stars in all of their files. If they had stars, set them again.").arg(first)
                           : QCoreApplication::translate("Culling", "Your marks for %1 and %2 other photos are saved without stars, because Glancelot can't read the stars in all of their files. If they had stars, set them again.").arg(first, number);
    QString names = files.join(QStringLiteral(", "));
    if (const qsizetype more = kept.size() - files.size(); more > 0) names += QLatin1Char(' ') + QCoreApplication::translate("Culling", "and %L1 more").arg(more);
    if (about == About::KeptOver)
        return others <= 0 ? QCoreApplication::translate("Culling", "Another program saved the sidecar file of %1 at the same moment. Your mark is saved. The other version is kept beside it as %2.").arg(first, names)
             : others == 1 ? QCoreApplication::translate("Culling", "Another program saved the sidecar files of %1 and 1 other photo at the same moment. Your marks are saved. The other versions are kept beside them: %2.").arg(first, names)
                           : QCoreApplication::translate("Culling", "Another program saved the sidecar files of %1 and %2 other photos at the same moment. Your marks are saved. The other versions are kept beside them: %3.").arg(first, number, names);
    return others <= 0 ? QCoreApplication::translate("Culling", "Your mark for %1 is saved. The earlier sidecar file is kept beside it as %2, because Glancelot couldn't check it for changes of another program.").arg(first, names)
         : others == 1 ? QCoreApplication::translate("Culling", "Your marks for %1 and 1 other photo are saved. Glancelot couldn't check the earlier sidecar files for changes of another program, so they are kept beside the new ones: %2.").arg(first, names)
                       : QCoreApplication::translate("Culling", "Your marks for %1 and %2 other photos are saved. Glancelot couldn't check the earlier sidecar files for changes of another program, so they are kept beside the new ones: %3.").arg(first, number, names);
}
// MARKS-AT-FORCED-EXIT: photos that one sentence is about.
class Names {
public:
    void add(const QString& path) { if (!known_.contains(path)) { known_.insert(path); if (first_.size() < kKeptNames) first_ << shownName(path); } }
    qsizetype size() const { return known_.size(); }
    QString text() const {
        const QString names = first_.join(QStringLiteral(", "));
        return known_.size() > first_.size() ? names + QLatin1Char(' ') + QCoreApplication::translate("Culling", "and %L1 more").arg(known_.size() - first_.size()) : names;
    }
private:
    QSet<QString> known_;
    QStringList first_;
};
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
    QHash<QString, QString> halves;     // a RAW file and its JPEG that have IMG.xmp together: the one's key by the other's
};
// Two RAW files of one name, or a JPEG and a PNG, have a sidecar each. The grouping knows, as it does for the service.
void findHalves(Listing& listing, const std::stop_token& stop) {
    for (const auto& rows : std::as_const(listing.stems)) {
        if (stop.stop_requested()) return;
        if (rows.size() < 2) continue;
        const QFileInfo first(listing.paths[std::size_t(rows.front())]);
        const QString shared = first.path() + QLatin1Char('/') + assets::detail::splitAssetName(first.fileName(), assets::SidecarStyle::None).stem + QStringLiteral(".xmp");
        std::vector<assets::ListingInput> files{{directory_scan::nativePath(shared), true}};
        for (const int row : rows) files.push_back({directory_scan::nativePath(listing.paths[std::size_t(row)]), true});
        for (const assets::Group& group : assets::groupListing(directory_scan::nativePath(first.path()), files, false, 0).groups) {
            QStringList photos;
            bool sidecar = false;
            for (const assets::Member& member : group.members) {
                if (member.role == assets::Role::Sidecar) sidecar = true;
                else if (member.role == assets::Role::Raw || member.role == assets::Role::Rendered) photos << keyFor(directory_scan::displayPath(member.path));
            }
            if (!sidecar || photos.size() != 2 || group.flags & (std::uint32_t(assets::GroupFlag::Collision) | std::uint32_t(assets::GroupFlag::AmbiguousSidecar))) continue;
            listing.halves.insert(photos[0], photos[1]);
            listing.halves.insert(photos[1], photos[0]);
        }
    }
}
struct Folder {
    quint64 id{};
    std::vector<fs::path> files;
    std::atomic<int> from{-1};           // the row to go on with, or -1 to go on as before
    std::stop_source stop;
    // A folder can change while it is read, again and again. Another reading follows then, which goes on with what this one has.
    std::atomic<bool> leave{};           // this one ends with its portion
    std::atomic<bool> engaged{};         // the headers of the photos are wanted as well
    quint64 first{};                     // the id of the first one since the folder was opened
    std::shared_ptr<Folder> before;
    std::shared_ptr<sidecar::SidecarPass> pass = std::make_shared<sidecar::SidecarPass>(); // all of them have the same one. Its .xmp files are found with one listing
    // The worker's own; its jobs run one after the other.
    std::shared_ptr<const Listing> listing;
    std::vector<char> read;             // whose sidecars it has read, or one before it
    int portion{kReadFirst};
    std::vector<char> looked;           // whose header it has read, or one before it. Also set where the sidecar decides, as in the next one
    std::vector<char> insideDone;       // the same, and it was this one
};
struct InsideRow { QString key; std::optional<std::int8_t> rating; OwnStars own{OwnStars::Unreadable}; bool sure{}; }; // whatever a sidecar says. `sure`: no rating means that there is none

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
// The ratings inside these photos, for those that have one.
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
        found.push_back({file.key, keys ? keys->ownRating : std::nullopt, keys ? keys->ownStars : OwnStars::Unreadable, keys && keys->ratingKnown});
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
        bool unreadable{};              // C2B: the last time, one of them couldn't be read, so what stands here may not be all
        bool insideKnown{};
        bool insideSeen{}, insideFailed{}; // C2B: it was known once, and a refresh changes nothing about that; and what is there can't be read
        std::optional<std::int8_t> inside{}; // what the photo itself says, whatever the sidecars say
        bool insideSure{};              // and if it says nothing, it has none
        bool filesKnown{};              // what its sidecars are:
        bool own{}, shared{};           // IMG.CR2.xmp, and IMG.xmp
        QString half{};                 // the key of the other photo that IMG.xmp belongs to
        quint64 settled{};              // the clock when its last write ended
        bool counted{};                 // in `reviewed`
    };
    struct Read { quint64 at{}; bool changedOnDisk{}; };
    struct Search { QString fromPath, from, current; quint64 move{}; int at{}; }; // `move`: 0 if nothing opens
    struct Sent { quint64 command{}, mark{}; Kinds kinds{}; int weight{}; }; // the service has it
    // What is left of a command: its photos after the first `at`. It follows, portion by portion.
    struct Held {
        quint64 id{}, command{}, mark{};
        qsizetype from{}, at{};                 // `from`: the place of its first photo in the command
        QStringList photos{};
        std::vector<int> groups{};              // one number for the photos beside each other that can share a sidecar
        xmp::Edit edit{};
        Kinds kinds{};
        quint64 order{};                        // of its last mark
    };
    struct Wait { quint64 order{}, held{}, sent{}; xmp::Edit edit{}; std::vector<Line> lines{}; qint64 since{}; }; // an edit that a photo waits for: in `held`, or the service has it. `since`: its first key, by `running`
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
    QHash<QString, std::vector<Wait>> waits;    // by photo, in the order of the keys
    QStringList lastPaths;                      // the photos of the last command in `held`
    quint64 lastHeld{}, lastCommand{}, lastMark{}, lastOrder{}; // a second key for the same selection is another mark and the same command
    qsizetype heldPhotos{};
    bool probing{};                             // whether the folder can be listed is being found out, and nothing goes to the service
    // How many photos a portion has. The service says nothing about a write until all its photos are done. So a large selection goes to
    // it in portions: the first marks are safe early, and each portion that ends is a sign that the drive works. How large they are
    // follows the speed of the last one, so that the sign comes in good time from a slow drive too.
    Pace pace;
    int portion{pace.first};
    QElapsedTimer writing;                      // since the service began with the oldest portion that it has
    bool handing{};                             // what the service says about a change is no news: the mark shows already
    QHash<QString, Unread> unread;              // by key: a sidecar is there and couldn't be read. The photo shows without it for now
    quint64 asking{};                           // the read that asks for some of them again
    QTimer folderTimer, failureTimer, lookingTimer, askTimer, stallTimer;
    std::optional<Search> search;
    Told failure, over{About::KeptOver}, unchecked{About::KeptUnchecked}, noStars{About::NoStars}; // what isn't told yet
    QElapsedTimer toldAt;                       // the last time
    Code lastCode{};                            // of the last one, for its reason
    int lastReason{-1};
    QString lastWhy, lastHelp;
    std::vector<Told> told;                     // what a notice may still show
    int lastTold{};
    QString leaving;                            // the photo that keyboard advance has already left, while its picture still shows
    QString shownKey;
    QSet<QString> together;                     // the keys of the photos that are compared
    std::vector<std::pair<QString, QString>> insideAgain; // their sidecars say nothing about the rating any more
    QVariantMap shownMarks;
    QSet<quint64> keysDown;                     // by scan code, or by key code with kNoScanCode
    bool leftover{};                            // the key of the last press was down already
    bool advanceOn{}, saving{}, stalled{}, queueClosed{};
    // C2B
    enum class Verdict : char { Open, No, Yes, Unclear }; // Open: not known yet. Unclear: nobody can say
    QSet<QString> tags;                         // by key, in all folders, until the app ends
    QString filter;
    QHash<QString, Verdict> verdicts;           // while there is a filter: of every photo in `listing`
    QSet<QString> passing, unknown;             // those with Yes, and those with Open
    int unclear{};
    QSet<QString> kept;                         // photos that were marked while they matched, until the person goes on
    QString currentKey, cursorKey;              // where that is measured from: the viewer's photo, and the grid's item
    MarkPassPtr passNow;
    bool passStale{true};
    quint64 passNumber{};
    QTimer passTimer;
    // MARKS-AT-FORCED-EXIT: marks that the app couldn't write before it had to close.
    struct Given { qint64 at{}; SeenFiles seen{}; QHash<QString, kept_marks::Before> before{}; qint64 clock{}; } given; // the mark that is being given
    qint64 lastAt{};                            // the clock can be set back, and the order of the marks stays
    std::function<SeenFiles()> seen;
    std::shared_ptr<kept_marks::Store> store;   // for keptPool's one thread. Null: nothing is kept
    QThreadPool* keptPool = new QThreadPool;
    std::shared_ptr<const kept_marks::Found> keptBefore; // from before, and not answered yet. Null until it has been read
    QSet<QString> keptKeys;                     // its photos, and the folders around them
    QString keptWords;                          // the offer, or the last one
    bool keptIsOne{};                           // and whether that was about a single mark
    struct Ended { QHash<QString, SeenFile> photos{}; xmp::Edit edit{}; qint64 at{}; };
    std::vector<Ended> early;                   // marked before `keptBefore` was read
    QTimer checkTimer;
    std::stop_source checkStop;
    bool checking{};                            // whether they may still be written
    bool keptMore{};                            // the file has other marks than `keptBefore`
    bool keptStale{};                           // and what it has isn't what it should have
    quint64 keptUpTo{};                         // the newest mark that is in it
    bool keptLate{};                            // the app closes, and the drive with the file didn't answer in time
    qint64 keepLeft{kKeepMs};                   // the time that it still gets then
    // Marks that wait longer than a moment are written there while the app goes on.
    QElapsedTimer running;
    QTimer keepTimer;
    bool filing{}, fileAgain{};                 // it is being written, and somebody has asked for that once more
    bool keptRefused{};                         // the last time, that didn't work
    bool keptLess{};                            // something that is in it has been saved since
    qint64 filingAt{}, filedAt{-kKeepAgainMs}; // when that began and ended
    // A photo is marked again whose earlier mark may be in the file. Before the later one is written to the sidecar, the file has it too: else
    // the next start could take the earlier one for the last. 0: nothing waits for that.
    quint64 fileFirst{};
    QTimer firstTimer;
    qint64 firstFrom{};                         // since when nothing that waits for it has gone on
    qint64 keepTook{}, keepHad{};               // how long the last good save of the file took, and how many marks it had
    QSet<QString> recent;                       // what can share a sidecar with a photo that was marked since the file was there
    QSet<QString> keptStems;                    // and with one in `keptBefore`
    bool recentMany{};                          // and it can be any other photo
    bool looking{};                             // whether kept marks were saved after the file was written. Until that is known, nothing is offered
    // Files of one command, with what shares a sidecar with them.
    struct Files {
        QSet<QString> keys{}, stems{};
        explicit Files(const QStringList& paths) { for (const QString& path : paths) { keys.insert(keyFor(path)); stems.insert(stemKeyOf(path)); } }
        bool cover(const QString& path) const {
            const QString key = keyFor(path);
            if (keys.contains(key) || stems.contains(stemKeyOf(path))) return true;
            for (qsizetype end = key.size(); (end = key.lastIndexOf(QLatin1Char('/'), end - 1)) > 0;) if (keys.contains(key.left(end))) return true; // a folder around it
            return false;
        }
    };
    struct Settle {
        QStringList paths{};
        QString filter{};
        bool withStars{};
        Files files;
        QSet<QString> open{};                   // the photos whose marks it waits for
        quint64 read{};                         // what is being read for it, in the service
        bool looking{};                         // and inside the photos
    };
    std::map<int, Settle> settles;              // by number
    int lastSettle{};
    QHash<QString, Files> reserved;             // by owner
    int stalledMs{kStalledMs};
    bool putOff{};                              // the end of the session: it was asked for and got a no, and there is still a reason for one
    int toldBefore{};                           // the last notice before that. Whoever ends the session has had the time to read it
#ifdef Q_OS_WIN
    HWND reasonWindow{};                        // it has the reason why Windows should wait
    QString reasonGiven;
    // Windows asks whether the session may end. Qt's way, commitDataRequest(), switches the mouse and the keys off from the question until
    // Windows says how it went on, and answers a second question by itself. Here, each question gets its own answer at once, and the app
    // stays as it is.
    struct SessionQuestion final : QAbstractNativeEventFilter {
        explicit SessionQuestion(CullingController* owner) : q(owner) {}
        bool nativeEventFilter(const QByteArray& type, void* message, qintptr* answer) override {
            if (type != "windows_generic_MSG") return false;
            const auto* msg = static_cast<const MSG*>(message);
            // A forced end isn't a question: Windows goes on whatever the answer is, and ends a program that takes its time.
            if (msg->message != WM_QUERYENDSESSION || (msg->lParam & ENDSESSION_CRITICAL) || !q->holdSessionEnd()) return false;
            if (answer) *answer = FALSE;
            return true;
        }
        CullingController* const q;
    } question{q};
#endif

    Private(CullingController* owner, SidecarService& writes, Viewer hooks) : q(owner), service(writes), viewer(std::move(hooks)) {
        link->receiver = owner;
        folderPool->setMaxThreadCount(1);
        photoPool->setMaxThreadCount(2);
        keptPool->setMaxThreadCount(1);
        running.start();
        for (QTimer* timer : {&folderTimer, &failureTimer, &lookingTimer, &askTimer, &stallTimer, &passTimer, &checkTimer, &keepTimer, &firstTimer}) timer->setSingleShot(true);
        QObject::connect(&keepTimer, &QTimer::timeout, owner, [this] { keepWaiting(); });
        QObject::connect(&firstTimer, &QTimer::timeout, owner, [this] { goOnWriting(); });
        QObject::connect(&passTimer, &QTimer::timeout, owner, [this] { emit q->passChanged(); });
        folderTimer.setInterval(kFolderMs);
        lookingTimer.setInterval(kLookingMs);
        checkTimer.setInterval(kCheckingMs);
        QObject::connect(&checkTimer, &QTimer::timeout, owner, [this] { emit q->notice(QCoreApplication::translate("Culling", "Checking the photos…"), false); });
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
        checkStop.request_stop();
        for (QThreadPool* pool : {folderPool, photoPool, keptPool}) if (pool->waitForDone(pool == keptPool && keptLate ? 0 : 1000)) delete pool;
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
            if (listing) found->half = listing->halves.value(key);
        }
        return *found;
    }
    // The other photo that has IMG.xmp as its sidecar, or will have it. Not if one of the two has only a sidecar of its own, and not before
    // that is known. Only what shows depends on it: what is written for both is the service's business.
    const Photo* otherHalf(const Photo& photo) const {
        const auto shares = [](const Photo& one) { return one.filesKnown && (one.shared || !one.own); };
        if (photo.half.isEmpty() || !shares(photo)) return nullptr;
        const auto other = photos.constFind(photo.half);
        return other == photos.constEnd() || !shares(*other) ? nullptr : &*other;
    }
    // All that isn't written yet, in the order of the keys, whichever half of a RAW and JPEG pair they were pressed on: both have one
    // sidecar, so the last key wins there. Whoever wants to know what a photo will have asks this, for stars, flags and labels alike.
    std::optional<xmp::Edit> pendingEdit(const Photo& photo) const {
        std::optional<xmp::Edit> all;
        if (waits.isEmpty()) return all;
        const auto add = [&all](const xmp::Edit& edit) { all = sidecar::combined(all.value_or(xmp::Edit{}), edit); };
        const Photo* other = otherHalf(photo);
        const std::vector<Wait> theirs = other ? waits.value(other->path) : std::vector<Wait>();
        auto next = theirs.begin();
        const auto addTheirs = [&](quint64 before) {
            for (; next != theirs.end() && next->order < before; ++next) {
                xmp::Edit edit = next->edit;
                if (photo.own) {                // what its own sidecar says counts more than the shared one
                    if (photo.hasStars) edit.stars.reset();
                    if (photo.hasFlag) edit.flag.reset();
                    if (photo.hasLabel) edit.label.reset();
                }
                if (edit.stars || edit.flag || edit.label) add(edit);
            }
        };
        if (const auto own = waits.constFind(photo.path); own != waits.constEnd())
            for (const Wait& one : *own) {
                addTheirs(one.order);
                add(one.edit);
            }
        addTheirs(lastOrder + 1);
        return all;
    }
    static bool sidecarRates(const Photo& photo) { return photo.hasStars || photo.marks.flag == xmp::Flag::Reject; }
    // What the photo has: the sidecar, else the rating inside.
    static xmp::Marks savedMarks(const Photo& photo) {
        xmp::Marks marks = photo.marks;
        // What isn't certain doesn't show, and each mark stands for itself: stars that differ behind a rejection don't undo it.
        if (photo.starsInDoubt) marks.stars = marks.starsBeforeReject = 0;
        if (photo.flagInDoubt) marks.flag = xmp::Flag::None;
        if (photo.labelInDoubt) { marks.label = xmp::Label::None; marks.labelText.clear(); }
        if (!sidecarRates(photo) && photo.inside) {
            if (*photo.inside > 0) marks.stars = *photo.inside;
            else if (*photo.inside < 0 && !photo.hasFlag) marks.flag = xmp::Flag::Reject;
        }
        return marks;
    }
    // What the user sees: that, with what isn't written yet on top.
    xmp::Marks effective(const Photo& photo) const {
        const xmp::Marks before = savedMarks(photo);
        const auto edit = pendingEdit(photo);
        if (!edit) return before;
        xmp::Marks marks = sidecar::preview(before, *edit);
        // The service looks for the stars that a rejection hid when it writes, and the result has them. Until then, the other half's show
        // if they are known.
        if (edit->flag && !edit->stars && before.flag == xmp::Flag::Reject && marks.flag != xmp::Flag::Reject && marks.stars == 0)
            if (const Photo* other = otherHalf(photo)) { const xmp::Marks theirs = savedMarks(*other); marks.stars = std::max(theirs.stars, theirs.starsBeforeReject); }
        return marks;
    }
    bool isReviewed(const Photo& photo) const {
        const xmp::Marks marks = effective(photo);
        return marks.stars > 0 || marks.flag != xmp::Flag::None;
    }
    void recount(const QString& key, Photo& photo) {
        count(key, photo);
        if (photo.half.isEmpty()) return;
        if (const auto other = photos.find(photo.half); other != photos.end()) count(photo.half, *other); // it shows the same keys
    }
    void count(const QString& key, Photo& photo) {
        judge(key);
        const bool now = listing && listing->rows.contains(key) && isReviewed(photo);
        if (now == photo.counted) return;
        photo.counted = now;
        reviewed += now ? 1 : -1;
    }
    template <typename Marks> void know(Photo& photo, const xmp::Marks& marks, const Marks& said) { // a PhotoMarks or a PhotoResult
        const bool rated = sidecarRates(photo);
        photo.looked = true;
        photo.unreadable = false;
        photo.marks = marks;
        photo.hasStars = said.hasStars;
        photo.hasFlag = said.hasFlag;
        photo.hasLabel = said.hasLabel;
        photo.starsInDoubt = said.starsInDoubt;
        photo.flagInDoubt = said.flagInDoubt;
        photo.labelInDoubt = said.labelInDoubt;
        // What is inside counts again, and perhaps nobody has looked there yet. The grid's rows read it themselves.
        if (rated && !sidecarRates(photo) && !photo.insideKnown) insideAgain.emplace_back(keyFor(photo.path), photo.path);
        const QStringList& files = said.sidecars;
        const QString name = nameOf(photo.path) + QStringLiteral(".xmp");
        photo.filesKnown = true;
        photo.own = std::any_of(files.begin(), files.end(), [&name](const QString& file) { return nameOf(file).compare(name, Qt::CaseInsensitive) == 0; });
        photo.shared = files.size() > (photo.own ? 1 : 0);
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
        if (!said.known) {                      // what was known stays for now
            photo.unreadable = true;
            couldNotRead(photo.path);
            judge(keyFor(said.photo));
            return false;
        }
        const bool news = !(photo.marks == said.marks) || photo.hasStars != said.hasStars || photo.hasFlag != said.hasFlag || photo.hasLabel != said.hasLabel
            || photo.starsInDoubt != said.starsInDoubt || photo.flagInDoubt != said.flagInDoubt || photo.labelInDoubt != said.labelInDoubt;
        know(photo, said.marks, said);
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
    quint64 readAgain(const QStringList& paths, bool changedOnDisk = false, bool strict = false) {
        if (paths.isEmpty()) return 0;
        const quint64 id = service.read(paths, strict);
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
                const QString key = one.key();
                MetadataKeyCache::instance().invalidate(key);
                one = unread.erase(one);
                judge(key);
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
        lookInside(std::exchange(insideAgain, {}));
        if (id == asking) { asking = 0; planAsking(); }
        if (stale) emit q->ratingsStale();
        announce();
        continueSearch();
    }
    void insideRead(const std::vector<InsideRow>& rows) {
        for (const InsideRow& row : rows) {
            const auto photo = photos.find(row.key);
            if (photo == photos.end()) continue;
            photo->insideKnown = photo->insideSeen = true;
            photo->insideFailed = row.own == OwnStars::Unreadable;
            photo->inside = row.rating;
            photo->insideSure = row.sure;
            recount(row.key, *photo);
        }
        announce();
        continueSearch();
    }
    // The photos on screen and the open one's other half go first. The others end with their folder, and many of them wait behind the rows
    // on screen.
    void lookInside(std::vector<std::pair<QString, QString>> wanted) {
        const auto shown = photos.constFind(shownKey);
        const Photo* other = shown == photos.constEnd() ? nullptr : otherHalf(*shown);
        const auto rest = std::stable_partition(wanted.begin(), wanted.end(), [&](const auto& one) { return one.first == shownKey || together.contains(one.first) || (other && one.second == other->path); });
        const std::vector<std::pair<QString, QString>> others(rest, wanted.end());
        wanted.erase(rest, wanted.end());
        look(wanted, MetaPass::Window, {});
        look(others, others.size() > std::size_t(kFewPhotos) ? MetaPass::Folder : MetaPass::Window, folder ? folder->stop.get_token() : std::stop_token());
    }
    void look(const std::vector<std::pair<QString, QString>>& wanted, MetaPass pass, const std::stop_token& stop) {
        if (wanted.empty() || queueClosed) return;
        photoPool->start([this, link = link, wanted, pass, stop] {
            auto rows = readInside(wanted, pass, stop);
            if (stop.stop_requested()) return;      // what wasn't read isn't known. The next list of the folder has it read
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
        const std::shared_ptr<Folder> before = folder;
        if (before) before->leave = true;
        fileCount = files.size();
        firstFile = files.empty() ? fs::path() : files.front();
        middleFile = files.empty() ? fs::path() : files[files.size() / 2];
        lastFile = files.empty() ? fs::path() : files.back();
        sidecarsDone = insideDone = false;
        // The files may be others now. What was read counts until it is read again, but the grid's own reading is newer.
        for (Photo& photo : photos) photo.insideKnown = false;
        std::vector<std::pair<QString, QString>> onScreen;
        QSet<QString> seen = together;
        seen.insert(shownKey);
        for (const QString& key : std::as_const(seen))
            if (const auto photo = photos.constFind(key); photo != photos.constEnd()) onScreen.emplace_back(key, photo->path);
        lookInside(std::move(onScreen));
        folder = std::make_shared<Folder>();
        folder->id = folder->first = ++lastFolder;
        folder->files = files;
        folder->engaged = engaged;
        if (before) {
            folder->first = before->first;
            folder->pass = before->pass;
            folder->before = before;
            folder->stop = before->stop;        // whoever leaves the folder ends both
        }
        const QString current = viewer.current();
        if (!filter.isEmpty() && !listing) tellPass(0);
        folderPool->start([this, link = link, folder = folder, read = service.reader(folder->pass), current] { readFolder(this, link, *folder, folder, read, current); });
    }
    void leaveFolder() {
        photos.removeIf([this](QHash<QString, Photo>::iterator photo) { return photo.key() != shownKey && !together.contains(photo.key()) && !waits.contains(photo->path); });
        for (Photo& photo : photos) photo.counted = false;
        if (folder) folder->stop.request_stop();
        folder.reset();
        listing.reset();
        sidecarsDone = insideDone = false;
        fileCount = 0;
        firstFile = middleFile = lastFile = fs::path();
        reviewed = 0;
        engaged = false;
        kept.clear();
        judgeAll();
        endSearch();
        announce();
    }
    // The folder's worker. `d` is only passed on: it may be gone, and then post() does nothing.
    static void readFolder(Private* d, const std::shared_ptr<Link>& link, Folder& work, const std::shared_ptr<Folder>& folder,
                           const SidecarService::Reader& read, const QString& current) {
        const std::stop_token stop = work.stop.get_token();
        if (work.leave) return;                 // the next one is waiting already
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
        findHalves(*listing, stop);
        if (stop.stop_requested()) return;
        work.listing = listing;
        work.insideDone.assign(listing->keys.size(), 0);
        work.looked = work.read = work.insideDone;
        std::shared_ptr<Folder> earlier = std::move(work.before); // its job has ended, because there is one thread
        while (earlier && !earlier->listing) earlier = std::shared_ptr<Folder>(earlier->before); // that one never began
        if (earlier) {
            for (std::size_t row = 0; row < listing->keys.size(); ++row)
                if (const int old = earlier->listing->rows.value(listing->keys[row], -1); old >= 0) { work.read[row] = earlier->read[std::size_t(old)]; work.looked[row] = earlier->looked[std::size_t(old)]; }
            work.portion = earlier->portion;
            earlier.reset();
        }
        const int first = std::max(0, listing->rows.value(keyFor(current), 0));
        int at = first;
        post(link, [d, id = work.id, listing = std::shared_ptr<const Listing>(listing)] { d->listed(id, listing); });

        // First the photos that nobody has read yet, and then their headers. What was read before the change shows meanwhile, and is looked at
        // again after that: of what hasn't changed on the disk only the size and the times.
        std::vector<char> done = work.read, known = work.read;
        if (std::find(known.begin(), known.end(), 1) == known.end()) known.clear();
        for (;; work.portion = std::min(work.portion * 2, kReadMost)) {
            std::vector<int> rows = takeRows(work, done, work.portion, at);
            if (rows.empty() && !known.empty()) {
                if (work.engaged) {
                    post(link, [d, id = work.id] { if (d->isCurrent(id)) { d->sidecarsDone = true; d->judgeAll(); emit d->q->progressChanged(); } });
                    std::vector<char> seen = work.looked;
                    if (!readHeaders(d, link, work, seen, first)) return;
                }
                for (std::size_t row = 0; row < done.size(); ++row) done[row] = !known[row];
                known.clear();
                at = first;
                rows = takeRows(work, done, work.portion, at);
            }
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
            for (std::size_t i = 0; i < rows.size(); ++i) {
                work.read[std::size_t(rows[i])] = 1;
                if (marks[i].rating()) work.looked[std::size_t(rows[i])] = work.insideDone[std::size_t(rows[i])] = 1;
            }
            post(link, [d, id = work.id, before, marks = std::move(marks)] { d->folderRead(id, before, marks); });
            if (work.leave) return;
        }
        work.portion = kReadFirst;
        post(link, [d, folder] { d->folderDone(folder); });
    }
    // Of the photos that aren't `done`. False if somebody ended it.
    static bool readHeaders(Private* d, const std::shared_ptr<Link>& link, Folder& work, std::vector<char>& done, int at) {
        const std::stop_token stop = work.stop.get_token();
        for (;;) {
            const std::vector<int> rows = takeRows(work, done, kInsideBatch, at);
            if (rows.empty()) return true;
            std::vector<std::pair<QString, QString>> wanted;
            for (const int row : rows) wanted.emplace_back(work.listing->keys[std::size_t(row)], work.listing->paths[std::size_t(row)]);
            auto found = readInside(wanted, MetaPass::Folder, stop);
            if (stop.stop_requested()) return false;
            for (const int row : rows) work.looked[std::size_t(row)] = work.insideDone[std::size_t(row)] = 1;
            post(link, [d, id = work.id, found = std::move(found)] { if (d->folder && id >= d->folder->first) d->insideRead(found); });
            if (work.leave) return false;
        }
    }
    static void readFolderInside(Private* d, const std::shared_ptr<Link>& link, Folder& work) {
        if (!readHeaders(d, link, work, work.insideDone, 0)) return;
        post(link, [d, id = work.id] {
            if (!d->isCurrent(id)) return;
            d->insideDone = true;
            d->judgeAll();
            emit d->q->progressChanged();
            d->continueSearch();
        });
    }
    bool isCurrent(quint64 id) const { return folder && folder->id == id; }
    void listed(quint64 id, const std::shared_ptr<const Listing>& now) {
        if (!isCurrent(id)) return;
        listing = now;
        if (search) search->at = 0;
        for (auto photo = photos.begin(); photo != photos.end(); ++photo) photo->half = listing->halves.value(photo.key());
        for (auto photo = photos.begin(); photo != photos.end(); ++photo) recount(photo.key(), photo.value());
        judgeAll();
        emit q->progressChanged();
        continueSearch();
    }
    void folderRead(quint64 id, quint64 at, const std::vector<sidecar::PhotoMarks>& marks) {
        if (!folder || id < folder->first) return; // the last portion of the reading before this one counts, or nobody would read it again
        bool stale = false;
        for (const auto& said : marks) stale = takeRow(said, at, false) || stale;
        if (stale) emit q->ratingsStale();
        announce();
        continueSearch();
    }
    void folderDone(const std::shared_ptr<Folder>& done) {
        if (!isCurrent(done->id)) return;
        sidecarsDone = true;
        judgeAll();
        if (engaged) startInside();
        else if (reviewed > 0) engage();        // it was culled before, so its progress is of interest
        emit q->progressChanged();
        continueSearch();
    }
    // Culling has begun here. Only now is it worth reading the header of every photo, for ratings that a camera or a program wrote there.
    void engage() {
        if (engaged) return;
        engaged = true;
        if (folder) folder->engaged = true;
        if (sidecarsDone) startInside();
        emit q->progressChanged();
    }
    // C2B: a filter needs the marks of the whole folder, now and not after the first photo has shown for a while.
    void readForFilter() {
        if (filter.isEmpty()) return;
        if (filter != QLatin1String("tagged")) engage();
        if (folderTimer.isActive()) startFolder();
    }
    void startInside() {
        folderPool->start([this, link = link, folder = folder] { readFolderInside(this, link, *folder); });
    }

    // ---- writing
    void hold(const QStringList& paths, const std::vector<int>& groups, const xmp::Edit& edit, const Kinds& kinds) {
        // Another key for the same selection changes what is still here, as the service does with a single photo's. Only what has gone
        // already follows once more.
        const quint64 order = ++lastOrder;
        const auto lineOf = [&](const QString& path) { return store ? std::vector<Line>{{order, edit, given.at, given.seen, given.before.value(path), given.clock}} : std::vector<Line>(); };
        std::vector<std::pair<qsizetype, qsizetype>> here;
        if (!held.empty() && paths == lastPaths) {
            for (Held& one : held) {
                if (one.command != lastCommand) continue;
                one.edit = sidecar::combined(one.edit, edit);
                one.mark = lastMark;
                one.kinds |= kinds;
                one.order = order;
                for (qsizetype i = one.at; i < one.photos.size(); ++i) {
                    Wait& last = waits[one.photos[i]].back(); // no later command has one
                    last.edit = one.edit;
                    last.order = order;
                    append(last.lines, lineOf(one.photos[i]));
                }
                here.emplace_back(one.from + one.at, one.from + one.photos.size());
            }
            std::sort(here.begin(), here.end());
        } else {
            ++lastCommand;
            lastPaths = paths;
        }
        here.emplace_back(paths.size(), paths.size());
        qsizetype next = 0;
        for (const auto& [begin, end] : here) {
            if (next < begin) {
                held.push_back({++lastHeld, lastCommand, lastMark, next, 0, paths.mid(next, begin - next), {groups.begin() + next, groups.begin() + begin}, edit, kinds, order});
                for (const QString& path : std::as_const(held.back().photos)) waits[path].push_back({order, lastHeld, 0, edit, lineOf(path), running.elapsed()});
                heldPhotos += begin - next;
            }
            next = end;
        }
        if (store && (!keepTimer.isActive() || keepTimer.remainingTime() > kKeepAfterMs)) keepTimer.start(kKeepAfterMs); // it may be set for something that has more time
    }
    // Photos that can share a sidecar stand together, so that one write has them: a rejection keeps the stars that only one of them has
    // inside. They don't in a selection that is sorted by type.
    void holdTogether(QStringList paths, const xmp::Edit& edit, const Kinds& kinds) {
        if (paths.isEmpty()) return;
        std::vector<int> groups(std::size_t(paths.size()));
        QHash<QString, int> known;
        known.reserve(paths.size());
        for (qsizetype i = 0; i < paths.size() && paths.size() > 1; ++i) {
            const QString stem = stemOf(paths[i]);
            const auto same = known.constFind(stem);
            groups[std::size_t(i)] = same == known.constEnd() ? int(known.size()) : *same;
            if (same == known.constEnd()) known.insert(stem, groups[std::size_t(i)]);
        }
        if (paths.size() > 1 && known.size() < paths.size()) {
            std::vector<qsizetype> order(groups.size());
            std::iota(order.begin(), order.end(), qsizetype(0));
            std::stable_sort(order.begin(), order.end(), [&groups](qsizetype a, qsizetype b) { return groups[std::size_t(a)] < groups[std::size_t(b)]; });
            QStringList sorted;
            sorted.reserve(paths.size());
            for (const qsizetype i : order) sorted << paths[i];
            paths = std::move(sorted);
            std::sort(groups.begin(), groups.end());
        }
        hold(paths, groups, edit, kinds);
    }
    template <typename Which> Wait drop(const QString& path, Which which) { // what it dropped, as one
        Wait gone;
        const auto edits = waits.find(path);
        if (edits == waits.end()) return gone;
        for (const Wait& one : *edits) {
            if (!which(one)) continue;
            const xmp::Edit all = sidecar::combined(gone.edit, one.edit);
            append(gone.lines, one.lines);
            gone = {one.order, one.held, one.sent, all, std::move(gone.lines), one.since};
        }
        std::erase_if(*edits, which);
        if (edits->empty()) waits.erase(edits);
        return gone;
    }
    static One lostOf(const QString& key, const QString& path, quint64 mark, int asked, const Wait& was) {
        return {key, path, -1, mark, asked, {}, was.lines};
    }
    // These marks won't be written, so the photos show what they had.
    void takeBack(const Held& one, Code code, const QString& why, const QString& help) {
        for (qsizetype i = one.at; i < one.photos.size(); ++i) {
            const QString& path = one.photos[i];
            const QString key = keyFor(path);
            const Wait was = drop(path, [id = one.id](const Wait& wait) { return wait.held == id; });
            fail(lostOf(key, path, one.mark, one.kinds.asked, was), code, why, help);
            recount(key, entry(key, path));
        }
        heldPhotos -= one.photos.size() - one.at;
    }
    void giveUp(quint64 command, Code code, const QString& why, const QString& help) {
        std::vector<Held> rest;
        const auto from = std::stable_partition(held.begin(), held.end(), [command](const Held& one) { return one.command != command; });
        std::move(from, held.end(), std::back_inserter(rest));
        held.erase(from, held.end());
        for (const Held& one : rest) takeBack(one, code, why, help);
    }
    // The app closes. The service gets all that is still here, in the order of the marks, and writes for as long as it may.
    void handOverAll() {
        fold();
        keepUnsaved(true);                      // first: nobody knows how long the system lets the app go on
        fileFirst = 0;
        portion = std::max(portion, pace.most);
        handOver(true);
    }
    // A photo that was marked several times is written once, with all of it, where its last mark stands. Not if a photo that can share its
    // sidecar was marked in between: there, the last key wins.
    void fold() {
        if (std::all_of(held.begin(), held.end(), [this](const Held& one) { return one.command == held.front().command; })) return;
        struct Step { const Held* from{}; QString path{}, stem{}; xmp::Edit edit{}; Kinds kinds{}; bool over{}; };
        std::vector<Step> steps;
        steps.reserve(std::size_t(heldPhotos));
        QHash<QString, std::size_t> last;       // by what can share a sidecar
        for (const Held& one : held) {
            for (qsizetype i = one.at; i < one.photos.size(); ++i) {
                Step now{&one, one.photos[i], stemOf(one.photos[i]), one.edit, one.kinds};
                if (const auto before = last.constFind(now.stem); before != last.constEnd() && steps[*before].path == now.path) {
                    Step& earlier = steps[*before];
                    now.edit = sidecar::combined(earlier.edit, now.edit);
                    now.kinds |= earlier.kinds;
                    earlier.over = true;
                    std::vector<Line> lines = drop(now.path, [id = earlier.from->id](const Wait& wait) { return wait.held == id; }).lines;
                    for (Wait& wait : waits[now.path]) if (wait.held == one.id) { append(lines, wait.lines); wait.lines = std::move(lines); break; }
                }
                last.insert(now.stem, steps.size());
                steps.push_back(std::move(now));
            }
        }
        std::deque<Held> left;
        const Step* before = nullptr;
        heldPhotos = 0;
        for (const Step& step : steps) {
            if (step.over) continue;
            const bool follows = before && before->from == step.from && isSame(before->edit, step.edit);
            if (!follows) left.push_back({++lastHeld, step.from->command, step.from->mark, 0, 0, {}, {}, step.edit, step.kinds, step.from->order});
            Held& now = left.back();
            now.kinds |= step.kinds;
            now.groups.push_back(!follows ? 0 : now.groups.back() + (before->stem == step.stem ? 0 : 1));
            now.photos << step.path;
            ++heldPhotos;
            for (Wait& wait : waits[step.path]) if (wait.held == step.from->id) { wait.held = now.id; wait.edit = now.edit; }
            before = &step;
        }
        held = std::move(left);
        lastPaths.clear();                      // what is here isn't in the order of the last command any more
    }
    static bool isSame(const xmp::Edit& a, const xmp::Edit& b) { return a.stars == b.stars && a.flag == b.flag && a.label == b.label && a.starsUnknown == b.starsUnknown; }
    QString stemOf(const QString& path) const {
        const int row = listing ? listing->rows.value(keyFor(path), -1) : -1;
        return row < 0 ? stemKeyOf(path) : listing->stemOf[std::size_t(row)];
    }
    // Gives the service as much as it should have, or `all` if the app closes. Each write that ends calls it again.
    void handOver(bool all = false) {
        if (queueClosed || (probing && !all)) return;
        qsizetype open = 0;
        for (const auto& write : std::as_const(sent)) open += write.weight;
        const bool before = std::exchange(handing, true);
        while (!held.empty()) {
            Held& next = held.front();
            if (!all && fileFirst > 0 && next.order > keptUpTo) break; // the file doesn't have its last mark yet
            qsizetype end = std::min(next.at + portion, next.photos.size());
            const int weight = int(end - next.at);
            if (!all && open > 0 && open + weight > qsizetype(kAhead) * portion) break;
            while (end < next.photos.size() && next.groups[std::size_t(end)] == next.groups[std::size_t(end - 1)]) ++end; // a RAW file and its JPEG
            const QStringList photos = next.photos.mid(next.at, end - next.at);
            const quint64 id = service.write(photos, next.edit);
            if (id == 0 && (all || open > 0)) break; // there is room when one of them has ended
            if (id == 0) {
                const Held one = std::move(next);
                held.pop_front();
                takeBack(one, Code::Cancelled, {}, tooMany());
                continue;
            }
            for (const QString& path : photos)
                for (Wait& one : waits[path]) if (one.held == next.id) { one.held = 0; one.sent = id; }
            if (open == 0) writing.start();
            open += weight;
            heldPhotos -= photos.size();
            Kinds kinds = sent.value(id).kinds; // the service may have joined it with the one before
            kinds |= next.kinds;
            sent[id] = {next.command, next.mark, kinds, weight};
            next.at = end;
            if (end == next.photos.size()) held.pop_front();
        }
        handing = before;
    }
    static QString tooMany() { return QCoreApplication::translate("Culling", "Too many changes are waiting to be saved. Try again in a moment."); }
    // A portion of these photos took so long.
    void learn(qsizetype count, qint64 ms) {
        if (count < pace.least) return;         // a few photos say little: most of it is the wait for the next key
        const qint64 fits = qint64(pace.ms) * count / std::max<qint64>(ms, 1);
        portion = int(std::clamp<qint64>(fits, pace.least, std::min(pace.most, portion * 2)));
    }
    // Nothing of a portion could be read. If its folder can't be listed, as when the drive is gone, the rest of the command would only
    // wait for the same. Single sidecars that can't be read are no reason to give up, and the service doesn't tell the two apart.
    void probe(quint64 command, const QString& photo, const QString& why) {
        probing = true;
        photoPool->start([this, link = link, folder = QFileInfo(photo).path(), command, why] {
            std::error_code error;
            const fs::directory_iterator first(detail::systemPath(directory_scan::nativePath(folder)), error); // as the helper lists it
            post(link, [this, command, why, listed = !error] {
                probing = false;
                if (!listed) giveUp(command, Code::Unreadable, why, {});
                handOver();
                announce();
                written(listed);
            });
        }, 1);
    }
    // After every change of what is being written. `sign`: the drive works.
    void written(bool sign) {
        goOnSettling();
        emit q->unsavedChanged();
        watchWrites(sign);
        if (sent.isEmpty() && untold()) failureTimer.start(kFailureMs);
        followSaving();
    }
    void finished(const sidecar::WriteResult& result) {
        const Sent done = sent.take(result.id);
        const qint64 took = writing.isValid() ? writing.restart() : 0;
        const quint64 now = ++link->clock;
        QStringList again;
        QSet<QString> saved, files;
        Wait wrote;                             // the same for all its photos
        const qint64 clock = QDateTime::currentMSecsSinceEpoch();
        bool late = false, less = false;
        const auto goOnWith = [&](const Photo& photo) { if (const auto later = waits.find(photo.path); later != waits.end()) for (Wait& one : *later) goOn(one.lines, wrote.edit, photo.marks); };
        const auto keep = [this](Told& about, const QString& key, const sidecar::PhotoResult& one) {
            about.photos.push_back({key, one.photo});
            about.kept << nameOf(one.detail);
            tellSoon();
        };
        for (const auto& one : result.photos) {
            const QString key = keyFor(one.photo);
            Photo& photo = entry(key, one.photo);
            photo.settled = now;
            const bool landed = sidecar::landed(one.code) && one.marks;
            const Wait was = drop(photo.path, [id = result.id](const Wait& wait) { return wait.sent == id; });
            if (was.order > 0) wrote = was;
            if (landed) {
                know(photo, *one.marks, one);
                goOnWith(photo);
                late = late || std::any_of(was.lines.begin(), was.lines.end(), [clock](const Line& line) { return clock - line.at > kept_marks::kLateMs; });
                less = less || filing || (keptMore && was.order > 0 && was.order <= keptUpTo);
                saved.insert(key);
                const bool otherHalf = std::any_of(one.sidecars.begin(), one.sidecars.end(), [&files](const QString& file) { return files.contains(file); });
                for (const QString& file : one.sidecars) files.insert(file);
                unread.remove(key);
                if (one.code == Code::WrittenOverEdit) keep(over, key, one);
                if (one.code == Code::WrittenNotChecked) keep(unchecked, key, one);
                if (one.starsUnread && !otherHalf) { noStars.photos.push_back({key, one.photo}); tellSoon(); } // a pair is one photo
            } else {
                if (one.code != Code::Missing && one.code != Code::BadPath && one.code != Code::Cancelled) again << photo.path;
                if ((one.code != Code::Cancelled || queueClosed) && !sidecar::landed(one.code))
                    fail(lostOf(key, one.photo, done.mark, done.kinds.asked, was), one.code, result.why, one.help);
            }
            recount(key, photo);
        }
        QHash<QString, SeenFile> halves;
        for (const auto& half : result.halves) {
            const QString key = keyFor(half.photo);
            Photo& photo = entry(key, half.photo);
            if (!half.known) { again << photo.path; continue; }
            photo.settled = now;
            know(photo, half.marks, half);
            unread.remove(key);
            // It has the mark as well, unless it has a sidecar of its own that this write left alone.
            if (std::all_of(half.sidecars.begin(), half.sidecars.end(), [&files](const QString& file) { return files.contains(file); })) {
                saved.insert(key);
                goOnWith(photo);
                if (!wrote.lines.empty()) halves.insert(key, wrote.lines.back().seen.find(photo.path));
            }
            recount(key, photo);
        }
        if (!halves.isEmpty()) endKept(halves, wrote.edit, wrote.lines.back().at);
        if (late) keptPool->start([store = store, clock] { store->noteLate(clock); });
        if (less && store) {
            keptLess = true;
            if (!keepTimer.isActive()) keepTimer.start(kKeepAfterMs);
        }
        if (!saved.isEmpty()) {
            learn(result.photos.size(), took);
            makeUpFor(saved, done.mark, done.kinds.makesUp, wrote.edit);
        }
        // All photos of it failed for the same reason, and the service wouldn't have tried the rest of the command either, if it had it all.
        const auto& last = result.photos;
        const auto allAre = [&last](Code code) { return !last.empty() && std::all_of(last.begin(), last.end(), [code](const sidecar::PhotoResult& one) { return one.code == code && one.help.isEmpty(); }); };
        const bool noHelper = allAre(Code::WorkerFailed), unreadable = allAre(Code::Unreadable);
        if (noHelper || allAre(Code::Unrecorded)) giveUp(done.command, last.front().code, result.why, {});
        else if (unreadable && !probing && std::any_of(held.begin(), held.end(), [&done](const Held& one) { return one.command == done.command; }))
            probe(done.command, last.front().photo, result.why);
        handOver();
        // The marks are saved, and the drive isn't well. The service says it once for each folder, so it stays until it has been read.
        if (!result.note.isEmpty()) emit q->notice(result.note, true, true);
        readAgain(again);
        lookInside(std::exchange(insideAgain, {}));
        if (!saved.isEmpty() || !result.halves.empty()) emit q->ratingsStale();
        written(!noHelper && !unreadable);      // neither is a sign of a drive that works
        // pendingChanged() follows at once and tells the views.
    }
    // What is saved now makes up for an older mark of the same kind that was lost. Nobody has to do anything about that one any more.
    void makeUpFor(const QSet<QString>& saved, quint64 mark, int makesUp, const xmp::Edit& wrote) {
        const auto from = [&](Told& part) {
            for (One& one : part.photos) {
                if (one.mark == mark || !saved.contains(one.key)) continue;
                keptStale = keptStale || !one.lines.empty();
                if (one.mark > mark) {          // it was refused before the older one was written
                    if (const auto photo = photos.constFind(one.key); photo != photos.constEnd()) goOn(one.lines, wrote, photo->marks);
                    continue;
                }
                one.lost &= ~makesUp;
                for (Line& line : one.lines) line.edit = kept_marks::leftOf(line.edit, wrote); // more than that: stars that were lost would end a rejection
            }
            return std::erase_if(part.photos, [](const One& one) { return one.lost == 0; }) > 0;
        };
        from(failure);
        bool news = false;
        for (Told& part : told) if (part.about == About::Lost) news = from(part) || news;
        if (!news) return;
        emit q->lostChanged();
        followEnd();
    }
    bool stillLost(int id) const { return std::any_of(told.begin(), told.end(), [id](const Told& one) { return one.about == About::Lost && one.id >= id && !one.photos.empty(); }); }
    // A write began, or one finished: `progress`.
    void watchWrites(bool progress) {
        const bool open = service.writesPending() || !held.empty();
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
        followEnd();
        if (!saving && keptStale && !queueClosed) keepUnsaved();
        emit q->savingChanged();
    }
    // The end of the session was put off. When all is saved, the reason goes. Marks that failed meanwhile are told of in a notice that stands
    // behind the screen of Windows, so they are the next reason, until the person has closed the notice or has marked the photos again.
    void followEnd() {
        if (!putOff || saving) return;
        if (!queueClosed && stillLost(toldBefore + 1)) return giveReason();
        putOff = false;
#ifdef Q_OS_WIN
        if (const HWND window = std::exchange(reasonWindow, nullptr)) ShutdownBlockReasonDestroy(window);
#endif
    }
    // What Windows shows beside the app's name.
    void giveReason() {
#ifdef Q_OS_WIN
        const QString reason = saving ? QCoreApplication::translate("Culling", "Saving your marks…") : QCoreApplication::translate("Culling", "Some ratings couldn't be saved");
        if (reasonWindow && reason == reasonGiven) return;
        if (reasonWindow) ShutdownBlockReasonDestroy(reasonWindow); // it isn't documented that a second reason replaces the first
        for (const QWindow* top : QGuiApplication::topLevelWindows()) {
            if (reasonWindow) break;
            if (top->isVisible() && !top->transientParent()) reasonWindow = reinterpret_cast<HWND>(top->winId());
        }
        if (!reasonWindow) return;
        reasonGiven = reason;
        if (!ShutdownBlockReasonCreate(reasonWindow, reinterpret_cast<const wchar_t*>(reason.utf16()))) reasonWindow = nullptr;
#endif
    }
    // ---- MARKS-AT-FORCED-EXIT
    static kept_marks::Before whatItSaid(const Photo& photo) { // now, in its sidecars and inside. Nothing where that isn't certain
        kept_marks::Before before;
        if (photo.insideKnown && photo.insideSure) before.inside = photo.inside ? int(*photo.inside) : kept_marks::kNoRating;
        if (!photo.looked || photo.unreadable) return before;
        if (!photo.starsInDoubt) before.stars = std::max(photo.marks.stars, photo.marks.starsBeforeReject);
        if (!photo.flagInDoubt) before.flag = photo.marks.flag;
        if (!photo.labelInDoubt) before.label = photo.marks.labelText;
        return before;
    }
    // All that isn't saved: what waits, and what was lost and may still be of interest to the person. toKeep() does the rest, which takes
    // longer with many photos.
    std::vector<Open> unsavedMarks() const {
        std::vector<Open> all;
        all.reserve(std::size_t(waits.size()));
        const auto add = [&all](const QString& path, const QString& seenAs, const std::vector<Line>& lines) {
            for (const Line& line : lines) if (!isNothing(line.edit)) all.push_back({path, seenAs, line});
        };
        for (auto photo = waits.constBegin(); photo != waits.constEnd(); ++photo) for (const Wait& one : *photo) add(photo.key(), photo.key(), one.lines);
        const auto addLost = [&add](const Told& part) { for (const One& one : part.photos) add(one.now.isEmpty() ? one.path : one.now, one.path, one.lines); };
        addLost(failure);
        for (const Told& part : told) if (part.about == About::Lost) addLost(part);
        return all;
    }
    // These photos have been marked again, so older kept marks end. What is kept follows when the saving ends, or the app.
    void endKept(const QHash<QString, SeenFile>& marked, const xmp::Edit& edit, qint64 at) {
        if (!keptBefore) { early.push_back({marked, edit, at}); return; }
        if (std::none_of(marked.keyBegin(), marked.keyEnd(), [this](const QString& key) { return keptKeys.contains(key); })) return;
        kept_marks::Found left = *keptBefore;
        if (!kept_marks::endOlder(left.marks, marked, edit, at)) return;
        offer(std::move(left));
        keptMore = keptStale = true;
    }
    // Brings the file up to date, one save at a time: what is asked for meanwhile follows as one. When the app closes, it waits for that: all
    // such waits share kKeepMs, and a drive that hangs is waited for once.
    void keepUnsaved(bool closing = false) {
        if (!store) return;
        if (filing && !closing) { fileAgain = true; return; }
        keptStale = !waits.isEmpty();           // these will be saved, or fail
        auto now = unsavedMarks();
        if (now.empty() && !keptMore) return;   // nearly always
        keptMore = !now.empty();
        keptLess = false;
        // A later key for the same photos starts anew, or they would wait for a later save with every key. Many photos stay one command:
        // several times as many would soon be more than the line takes.
        if (heldPhotos <= kManyMarked) lastPaths.clear();
        filing = true;
        filingAt = running.elapsed();
        const auto done = std::make_shared<std::promise<void>>();
        auto written = done->get_future();
        keptPool->start([this, link = link, store = store, before = keptBefore, early = early, now = std::move(now), waiting = !closing && keptStale, order = lastOrder, done] {
            QElapsedTimer took;
            took.start();
            kept_marks::Found found;            // if nobody here has heard of it yet
            if (!before) found = store->found();
            for (const Ended& one : early) kept_marks::endOlder(found.marks, one.photos, one.edit, one.at);
            const qint64 had = qint64(now.size() + (before ? before->marks : found.marks).size());
            const bool good = store->save(before ? before.get() : &found, toKeep(now), waiting);
            done->set_value();
            post(link, [this, good, order, had, ms = took.elapsed()] { filed(good, order, ms, had); });
        });
        if (!closing) return;
        QElapsedTimer waited;
        waited.start();
        keptLate = written.wait_for(std::chrono::milliseconds(keptLate ? 0 : keepLeft)) != std::future_status::ready;
        keepLeft = std::max<qint64>(0, keepLeft - waited.elapsed());
    }
    void filed(bool good, quint64 order, qint64 ms, qint64 had) {
        filing = false;
        keptRefused = !good;
        filedAt = running.elapsed();
        if (good) { keptUpTo = order; keepTook = ms; keepHad = had; emit q->unsavedChanged(); }
        else keptMore = keptStale = true;
        const bool all = !good || fileFirst <= keptUpTo;
        if (!all) {                             // some are in the file now, and the later ones get their time from here
            if (!held.empty() && held.front().order <= keptUpTo) firstFrom = filedAt;
            firstTimer.start(int(std::max<qint64>(1, std::min<qint64>(fileFirstMs(), firstFrom + kFileFirstMostMs - filedAt))));
        }
        goOnWriting(all);
        if (std::exchange(fileAgain, false) && !queueClosed) keepUnsaved(); else keepWaiting();
    }
    // How long the file rests before it is written for marks that have waited long enough. That follows what the next save will have: after one
    // with very many marks, a few new ones are soon in the file again. A small save says little about a large one, because most of its time
    // goes to the file itself, so each mark counts as no more than kMarksPerMs allows.
    qint64 restMs() const {
        if (keptRefused) return kKeepAgainMs;
        qint64 next = waits.size() + qint64(failure.photos.size()) + (keptBefore ? qint64(keptBefore->marks.size()) : 0);
        for (const Told& part : told) if (part.about == About::Lost) next += qint64(part.photos.size());
        qint64 ms = next / kMarksPerMs;
        if (keepHad > 0) ms = std::min(keepTook * next / keepHad, keepTook + ms);
        return std::clamp<qint64>(kKeepShare * ms, kKeepAfterMs, kKeepMostMs);
    }
    // Writes the file when a mark has waited long enough, or when something has to go from it, and else looks again when that will be so. A
    // mark that is saved in time never gets there.
    void keepWaiting() {
        if (!store || filing || queueClosed) return;
        const qint64 now = running.elapsed(), rested = now - filedAt;
        std::optional<qint64> due;
        if (fileFirst > 0) due = std::clamp<qint64>(keepTook, kKeepAfterMs, kKeepMostMs) - rested; // it may have rested long enough, or a key is held
        else {
            std::optional<qint64> since;
            if (lastOrder > keptUpTo) for (const auto& edits : std::as_const(waits)) for (const Wait& one : edits) if (one.order > keptUpTo) since = std::min(since.value_or(one.since), one.since);
            if (since) due = std::max(*since + kKeepAfterMs - now, restMs() - rested);
            if (keptLess && keptMore) due = std::min(due.value_or(kKeepAgainMs), std::max<qint64>(kKeepLessMs, restMs()) - rested);
        }
        if (!due) return;                       // the next mark starts the timer
        if (*due > 0) keepTimer.start(int(*due)); else keepUnsaved();
    }
    // How long a mark waits for the file. A save with very many marks takes seconds, and before it the file rests for as long.
    int fileFirstMs() const { return int(std::min<qint64>(kFileFirstMostMs, kFileFirstMs + std::max<qint64>(2 * keepTook, waits.size() / kMarksPerMs))); }
    // The marks that were just given wait here until the file has them.
    void fileBeforeWriting() {
        if (keptRefused || (filing && running.elapsed() - filingAt > fileFirstMs())) return; // it doesn't work now, and the marks are more important
        if (fileFirst == 0) {
            firstFrom = running.elapsed();
            firstTimer.start(fileFirstMs());
        }
        fileFirst = lastOrder;
        keepWaiting();
    }
    // What the file has by now, or everything.
    void goOnWriting(bool all = true) {
        if (all) firstTimer.stop();
        if (fileFirst == 0 || queueClosed) return;
        if (all) fileFirst = 0;
        handOver();
        announce();
        written(false);
    }
    // Whether the file may have an earlier mark for one of these photos, or for another one with the same sidecar. It rather says so once too
    // often: that costs one save of the file.
    bool isMarkedAgain(const QStringList& paths) {
        if (waits.isEmpty() && !filing && !keptMore) { recent.clear(); recentMany = false; } // there is none
        const bool many = paths.size() > kManyMarked;
        const bool old = keptBefore && !keptBefore->marks.empty(); // and those are in it too
        bool again = recentMany || (many && (old || !recent.isEmpty()));
        QStringList stems;
        if (!many) for (const QString& path : paths) { stems << stemOf(path); again = again || recent.contains(stems.last()) || keptStems.contains(stems.last()); }
        for (const QString& stem : std::as_const(stems)) recent.insert(stem);
        recentMany = recentMany || many;
        return again && (filing || keptMore || old);
    }
    static bool isOne(const kept_marks::Found& found) { // stars, a flag or a label, for one photo
        const auto& first = found.marks.front();
        return std::all_of(found.marks.begin(), found.marks.end(), [&first](const kept_marks::Mark& mark) {
            return mark.photo == first.photo && int(mark.edit.stars.has_value()) + int(mark.edit.flag.has_value()) + int(mark.edit.label.has_value()) == 1
                && mark.edit.stars.has_value() == first.edit.stars.has_value() && mark.edit.label.has_value() == first.edit.label.has_value();
        });
    }
    static QString wordsFor(const kept_marks::Found& found) {
        QSet<QString> photos, folders;
        for (const auto& mark : found.marks) { photos.insert(mark.photo); folders.insert(QFileInfo(mark.photo).path()); }
        const auto& first = found.marks.front();
        const bool one = isOne(found);
        const QString number = QStringLiteral("%L1").arg(photos.size()), path = QFileInfo(first.photo).path(), folder = nameOf(path).isEmpty() ? glancelot::detail::displayName(QDir::toNativeSeparators(path)) : shownName(path);
        QString text = one ? QCoreApplication::translate("Culling", "The mark for %1 in “%2” wasn't saved when Glancelot closed.").arg(shownName(first.photo), folder)
                     : photos.size() == 1 ? QCoreApplication::translate("Culling", "The marks for %1 in “%2” weren't saved when Glancelot closed.").arg(shownName(first.photo), folder)
                     : folders.size() == 1 ? QCoreApplication::translate("Culling", "The marks for %1 photos in “%2” weren't saved when Glancelot closed.").arg(number, folder)
                                           : QCoreApplication::translate("Culling", "The marks for %1 photos in “%2” and other folders weren't saved when Glancelot closed.").arg(number, folder);
        if (const QDateTime given = QDateTime::fromMSecsSinceEpoch(first.at); given.isValid() && given.daysTo(QDateTime::currentDateTime()) >= kSayDateDays)
            text += QLatin1Char(' ') + (one ? QCoreApplication::translate("Culling", "It is from %1.") : QCoreApplication::translate("Culling", "They are from %1.")).arg(QLocale().toString(given.date(), QLocale::LongFormat));
        if (found.left == 1) text += QLatin1Char(' ') + QCoreApplication::translate("Culling", "There was no room for 1 older mark.");
        if (found.left > 1) text += QLatin1Char(' ') + QCoreApplication::translate("Culling", "There was no room for %L1 older marks.").arg(found.left);
        return text;
    }
    void offer(kept_marks::Found found) {
        keptKeys.clear();
        keptStems.clear();
        for (const auto& mark : found.marks) {
            keptStems.insert(stemKeyOf(mark.photo));
            QString key = keyFor(mark.photo);
            for (qsizetype end = 0; !keptKeys.contains(key); key.truncate(end)) {
                keptKeys.insert(key);
                if ((end = key.lastIndexOf(QLatin1Char('/'))) <= 0) break;
            }
        }
        if (!found.marks.empty()) { keptWords = wordsFor(found); keptIsOne = isOne(found); } // else the window that is closing still shows them
        keptBefore = std::make_shared<const kept_marks::Found>(std::move(found));
        emit q->keptChanged();
    }
    // Some of these marks were on their way when the file was written. Those that are saved by now aren't offered. They go from the file by
    // this answer, so it has a listing of its own, as in checkKept().
    void lookAtWaiting() {
        photoPool->start([this, link = link, store = store, asked = keptBefore, read = service.reader({}, true), stop = checkStop.get_token()] {
            const auto answer = kept_marks::check(asked->marks, read, insideNow, stemKeyOf, [&store] { return store->lastLate(); }, stop);
            auto open = kept_marks::withoutSaved(asked->marks, answer, stemKeyOf);
            if (!stop.stop_requested()) post(link, [this, asked, open = std::move(open)] { lookedAtWaiting(asked, open); });
        }, 1);
    }
    void lookedAtWaiting(const std::shared_ptr<const kept_marks::Found>& asked, const std::vector<kept_marks::Mark>& open) {
        if (queueClosed || checking) return;    // the person has answered the offer, and that looks at all of them
        if (asked != keptBefore) { if (looking) lookAtWaiting(); return; } // some were marked again or renamed meanwhile
        looking = false;
        const bool fewer = open.size() < asked->marks.size();
        kept_marks::Found left = *asked;
        left.marks = open;
        left.waiting = false;
        offer(std::move(left));
        if (!fewer) return;
        keptMore = true;
        keepUnsaved();
    }
    void checkKept() {
        if (!keptBefore || keptBefore->marks.empty() || checking || looking || queueClosed) return;
        checking = true;
        checkTimer.start();
        emit q->keptChanged();
        photoPool->start([this, link = link, store = store, asked = keptBefore, read = service.reader({}, true), at = link->clock.load(), stop = checkStop.get_token()] {
            auto answer = kept_marks::check(asked->marks, read, insideNow, stemKeyOf, [&store] { return store->lastLate(); }, stop);
            if (!stop.stop_requested()) post(link, [this, at, asked, answer = std::move(answer)] { lookAtOthers(at, asked, answer); });
        }, 1);
    }
    // The rating inside a photo that isn't as the person saw it.
    static std::optional<int> insideNow(const QString& path, std::stop_token stop) {
        const QString key = keyFor(path);
        MetadataKeyCache::instance().invalidate(key); // it goes by size and modified time, and a program can leave both as they were
        const auto rows = readInside({{key, path}}, MetaPass::Window, stop);
        if (rows.size() != 1 || !rows.front().sure) return std::nullopt;
        return rows.front().rating ? int(*rows.front().rating) : kept_marks::kNoRating;
    }
    // Last, because nobody else says what another window couldn't save. The store belongs to keptPool's thread.
    void lookAtOthers(quint64 at, const std::shared_ptr<const kept_marks::Found>& asked, const kept_marks::Answer& answer) {
        if (queueClosed) return;
        keptPool->start([this, link = link, store = store, at, asked, answer] {
            auto others = store->others();
            post(link, [this, at, asked, answer, others = std::move(others)] { checked(at, asked, answer, others); });
        });
    }
    // They go the way of every other mark. What can't be written now stays for the next start.
    void checked(quint64 at, const std::shared_ptr<const kept_marks::Found>& asked, const kept_marks::Answer& answer, const std::optional<std::vector<kept_marks::Mark>>& others) {
        using kept_marks::Verdict;
        checking = false;
        checkTimer.stop();
        if (queueClosed) return;                // the file has all of them
        if (asked != keptBefore) {              // some were marked again or renamed meanwhile, and the answer is about the others too
            emit q->keptChanged();
            return checkKept();
        }
        for (const auto& said : answer.said) take(said, at);
        // What the person has marked since, here or in another window, and isn't saved. That goes for the photo and for its other half, because
        // the two can have one sidecar. A key here has mostly ended the kept mark of the photo itself, but not where it seemed to be another one.
        const auto ours = toKeep(unsavedMarks());
        QHash<QString, std::vector<const kept_marks::Mark*>> byStem;
        for (const auto* marks : {&ours, others ? &*others : nullptr}) if (marks) for (const auto& mark : *marks) byStem[stemKeyOf(mark.photo)].push_back(&mark);
        const auto isOpen = [&byStem, unknown = !others](const kept_marks::Mark& mark) {
            if (unknown) return true;           // another window may have a newer one
            const auto open = byStem.constFind(stemKeyOf(mark.photo));
            return open != byStem.constEnd() && std::any_of(open->begin(), open->end(), [&mark](const kept_marks::Mark* one) {
                return (one->at >= mark.at || !kept_marks::isAfter(mark, *one)) && !isSame(kept_marks::leftOf(mark.edit, one->edit), mark.edit);
            });
        };
        kept_marks::Found left;
        Names written, overruled, unsure, another, gone, later;
        std::vector<std::pair<QString, const kept_marks::Mark*>> go; // with the photo's path as the service knows it
        bool again = false;
        for (const auto& one : answer.marks) {
            const QString& path = one.mark.photo;
            kept_marks::Mark stays = one.mark;  // all but what is saved or overruled
            if (one.unsure.stars) stays.edit.stars = one.unsure.stars;
            if (one.unsure.flag) stays.edit.flag = one.unsure.flag;
            if (one.unsure.label) stays.edit.label = one.unsure.label;
            if (one.partly) overruled.add(path);
            if (one.verdict == Verdict::Write) {
                const Photo& photo = entry(keyFor(path), path);
                if (photo.settled > at) again = true; // a mark was written meanwhile, so the answer is too old
                else if (std::any_of(reserved.begin(), reserved.end(), [&path](const Files& files) { return files.cover(path); })) later.add(path); // it is being moved
                else if (isOpen(one.mark)) unsure.add(path);
                else {
                    written.add(path);
                    go.emplace_back(photo.path, &one.mark);
                    stays.edit = one.unsure;
                    if (!isNothing(one.unsure)) unsure.add(path);
                }
            } else if (one.verdict != Verdict::Saved && one.verdict != Verdict::Overruled) {
                (one.verdict == Verdict::Unsure ? unsure : one.verdict == Verdict::Another ? another : one.verdict == Verdict::Gone ? gone : later).add(path);
            }
            if (!isNothing(stays.edit)) left.marks.push_back(std::move(stays));
        }
        QHash<QString, SeenFile> files;
        for (const auto& [path, mark] : go) files.insert(path, mark->seen);
        isMarkedAgain(files.keys());            // the next time they are
        const SeenFiles theseFiles([files](const QString& path) { return files.value(path); });
        QStringList chunk;
        QSet<QString> inIt;
        xmp::Edit edit;
        const auto send = [&] {
            if (chunk.isEmpty()) return;
            ++lastMark;
            holdTogether(std::exchange(chunk, {}), edit, Kinds(edit));
            inIt.clear();
        };
        for (const auto& [path, mark] : go) {
            if (!isSame(mark->edit, edit) || mark->at != given.at || mark->clock != given.clock || inIt.contains(path)) { send(); edit = mark->edit; given = {mark->at, theseFiles, {}, mark->clock}; }
            kept_marks::Before before = whatItSaid(entry(path)); // the look at the sidecars has found nothing newer up to now
            before.inside = mark->before.inside; // it goes with the file that the person saw
            given.before.insert(path, before);
            chunk << path;
            inIt.insert(path);
        }
        send();
        const bool wasOne = keptIsOne;
        offer(std::move(left));
        keptMore = true;
        handOver();
        for (const auto& [path, mark] : go) recount(keyFor(path), entry(path));
        announce();
        emit q->unsavedChanged();
        emit q->ratingsStale();
        watchWrites(false);
        followSaving();
        keepUnsaved();
        QStringList text;
        const auto add = [&text](const Names& which, const QString& one, const QString& several) { if (which.size() > 0) text << (which.size() == 1 ? one : several).arg(which.text()); };
        add(overruled, QCoreApplication::translate("Culling", "The sidecar file of %1 has been changed since, so the photo keeps the marks that it has now."),
            QCoreApplication::translate("Culling", "The sidecar files of these photos have been changed since, so they keep the marks that they have now: %1."));
        add(unsure, QCoreApplication::translate("Culling", "Glancelot can't tell whether %1 has been marked again since. Mark the photo again to decide."),
            QCoreApplication::translate("Culling", "Glancelot can't tell whether these photos have been marked again since: %1. Mark them again to decide."));
        add(gone, QCoreApplication::translate("Culling", "%1 isn't in its folder any more."), QCoreApplication::translate("Culling", "These photos aren't in their folders any more: %1."));
        add(another, QCoreApplication::translate("Culling", "%1 has changed since and may be another photo."), QCoreApplication::translate("Culling", "These photos have changed since and may be other ones: %1."));
        add(later, QCoreApplication::translate("Culling", "%1 can't be read now."), QCoreApplication::translate("Culling", "These photos can't be read now: %1."));
        if (unsure.size() + gone.size() + another.size() + later.size() > 0)
            text << (keptIsOne ? QCoreApplication::translate("Culling", "Glancelot keeps the mark that it couldn't save and asks again at the next start.")
                               : QCoreApplication::translate("Culling", "Glancelot keeps the marks that it couldn't save and asks again at the next start."));
        if (!text.isEmpty()) emit q->notice(text.join(QLatin1Char(' ')), false, true);
        else if (written.size() > 0) emit q->notice(written.size() == 1 ? QCoreApplication::translate("Culling", "The mark for %1 is being saved.").arg(written.text()) : QCoreApplication::translate("Culling", "The marks for %1 photos are being saved.").arg(QStringLiteral("%L1").arg(written.size())), false);
        else if (!again) emit q->notice(wasOne ? QCoreApplication::translate("Culling", "This mark is saved already.") : QCoreApplication::translate("Culling", "These marks are saved already."), false);
        if (again) QMetaObject::invokeMethod(q, [this] { checkKept(); }, Qt::QueuedConnection);
    }
    bool untold() const { return !failure.photos.empty() || !over.photos.empty() || !unchecked.photos.empty() || !noStars.photos.empty(); }
    void tellSoon() {
        if (failureTimer.isActive()) return;
        const bool more = !sent.isEmpty() && toldAt.isValid() && toldAt.elapsed() < kFailureAgainMs;
        failureTimer.start(more ? kFailureAgainMs : kFailureMs);
    }
    void tell(Told part) {
        if (part.photos.empty()) return;
        part.id = ++lastTold;
        const QString text = say({part});
        const int id = part.id;
        const QString about = part.about == About::Lost ? QStringLiteral("lost") : part.about == About::KeptOver ? QStringLiteral("kept over")
            : part.about == About::KeptUnchecked ? QStringLiteral("kept unchecked") : QStringLiteral("no stars");
        told.push_back(std::move(part));
        emit q->told(id, text, about);
    }
    void fail(One one, Code code, const QString& why, const QString& help) {
        if (failure.photos.empty() || code != lastCode || why != lastWhy || help != lastHelp) { // thousands usually have the same
            const QString text = remedy(code, why, help);
            lastReason = int(failure.reasons.indexOf(text));
            if (lastReason < 0 && failure.reasons.size() < qsizetype(kReasons)) {
                lastReason = int(failure.reasons.size());
                failure.reasons << text;
            }
            lastCode = code;
            lastWhy = why;
            lastHelp = help;
        }
        one.reason = lastReason;
        keptStale = keptStale || !one.lines.empty();
        failure.photos.push_back(std::move(one));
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
        for (Told* part : {&over, &unchecked, &noStars, &failure}) tell(std::exchange(*part, Told{part->about}));
        followSaving();
    }

    // ---- C2B: before a file command
    QSet<QString> waitingAmong(const Files& files) const {
        QSet<QString> open;
        for (auto photo = waits.keyBegin(); photo != waits.keyEnd(); ++photo) if (files.cover(*photo)) open.insert(*photo);
        return open;
    }
    void goOnSettling() {
        std::vector<int> ids;
        for (const auto& [id, one] : settles) ids.push_back(id);
        for (const int id : ids) goOnSettling(id); // whoever hears the answer may ask again
    }
    void goOnSettling(int id) {
        const auto at = settles.find(id);
        if (at == settles.end() || at->second.read || at->second.looking) return;
        Settle& one = at->second;
        while (!one.open.isEmpty()) {
            const auto first = one.open.begin();
            if (waits.contains(*first)) return;
            one.open.erase(first);
        }
        if (one.open = waitingAmong(one.files); !one.open.isEmpty()) return; // another mark came meanwhile
        if (one.filter.isEmpty()) return settled(id, {{QStringLiteral("paths"), one.paths}});
        if (one.filter == QLatin1String("tagged")) return settledWith(id, {}, {});
        one.read = readAgain(one.paths, false, true); // files go by the answer, so it doesn't rest on the listing of the pass
        if (!one.read) settledWith(id, {}, {});  // the app is closing, or there is too much to do: nothing is known
    }
    void settled(int id, const QVariantMap& now) { settles.erase(id); emit q->marksSettled(id, now); }
    void settleRead(quint64 read, const std::vector<sidecar::PhotoMarks>& marks) {
        const auto at = std::find_if(settles.begin(), settles.end(), [read](const auto& one) { return one.second.read == read; });
        if (at == settles.end()) return;
        at->second.read = 0;
        at->second.looking = true;
        std::vector<std::pair<QString, QString>> wanted;
        for (const auto& said : marks) if (said.known) wanted.emplace_back(keyFor(said.photo), said.photo);
        photoPool->start([this, link = link, id = at->first, marks, wanted = std::move(wanted)] {
            QHash<QString, InsideRow> inside;
            for (std::size_t from = 0; from < wanted.size(); from += kInsideBatch) { // in small parts: what was read isn't kept for ever
                const auto first = wanted.begin() + std::ptrdiff_t(from);
                for (InsideRow& row : readInside({first, first + std::ptrdiff_t(std::min(std::size_t(kInsideBatch), wanted.size() - from))}, MetaPass::Window, {})) inside.insert(row.key, row);
            }
            post(link, [this, id, marks, inside = std::move(inside)] { settledWith(id, marks, inside); });
        });
    }
    // Strict, because files are moved after this: what nobody can say is left out, and so is what hasn't been read.
    void settledWith(int id, const std::vector<sidecar::PhotoMarks>& marks, const QHash<QString, InsideRow>& inside) {
        const auto at = settles.find(id);
        if (at == settles.end()) return;
        const Settle one = at->second;
        if (!waitingAmong(one.files).isEmpty()) { at->second.looking = false; return goOnSettling(id); }
        QHash<QString, const sidecar::PhotoMarks*> said;
        for (const auto& photo : marks) if (photo.known) said.insert(keyFor(photo.photo), &photo);
        // A mark that the person gave last and that was lost: what is in the files isn't what they want now.
        QSet<QString> lost;
        const int counts = Kinds::Stars | Kinds::Flag | (one.filter == QLatin1String("rejected") ? 0 : Kinds::Reject); // a lost rejection changes nothing there
        const auto collect = [&lost, counts](const Told& part) { // both halves of a pair, also one that stayed behind when the other got a new name
            for (const One& mark : part.photos) if (mark.lost & counts) for (const QString& name : mark.before + QStringList(mark.key)) lost.insert(stemKeyOf(name));
        };
        collect(failure);
        for (const Told& part : told) if (part.about == About::Lost) collect(part);
        QStringList left, notSearched;
        int stars = 0, starsUnread = 0, conflicting = 0, unread = 0, others = 0, unsaved = 0;
        for (const QString& path : one.paths) {
            const QString key = keyFor(path);
            if (one.filter == QLatin1String("tagged")) { if (tags.contains(key)) left << path; else ++others; continue; }
            const auto* now = said.value(key);
            const auto in = inside.constFind(key);
            if (!now || in == inside.constEnd()) { ++unread; continue; }
            Photo photo;
            photo.path = path;
            photo.marks = now->marks;
            photo.hasStars = now->hasStars; photo.hasFlag = now->hasFlag; photo.hasLabel = now->hasLabel;
            photo.starsInDoubt = now->starsInDoubt; photo.flagInDoubt = now->flagInDoubt; photo.labelInDoubt = now->labelInDoubt;
            photo.looked = photo.insideKnown = photo.insideSeen = true;
            photo.insideFailed = in->own == OwnStars::Unreadable;
            photo.inside = in->rating;
            const bool rejects = one.filter == QLatin1String("rejected");
            const Verdict verdict = verdictOf(one.filter, key, photo);
            if (verdict == Verdict::No) ++others;
            else if (!lost.isEmpty() && lost.contains(stemKeyOf(path))) ++unsaved;
            else if (photo.starsInDoubt || photo.flagInDoubt || (rejects && photo.labelInDoubt)) ++conflicting;
            else if (verdict != Verdict::Yes) ++unread;
            else if (const bool inSidecar = photo.marks.stars > 0 || photo.marks.starsBeforeReject > 0 || now->starsElsewhere; rejects && !one.withStars && (inSidecar || in->own == OwnStars::Some)) ++stars;
            else if (rejects && !one.withStars && in->own == OwnStars::Unreadable) ++starsUnread;
            else {
                left << path;
                if (rejects && !inSidecar && in->own == OwnStars::NotSearched) notSearched << path;
            }
        }
        settled(id, {{QStringLiteral("paths"), left}, {QStringLiteral("stars"), stars}, {QStringLiteral("starsUnread"), starsUnread},
                     {QStringLiteral("notSearched"), notSearched}, {QStringLiteral("conflicting"), conflicting},
                     {QStringLiteral("unread"), unread}, {QStringLiteral("unsaved"), unsaved}, {QStringLiteral("others"), others}});
    }

    // ---- C2B: the filter
    Verdict verdictOf(const QString& key) const {
        static const Photo nothing{};
        const auto found = photos.constFind(key);
        return verdictOf(filter, key, found == photos.constEnd() ? nothing : *found);
    }
    Verdict verdictOf(const QString& wanted, const QString& key, const Photo& photo) const {
        if (wanted == QLatin1String("tagged")) return tags.contains(key) ? Verdict::Yes : Verdict::No;
        // Another program may be saving the sidecar. While it is asked for again, what was known counts, as it does on the tile.
        if (photo.unreadable && !(photo.filesKnown && unread.contains(key))) return Verdict::Unclear;
        if (!photo.looked && !sidecarsDone) return Verdict::Open;
        const auto edit = pendingEdit(photo);
        const xmp::Marks marks = effective(photo);
        const bool flagDoubt = photo.flagInDoubt && !(edit && edit->flag), starsDoubt = photo.starsInDoubt && !(edit && edit->stars);
        // Where neither a sidecar nor a key has a say, it is the rating inside the photo that counts. A format that Glancelot doesn't search
        // for one has none, as everywhere else. One that is there and can't be read is unclear.
        const bool inside = !photo.hasStars && marks.flag != xmp::Flag::Reject && !(edit && edit->stars);
        const Verdict none = !inside ? Verdict::No : !photo.insideSeen && !insideDone ? Verdict::Open : photo.insideFailed ? Verdict::Unclear : Verdict::No;
        if (wanted == QLatin1String("picked")) return marks.flag == xmp::Flag::Pick ? Verdict::Yes : flagDoubt ? Verdict::Unclear : Verdict::No;
        if (wanted == QLatin1String("rejected")) {
            if (marks.flag == xmp::Flag::Reject) return Verdict::Yes;
            return flagDoubt ? Verdict::Unclear : photo.hasFlag || (edit && edit->flag) ? Verdict::No : none;
        }
        if (wanted == QLatin1String("unmarked")) {
            if (marks.stars > 0 || marks.flag != xmp::Flag::None) return Verdict::No;
            return flagDoubt || starsDoubt ? Verdict::Unclear : none == Verdict::No ? Verdict::Yes : none;
        }
        return marks.stars >= wanted.back().digitValue() ? Verdict::Yes : starsDoubt ? Verdict::Unclear : none;
    }
    void enter(const QString& key, Verdict verdict) {
        if (verdict == Verdict::Yes) passing.insert(key);
        else if (verdict == Verdict::Open) unknown.insert(key);
        else if (verdict == Verdict::Unclear) ++unclear;
    }
    void judge(const QString& key) {
        if (filter.isEmpty()) return;
        const auto at = verdicts.find(key);
        if (at == verdicts.end()) return;       // not of this folder
        const Verdict now = verdictOf(key), before = *at;
        if (now == before) return;
        *at = now;
        if (before == Verdict::Yes) passing.remove(key);
        else if (before == Verdict::Open) unknown.remove(key);
        else if (before == Verdict::Unclear) --unclear;
        enter(key, now);
        tellPass(kPassMs);
    }
    void judgeAll() {
        verdicts.clear(); passing.clear(); unknown.clear(); unclear = 0;
        if (filter.isEmpty()) return;
        if (listing) {
            verdicts.reserve(qsizetype(listing->keys.size()));
            for (const QString& key : listing->keys) enter(key, *verdicts.insert(key, verdictOf(key)));
        }
        tellPass(kPassMs);
    }
    void tellPass(int ms) {
        passStale = true;
        if (!passTimer.isActive() || ms < passTimer.remainingTime()) passTimer.start(ms);
    }
    bool isUnlisted() const { return !listing && !viewer.files().empty(); }
    const MarkPassPtr& currentPass() {
        if (filter.isEmpty()) passNow.reset();
        else if (!passNow || passStale || passNow->unlisted != isUnlisted()) {
            auto keys = std::make_shared<QSet<QString>>(passing);
            keys->unite(kept);
            passNow = std::make_shared<const MarkPass>(MarkPass{std::move(keys), unknown, isUnlisted(), ++passNumber});
        }
        passStale = false;
        return passNow;
    }
    void letGo() {
        if (kept.isEmpty()) return;
        kept.clear();
        tellPass(0);                            // not now: whoever moved the cursor still counts rows
    }
    void keep(const std::vector<QString>& keys) {
        if (filter.isEmpty()) return;
        for (const QString& key : keys) {
            if (passing.contains(key)) kept.insert(key);
            const auto photo = photos.constFind(key); // the other half of a pair gets the mark as well
            if (photo != photos.constEnd() && passing.contains(photo->half)) kept.insert(photo->half);
        }
    }
    int tag(const QStringList& photos) {
        std::vector<QString> keys;
        keys.reserve(std::size_t(photos.size()));
        for (const QString& path : photos) keys.push_back(keyFor(path));
        const bool adds = !std::all_of(keys.begin(), keys.end(), [this](const QString& key) { return tags.contains(key); });
        keep(keys);
        for (const QString& key : keys) {
            if (adds) tags.insert(key); else tags.remove(key);
            judge(key);
        }
        announce();
        emit q->marked(adds ? QCoreApplication::translate("Culling", "Tagged") : QCoreApplication::translate("Culling", "Tag removed"), photos.front(), int(photos.size()));
        return adds && advanceOn ? 2 : 1;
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
        if (overtaken()) endSearch();
        if (!search || !listing) return;
        const int count = int(listing->keys.size());
        const int start = search->from.isEmpty() ? -1 : listing->rows.value(search->from, -1);
        const auto passes = [this](int row) {
            if (!filter.isEmpty()) {            // one that isn't known yet is waited for below
                const Verdict verdict = verdicts.value(listing->keys[std::size_t(row)]);
                if (verdict != Verdict::Yes && verdict != Verdict::Open) return false;
            }
            return viewer.passes(nameOf(listing->paths[std::size_t(row)]));
        };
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
    // Photos that have come on screen beside others. Nobody watches another folder, so what was read of a photo there can be old.
    void show(const QStringList& paths) {
        QSet<QString> now;
        QStringList asked;
        std::vector<std::pair<QString, QString>> inside;
        for (const QString& path : paths) {
            const QString key = keyFor(path);
            if (now.contains(key)) continue;
            now.insert(key);
            if (together.contains(key)) continue;
            Photo& photo = entry(key, path);
            const bool watched = listing && listing->rows.contains(key);
            if (!watched || (!photo.looked && !photo.asked)) { photo.asked = true; asked << photo.path; }
            if (!watched || !photo.insideKnown) inside.emplace_back(key, photo.path);
        }
        together = std::move(now);
        readAgain(asked);
        lookInside(std::move(inside));
    }
    bool overtaken() const { return search && search->move != 0 && viewer.newest && viewer.newest() != search->move; }
    void endSearch() { search.reset(); lookingTimer.stop(); }
};

CullingController::CullingController(SidecarService& service, Viewer viewer, QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this, service, std::move(viewer))) {
    connect(&service, &SidecarService::marksRead, this, [this](quint64 id, const std::vector<sidecar::PhotoMarks>& marks) { d->sidecarsRead(id, marks); d->settleRead(id, marks); });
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
    connect(&service, &SidecarService::finishing, this, [this] { d->handOverAll(); });
    // After the service, which has made its last writes then. Nothing is left to wait for.
    if (auto* app = QCoreApplication::instance()) connect(app, &QCoreApplication::aboutToQuit, this, [this] {
        d->queueClosed = true;
        if (d->store) {                         // what it has written and what it hasn't, which nobody else would bring any more
            QCoreApplication::sendPostedEvents(&d->service, QEvent::MetaCall);
            d->keepUnsaved(true);
        }
        d->followSaving();
        d->followEnd();
    });
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        app->installEventFilter(this);
        connect(app, &QGuiApplication::focusWindowChanged, this, [this] { d->keysDown.clear(); }); // the release goes to another window, or nowhere
    }
#ifdef Q_OS_WIN
    if (auto* app = QCoreApplication::instance()) app->installNativeEventFilter(&d->question);
#elif !defined(QT_NO_SESSIONMANAGER)
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::commitDataRequest, this, [this](QSessionManager& manager) { if (holdSessionEnd()) manager.cancel(); });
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
void CullingController::setPaceForTesting(const Pace& pace) { d->pace = pace; d->portion = pace.first; }
int CullingController::unsaved() const { return int(d->waits.size()); }
bool CullingController::holdSessionEnd() {
    if (!d->saving && !d->putOff) return false;
    if (!d->putOff) { d->putOff = true; d->toldBefore = d->lastTold; }
    d->keepUnsaved();                           // the person can have the session end all the same
#ifdef Q_OS_WIN
    d->giveReason();                            // Windows shows it, and lets the person choose: wait, go on anyway, or stay
#else
    emit notice(d->saving ? QCoreApplication::translate("Culling", "The session didn't end, because your marks are still being saved. End it again in a moment.")
                          : QCoreApplication::translate("Culling", "The session didn't end, because some ratings couldn't be saved. Close the notice about them, then end it again."), false); // no one else says it
#endif
    return true;
}
void CullingController::keepIn(const QString& folder) {
    d->store = std::make_shared<kept_marks::Store>(folder);
    d->keptPool->start([d = d.get(), link = d->link, store = d->store] {
        auto found = store->load();
        post(link, [d, found = std::move(found)] {
            kept_marks::Found left = found;
            bool news = false;
            for (const auto& one : std::exchange(d->early, {})) news = kept_marks::endOlder(left.marks, one.photos, one.edit, one.at) || news;
            if (!left.marks.empty()) d->lastAt = std::max(d->lastAt, left.marks.back().at);
            d->looking = left.waiting && !left.marks.empty();
            d->offer(std::move(left));
            if (d->looking) {
                d->lookAtWaiting();
                QTimer::singleShot(kLookMs, d->q, [d] { if (std::exchange(d->looking, false)) emit d->q->keptChanged(); }); // a slow drive. Then all are offered
            }
            if (!news) return;
            d->keptMore = true;
            d->keepUnsaved();
        });
    });
}
void CullingController::setSeen(std::function<SeenFiles()> seen) { d->seen = std::move(seen); }
void CullingController::keepUnsaved() { d->keepUnsaved(); }
bool CullingController::unsavedKept() const { return d->keptMore && d->keptUpTo > 0 && d->keptUpTo == d->lastOrder; }
bool CullingController::keptOffered() const { return d->keptBefore && !d->keptBefore->marks.empty() && !d->checking && !d->looking; }
QString CullingController::keptDamaged() const { return d->keptBefore ? d->keptBefore->damaged.join(QStringLiteral(", ")) : QString(); }
void CullingController::saveKept() { d->checkKept(); }
void CullingController::discardKept() {
    if (!keptOffered()) return;
    d->offer({});
    d->keptMore = true;                         // the file still has them
    d->keepUnsaved();
}
QString CullingController::keptText() const { return d->keptWords; }
bool CullingController::keptOne() const { return d->keptIsOne; }
bool CullingController::stillLost(int id) const { return d->stillLost(id); }
void CullingController::noticeClosed(int id) {
    const auto last = std::find_if(d->told.begin(), d->told.end(), [id](const Told& one) { return one.id == id; });
    if (last == d->told.end()) return;
    const About about = last->about;
    std::erase_if(d->told, [id, about](const Told& one) { return one.about == about && one.id <= id; });
    if (about == About::Lost && d->keptMore) d->keepUnsaved(); // the person has seen them as settled
    d->followEnd();
}
QString CullingController::filter() const { return d->filter; }
void CullingController::setFilter(const QString& filter) {
    static const QStringList known{QString(), QStringLiteral("tagged"), QStringLiteral("picked"), QStringLiteral("rejected"), QStringLiteral("unmarked"),
                                   QStringLiteral("stars-1"), QStringLiteral("stars-2"), QStringLiteral("stars-3"), QStringLiteral("stars-4"), QStringLiteral("stars-5")};
    if (filter == d->filter || !known.contains(filter)) return;
    d->filter = filter;
    d->kept.clear();
    d->judgeAll();
    d->readForFilter();
    d->passTimer.stop();
    d->passStale = true;
    emit filterChanged();
    emit passChanged();
}
bool CullingController::filling() const { return !d->filter.isEmpty() && (!d->unknown.isEmpty() || d->isUnlisted()); }
int CullingController::unclear() const { return d->filter.isEmpty() ? 0 : d->unclear; }
int CullingController::tagged() const { return int(d->tags.size()); }
MarkPassPtr CullingController::pass() const { return d->currentPass(); }
QString CullingController::filterName(const QString& filter) const {
    if (filter == QLatin1String("tagged")) return QCoreApplication::translate("Culling", "Tagged");
    if (filter == QLatin1String("picked")) return QCoreApplication::translate("Culling", "Picked");
    if (filter == QLatin1String("rejected")) return QCoreApplication::translate("Culling", "Rejected");
    if (filter == QLatin1String("unmarked")) return QCoreApplication::translate("Culling", "Unreviewed");
    if (filter == QLatin1String("stars-5")) return QCoreApplication::translate("Culling", "5 stars");
    if (!filter.startsWith(QLatin1String("stars-"))) return {};
    const int stars = filter.back().digitValue();
    return stars == 1 ? QCoreApplication::translate("Culling", "1 star or more") : QCoreApplication::translate("Culling", "%1 stars or more").arg(stars);
}
void CullingController::wentOn(const QString& path) {
    if (const QString key = keyFor(path); path.isEmpty() || std::exchange(d->cursorKey, key) == key) return;
    d->letGo();
}
void CullingController::filesMoved(const QStringList& from, const QStringList& to) {
    const bool kept = d->keptBefore && std::any_of(from.begin(), from.end(), [this](const QString& path) { return d->keptKeys.contains(keyFor(path)); });
    if (d->tags.isEmpty() && d->failure.photos.empty() && d->told.empty() && !kept) return;
    d->recentMany = true;                       // the file can have marks of these, and under another name now
    QHash<QString, QString> moves, paths;
    for (qsizetype i = 0; i < from.size(); ++i) {
        moves.insert(keyFor(from[i]), to.isEmpty() || to.value(i).isEmpty() ? QString() : keyFor(to[i]));
        paths.insert(keyFor(from[i]), QDir::cleanPath(QDir::fromNativeSeparators(to.value(i))));
    }
    const auto follow = [&paths](QString& path) { // the same for a path as it is written
        const QString old = QDir::cleanPath(QDir::fromNativeSeparators(path));
        for (qsizetype end = old.size(); end > 0; end = old.lastIndexOf(QLatin1Char('/'), end - 1)) {
            const auto now = paths.constFind(keyFor(old.left(end)));
            if (now == paths.constEnd()) continue;
            if (!now->isEmpty()) path = *now + old.mid(end);
            return;
        }
    };
    const auto moved = [&moves](const QString& key) -> std::optional<QString> { // where it is now, or empty. Nothing if it stayed
        auto move = moves.constFind(key);       // the file, or the folder that it is in, or the one around that
        for (qsizetype end = key.size(); move == moves.constEnd() && (end = key.lastIndexOf(QLatin1Char('/'), end - 1)) > 0;) move = moves.constFind(key.left(end));
        if (move == moves.constEnd()) return std::nullopt;
        return move->isEmpty() ? QString() : *move + key.mid(move.key().size());
    };
    const auto carry = [this, &moved, &follow](Told& part) { // a lost mark is this photo's still
        for (One& one : part.photos) {
            const auto now = moved(one.key);
            if (!now || now->isEmpty() || *now == one.key) continue;
            one.before << std::exchange(one.key, *now);
            if (one.now.isEmpty()) one.now = one.path;
            follow(one.now);
            d->keptStale = d->keptStale || !one.lines.empty();
        }
    };
    carry(d->failure);
    for (Told& part : d->told) carry(part);
    if (kept) {                                 // and so is a kept one. What the file system says about the photo still tells whether it is the same
        kept_marks::Found found = *d->keptBefore;
        for (kept_marks::Mark& mark : found.marks) follow(mark.photo);
        d->offer(std::move(found));
        d->keptMore = true;
        d->keepUnsaved();
    }
    QSet<QString> now;
    bool news = false;
    for (const QString& key : std::as_const(d->tags)) {
        const auto there = moved(key);
        news = news || there;
        if (const QString next = there.value_or(key); !next.isEmpty()) now.insert(next);
    }
    if (!news) return;
    d->tags = std::move(now);
    d->judgeAll();
    d->announce();
}
int CullingController::settle(const QStringList& paths, const QString& filter, bool withStars) {
    Private::Settle one{paths, filter, withStars, Private::Files(filter.isEmpty() && d->waits.isEmpty() ? QStringList() : paths)};
    one.open = d->waitingAmong(one.files);
    if (paths.isEmpty() || (filter.isEmpty() && one.open.isEmpty())) return 0;
    const int id = ++d->lastSettle;
    d->settles.emplace(id, std::move(one));
    QMetaObject::invokeMethod(this, [this, id] { d->goOnSettling(id); }, Qt::QueuedConnection); // the caller has the number first
    return id;
}
void CullingController::reserve(const QString& owner, const QStringList& paths) {
    if (paths.isEmpty()) d->reserved.remove(owner);
    else d->reserved.insert(owner, Private::Files(paths));
}
QStringList CullingController::withoutOtherHalves(const QStringList& chosen, const QStringList& taken) const {
    QSet<QString> mine, others;
    for (const QString& path : chosen) mine.insert(keyFor(path));
    for (const QString& path : taken) // from a look at the folder, so also one that isn't in the list yet
        if (const fs::path file = assets::detail::nativePath(path); !mine.contains(keyFor(path)) && (assets::detail::namedAsPhoto(file) || isSupportedImage(file))) others.insert(stemKeyOf(path));
    QStringList left;
    for (const QString& path : chosen) if (!others.contains(stemKeyOf(path))) left << path;
    return left;
}
void CullingController::clearTags() {
    if (d->tags.isEmpty()) return;
    d->tags.clear();
    d->judgeAll();
    d->announce();
}
bool MarkPass::shows(const QString& path) const { return keys->contains(keyFor(path)); }
bool MarkPass::isOpen(const QString& path) const { return unlisted || open.contains(keyFor(path)); }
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
    const QString key = keyFor(path);
    const auto found = d->photos.constFind(key);
    QVariantMap result{{QStringLiteral("tagged"), d->tags.contains(key)}, {QStringLiteral("picked"), false}, {QStringLiteral("rejected"), false}, {QStringLiteral("label"), QString()},
                       {QStringLiteral("labelInitial"), QString()}, {QStringLiteral("labelId"), QString()}, {QStringLiteral("conflicting"), false}};
    if (found == d->photos.constEnd()) return result;
    const xmp::Marks marks = d->effective(*found);
    const auto edit = d->pendingEdit(*found);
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
    result[QStringLiteral("rejectionEnds")] = edit && !rejected && (edit->flag || edit->stars);
    result[QStringLiteral("noneInSidecars")] = found->filesKnown && !Private::sidecarRates(*found);
    result[QStringLiteral("onlyInside")] = !found->hasStars && !found->hasFlag && !(edit && (edit->stars || edit->flag));
    return result;
}
QString CullingController::toldSince(int id) {
    const auto first = std::find_if(d->told.begin(), d->told.end(), [id](const Told& one) { return one.id == id; });
    if (first == d->told.end()) return {};
    const About about = first->about;
    if (std::erase_if(d->told, [id, about](const Told& one) { return one.about == about && one.id < id; }) > 0) d->keptStale = true; // that notice was closed
    std::vector<Told> same;
    std::copy_if(d->told.begin(), d->told.end(), std::back_inserter(same), [about](const Told& one) { return one.about == about; });
    return say(same);
}
bool CullingController::isMark(const QString& command) const { return command == kTag || editFor(command).has_value(); }
bool CullingController::isLeftover() const { return d->leftover; }
bool CullingController::eventFilter(QObject* watched, QEvent* event) {
    const auto type = event->type();
    // At the window, and not once more at each item that the window gives it to.
    if ((type == QEvent::ShortcutOverride || type == QEvent::KeyPress || type == QEvent::KeyRelease) && watched->isWindowType()) d->keyEvent(*static_cast<const QKeyEvent*>(event));
    return QObject::eventFilter(watched, event);
}

int CullingController::mark(const QString& command, const QStringList& photos) {
    if (command == kTag) return photos.isEmpty() ? 0 : d->tag(photos); // nothing below: what follows writes files
    auto edit = editFor(command);
    if (!edit || photos.isEmpty()) return 0;
    for (const auto& files : std::as_const(d->reserved)) for (const QString& path : photos) if (files.cover(path)) { // C2B
        emit notice(QCoreApplication::translate("Culling", "Nothing was marked, because %1 is being moved, renamed or deleted. Mark it when that is done.").arg(shownName(path)), true);
        return 0;
    }
    if (photos.size() > SidecarService::kMaxPhotos) {
        emit notice(QCoreApplication::translate("Culling", "Nothing was marked. Select at most %L1 photos at a time.").arg(SidecarService::kMaxPhotos), true);
        return 0;
    }
    d->engage();
    ++d->lastMark;
    // All of it or nothing, so that the selection doesn't get the mark in some places only.
    if (d->heldPhotos > 0 && d->heldPhotos + photos.size() > d->pace.mostHeld) {
        for (const QString& path : photos) d->fail({keyFor(path), path, -1, d->lastMark, Kinds(*edit).asked}, Code::Cancelled, {}, Private::tooMany());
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
    QStringList paths;
    std::vector<std::pair<QString, QString>> inside;
    for (const QString& key : keys) {
        const Private::Photo& photo = photoOf(key);
        paths << photo.path;
        if (!photo.insideKnown && inside.size() <= kFewPhotos) inside.emplace_back(key, photo.path);
    }
    // Known before the write ends, the rating inside keeps showing while the grid reads its row again.
    if (inside.size() <= kFewPhotos) d->lookInside(std::move(inside));
    d->keep(keys);
    bool again = false;
    if (d->store) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch(), sinceStart = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        d->lastAt = std::max(d->lastAt, now);
        d->given = {d->lastAt, d->seen ? d->seen() : SeenFiles(), {}, now - sinceStart};
        QHash<QString, SeenFile> marked;
        for (const QString& key : keys) {
            const Private::Photo& photo = photoOf(key);
            d->given.before.insert(photo.path, Private::whatItSaid(photo));
            if (!d->keptBefore || d->keptKeys.contains(key)) marked.insert(key, d->given.seen.find(photo.path));
        }
        const auto kept = d->keptBefore;
        if (!marked.isEmpty()) d->endKept(marked, *edit, std::numeric_limits<qint64>::max()); // all that is kept is from before this run
        again = d->isMarkedAgain(paths) || kept != d->keptBefore;
    }
    d->holdTogether(std::move(paths), *edit, Kinds(*edit)); // only what was asked for: the service finds the stars that go with it
    d->given.before.clear();
    if (again) d->fileBeforeWriting();
    d->handOver();
    for (const QString& key : keys) d->recount(key, *d->photos.find(key));
    d->announce();
    emit unsavedChanged();
    d->watchWrites(false);
    d->followSaving();
    if (d->queueClosed || (!d->service.writesPending() && d->held.empty())) return 0; // it takes no more, because the app is closing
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
void CullingController::findUnreviewed(const QString& from, bool opens) {
    if (const QString why = d->viewer.searchWaits ? d->viewer.searchWaits(opens) : QString(); !why.isEmpty()) {
        d->endSearch();
        emit noneUnreviewed(why);
        return;
    }
    const quint64 move = opens && d->viewer.goesOn ? d->viewer.goesOn() : 0;
    follow();                                        // the folder may have changed a moment ago
    if (d->viewer.files().empty() && d->viewer.settled()) {
        emit noneUnreviewed(QCoreApplication::translate("Culling", "There are no photos in this folder."));
        return;
    }
    d->search = Private::Search{from, keyFor(from), keyFor(d->viewer.current()), move};
    d->engage();
    if (d->folderTimer.isActive()) d->startFolder(); // nobody waits for the first photo any more
    d->lookingTimer.start();
    d->continueSearch();
}

void CullingController::follow() {
    if (const QString folder = keyFor(d->viewer.folder()); folder != d->folderKey) {
        d->folderKey = folder;
        d->leaveFolder();
        if (!d->filter.isEmpty()) { // C2B: this is the one place that ends it, whichever way the person took to the other folder
            if (d->viewer.filterStays && d->viewer.filterStays()) d->readForFilter(); else setFilter(QString());
        }
    }
    const QString shown = d->viewer.shown(), key = keyFor(shown), current = keyFor(d->viewer.current());
    if (!d->leaving.isEmpty() && (key != d->leaving || (current == d->leaving && d->viewer.settled()))) d->leaving.clear();
    if (std::exchange(d->currentKey, current) != current) d->letGo();
    d->show(d->viewer.together ? d->viewer.together() : QStringList());
    if (d->search && (d->search->current != current || d->overtaken() || !d->together.isEmpty())) d->endSearch(); // nothing takes the place of a comparison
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
    if (!files.empty() && !d->folderTimer.isActive() && !d->listedOrderHolds(files)) { if (d->folder) d->folder->pass->changed(); d->folderTimer.start(); }
}
void CullingController::folderChanged() { if (d->folder) d->folder->pass->changed(); d->folderTimer.start(); }
void CullingController::watchBegan() { if (d->folder) d->folder->pass->changed(); }
void CullingController::sidecarsChanged(const QStringList& sidecars) {
    // First of all: a later portion of the folder would go by the old listing, and take back what is read below.
    if (d->folder) d->folder->pass->changed();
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
