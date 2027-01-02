#include "sidecar_service.hpp"
#include "display_text.hpp"
#include "../core/link_policy.hpp"
#include "../core/read_target.hpp"
#include "../worker/sidecar_protocol.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "directory_scan.hpp"
#include "metadata_keys.hpp"
#include "mutation_journal.hpp"
#include "name_guard.hpp"
#include "shared_file_read.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QProcess>
#include <QSet>
#include <QThread>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <utility>
#ifndef Q_OS_WIN
#include <cerrno>
#include <unistd.h>
#endif

namespace glancelot {
namespace sidecar {
xmp::Marks preview(xmp::Marks shown, const xmp::Edit& edit) {
    // A rejection hides the stars or, from Lightroom, leaves them where they are.
    const int stars = shown.stars > 0 ? shown.stars : shown.starsBeforeReject;
    if (edit.flag == xmp::Flag::Reject) {
        shown.starsBeforeReject = edit.stars.value_or(stars);
        shown.stars = 0;
        shown.flag = xmp::Flag::Reject;
    } else if (edit.flag || edit.stars) {   // either ends a rejection
        shown.stars = edit.stars.value_or(stars);
        shown.starsBeforeReject = 0;
        shown.flag = edit.flag.value_or(shown.flag == xmp::Flag::Reject ? xmp::Flag::None : shown.flag);
    }
    if (edit.label) {
        shown.labelText = *edit.label;
        shown.label = xmp::Label::None;
        if (!edit.label->isEmpty()) {
            // xmp::labelFromText would do, but the viewer links nothing of the engine. In the order of xmp::Label.
            static const QString names[] = {QStringLiteral("Red"), QStringLiteral("Orange"), QStringLiteral("Yellow"), QStringLiteral("Green"),
                                            QStringLiteral("Blue"), QStringLiteral("Pink"), QStringLiteral("Purple")};
            const auto known = std::find(std::begin(names), std::end(names), *edit.label);
            shown.label = known == std::end(names) ? xmp::Label::Custom : xmp::Label(int(xmp::Label::Red) + int(known - std::begin(names)));
        }
    }
    return shown;
}
xmp::Edit combined(xmp::Edit first, const xmp::Edit& then) {
    if (then.stars) {
        first.stars = then.stars;
        // Stars end a rejection, so 3 after a rejection isn't "rejected, and 3 to bring back".
        if (!then.flag && first.flag == xmp::Flag::Reject) first.flag = xmp::Flag::None;
    }
    if (then.flag) first.flag = then.flag;
    if (then.label) first.label = then.label;
    return first;
}
}

namespace {
namespace protocol = detail::sidecar_protocol;
using sidecar::Code;
using sidecar::SidecarPass;
using sidecar::Options;
using sidecar::PhotoMarks;
using sidecar::PhotoResult;
using sidecar::WriteResult;
constexpr int kPollMs = 50;                 // how soon a wait for the worker notices that it should stop
constexpr int kEndMs = 2000;                // what a process or a thread gets to end
constexpr int kMaxFailures = 3;             // in a row; then the rest of an operation isn't tried
constexpr qsizetype kBatchBytes = 16 << 20; // of new content in memory, besides journal::kMaxIntentBatch
constexpr int kReadRounds = 5;              // for a photo that is written again and again while it is read
constexpr int kFewPhotos = 16;              // for so few, looking for each sidecar is faster than asking the worker
using Clock = std::chrono::steady_clock;

QString xmpName(const QString& photo) { return photo + QStringLiteral(".xmp"); }
QString stemName(const QString& photo) { return assets::detail::splitAssetName(photo, assets::SidecarStyle::None).stem + QStringLiteral(".xmp"); }

// What the writes of this service know of each other, for as long as the service lives. Only the writing thread uses it.
struct Kept {
    // The writes of one sidecar since the last one that the drive confirmed, as long as nothing came between them: the one file that was
    // kept, and the file that was put in place last. Nothing of it is ever looked for. What an earlier run of the app, another window or
    // another spelling of the folder left is the person's, in the window for kept files.
    struct Chain {
        journal::OperationId operation{};           // and the item, whose record names the kept file
        quint32 index{};
        journal::TargetSnapshot copy{};             // the kept file
        journal::TargetSnapshot last{};             // the file in place
        QByteArray content{};                       // and the checksum of what it says
    };
    QHash<QString, Chain> chains{};                 // by the sidecar's exact path
    QSet<QString> told{};                           // folders that the user has read about

    // Ends the chain of this sidecar, and returns it if the file that is being replaced is the last one of it.
    std::optional<Chain> end(const QString& sidecar, const journal::TargetSnapshot& replaced, const QByteArray& content) {
        const auto at = chains.constFind(sidecar);
        if (at == chains.constEnd()) return std::nullopt;
        std::optional<Chain> chain(*at);
        chains.erase(at);
        if (chain->content != content) return std::nullopt;
        if (!isSame(chain->last, replaced)) return std::nullopt;
        return chain;
    }
    // One and the same file, not changed since. Not on a drive without lasting file numbers, where nobody can tell.
    static bool isSame(const journal::TargetSnapshot& a, const journal::TargetSnapshot& b) {
        return a.kind == TargetKind::File && b.kind == TargetKind::File && !a.link && !b.link && a.identity.file != 0
            && a.identity == b.identity && a.bytes == b.bytes && a.modified == b.modified;
    }
};
std::optional<journal::TargetSnapshot> snapshotAt(const QString& path) {
    std::error_code error;
    const auto file = detail::readTarget(assets::detail::nativePath(path), error);
    return file ? std::optional(mutation_journal::snapshotOf(*file)) : std::nullopt;
}

// ---- the worker process ----------------------------------------------------------------------------------------------
// Belongs to one thread, which has no event loop: every step waits for the process itself.
class Worker {
public:
    Worker(QString program, int listingMs) : program_(std::move(program)), listingMs_(listingMs) {}
    ~Worker() { quit(); }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    // One request and its answer. Empty when the process can't be started, ends, takes longer than `ms`, or answers anything that the
    // protocol doesn't allow, and after a stop request; the process is gone then, and the next call starts a new one.
    std::optional<QJsonObject> ask(const QJsonObject& request, const QByteArray& document, QByteArray* body, int ms, const std::stop_token& stop) {
        const QDeadlineTimer deadline(ms);
        if (!start(deadline)) return std::nullopt;
        process_->write(protocol::toLine(request, ++id_));
        if (!document.isEmpty()) process_->write(document);
        const auto arrived = [&](const auto& enough) {
            while (!enough()) {
                if (stop.stop_requested() || deadline.hasExpired() || process_->state() == QProcess::NotRunning) return false;
                process_->waitForReadyRead(int(std::clamp<qint64>(deadline.remainingTime(), 1, kPollMs)));
            }
            return true;
        };
        if (!arrived([this] { return process_->canReadLine() || process_->bytesAvailable() >= protocol::kMaxLineBytes; }) || !process_->canReadLine()) return end();
        const QByteArray line = process_->readLine(protocol::kMaxLineBytes + 1);
        QJsonParseError error;
        const QJsonObject answer = QJsonDocument::fromJson(line, &error).object();
        const auto bytes = protocol::bodyBytes(answer);
        if (!line.endsWith('\n') || error.error != QJsonParseError::NoError || answer.value("protocol").toInt() != protocol::kVersion
            || answer.value("id").toInteger() != id_ || !bytes || (*bytes > 0 && !body)) return end();
        if (!arrived([&] { return process_->bytesAvailable() >= *bytes; }) || process_->bytesAvailable() != *bytes) return end();
        if (body) *body = process_->read(*bytes);
        return answer;
    }
    void quit() {
        if (!process_) return;
        process_->closeWriteChannel();
        if (process_->state() != QProcess::NotRunning) process_->waitForFinished(kEndMs);
        end();
    }
    // The folder that the process listed last. `replaced` counts the sidecars this app has written: after each, a listing is out of date.
    // `began`: before it looked at the folder, so what came while it did may be missing.
    void listed(const QString& folder, quint64 replaced, Clock::time_point began) { folder_ = folder; replaced_ = replaced; began_ = began; listedAt_ = Clock::now(); }
    // For a few photos, whose answers the caller checks.
    bool knows(const QString& folder, quint64 replaced) const {
        const auto pass = pass_.lock();
        return has(folder, replaced) && (Clock::now() - listedAt_ < std::chrono::milliseconds(listingMs_) || (pass && passFolder_ == folder && pass->covers(began_)));
    }
    // For a portion of this pass.
    bool knows(const QString& folder, quint64 replaced, const SidecarPass& pass) const { return has(folder, replaced) && pass.covers(began_); }
    void follow(const std::shared_ptr<const SidecarPass>& pass, const QString& folder) { pass_ = pass; passFolder_ = folder; }

private:
    bool has(const QString& folder, quint64 replaced) const { return process_ && folder_ == folder && replaced_ == replaced; }
    bool start(const QDeadlineTimer& deadline) {
        // Without an event loop, only a wait finds out that the process ended since the last request.
        if (process_ && (process_->state() == QProcess::NotRunning || process_->waitForFinished(0))) process_.reset();
        if (process_) return true;
        process_ = std::make_unique<QProcess>();
        process_->setStandardErrorFile(QProcess::nullDevice()); // as for the other decoder processes
        process_->start(program_, {QString::fromLatin1(protocol::kArgument)});
        if (process_->waitForStarted(int(std::max<qint64>(deadline.remainingTime(), 1)))) return true;
        end();
        return false;
    }
    std::nullopt_t end() {
        if (process_ && process_->state() != QProcess::NotRunning) {
            process_->kill();
            if (!process_->waitForFinished(kEndMs)) (void)process_.release(); // its destructor would wait for half a minute
        }
        process_.reset();
        return std::nullopt;
    }
    const QString program_;
    const int listingMs_;
    std::unique_ptr<QProcess> process_;
    qint64 id_{};
    QString folder_;
    quint64 replaced_{};
    Clock::time_point began_{}, listedAt_{};
    std::weak_ptr<const SidecarPass> pass_;          // the last one that was read for, and its folder
    QString passFolder_;
};

// What this app has replaced. Reads run beside writes, so what was read may be old by the time it is delivered. Every replace is added
// before its write is delivered, and an answer is delivered under the same lock that finds nothing new; so no old answer follows a
// finished write.
class Replaced {
public:
    quint64 count() const { return count_; }
    void add(const QString& sidecar) {
        const std::lock_guard lock(mutex_);
        ++count_;
        if (reading_) at_.insert(keyOf(QFileInfo(sidecar).fileName()), count_);
    }
    void startReading() { const std::lock_guard lock(mutex_); reading_ = true; }
    // Calls `answer` if none of these photos had a sidecar replaced after its count in `since`. Else returns the ones that had.
    template <typename Answer> std::vector<std::size_t> settle(const QStringList& photos, const std::vector<quint64>& since, Answer answer) {
        const std::lock_guard lock(mutex_);
        std::vector<std::size_t> old;
        if (!at_.isEmpty()) {
            for (std::size_t i = 0; i < since.size(); ++i) {
                // By name, so that another spelling of the folder isn't missed. The same name in another folder costs a second look.
                const QString photo = QFileInfo(photos[qsizetype(i)]).fileName();
                if (at_.value(keyOf(xmpName(photo))) > since[i] || at_.value(keyOf(stemName(photo))) > since[i]) old.push_back(i);
            }
        }
        if (old.empty()) { answer(); at_.clear(); reading_ = false; }
        return old;
    }
private:
    static QString keyOf(const QString& name) { return name.toCaseFolded(); }
    std::atomic<quint64> count_{};
    std::mutex mutex_;
    QHash<QString, quint64> at_;                    // by the sidecar's name, only while something is being read
    bool reading_{};
};

// ---- files -----------------------------------------------------------------------------------------------------------
// The worker says which sidecar a photo has. Whatever it answers, only a file with one of the photo's two sidecar names is touched.
bool namesASidecar(const QString& photo, const QString& name) {
    return name.compare(xmpName(photo), Qt::CaseInsensitive) == 0 || name.compare(stemName(photo), Qt::CaseInsensitive) == 0;
}
// The photo's full path, or empty when it can't have a sidecar.
QString photoPath(const QString& photo) {
    if (photo.size() > protocol::kMaxFolderLength || !QDir::isAbsolutePath(photo)) return {};
    const QString path = name_guard::absolutePath(photo);
    const QFileInfo info(path);
    if (name_guard::ambiguous({path}) || info.fileName().isEmpty() || info.fileName().size() > protocol::kMaxNameLength
        || info.suffix().compare(QLatin1String("xmp"), Qt::CaseInsensitive) == 0) return {};
    return path;
}
bool isThere(const QString& folder, const QString& sidecar) {
    if (QFileInfo::exists(folder + QLatin1Char('/') + sidecar)) return true;
#ifndef Q_OS_WIN
    return QFileInfo::exists(folder + QLatin1Char('/') + sidecar.chopped(3) + QStringLiteral("XMP"));
#else
    return false;
#endif
}
bool mayHaveSidecar(const QString& path) {
    const QFileInfo info(path);
    return isThere(info.path(), xmpName(info.fileName())) || isThere(info.path(), stemName(info.fileName()));
}
// The content is somewhere else, and reading it would fetch it.
bool isOnlineOnly(const QString& path) { return detail::isOnlineOnly(assets::detail::nativePath(path)); }
std::optional<QByteArray> contentOf(const QString& path) {
    QFile file;
    if (!detail::openSharedRead(file, path)) return std::nullopt;
    QByteArray content = file.read(protocol::kMaxBodyBytes + 1);
    if (file.error() != QFileDevice::NoError || content.size() > protocol::kMaxBodyBytes) return std::nullopt;
    return content;
}
QByteArray hashOf(const QByteArray& content) { return QCryptographicHash::hash(content, QCryptographicHash::Sha256); }
// To the device. A drive that has no such command, as some network drives, reported no error, and nothing better can be known.
bool synced(QFile& file) {
    if (const auto fault = sidecar::syncFaultForTesting.load(); fault && fault(file.fileName())) return false;
    if (!file.flush()) return false;
#ifdef Q_OS_WIN
    if (FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(file.handle())))) return true;
    const DWORD code = GetLastError();
    return code == ERROR_INVALID_FUNCTION || code == ERROR_NOT_SUPPORTED || code == ERROR_CALL_NOT_IMPLEMENTED;
#else
    int result = 0;
    do result = ::fsync(file.handle()); while (result != 0 && errno == EINTR);
    return result == 0 || errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP;
#endif
}

// The rating inside a photo, 0 for none and -1 for a rejection. Empty when nobody can tell: its format isn't searched, it is damaged, or
// it can't be read now, which `away` says: its drive is gone, another program has it locked, or its content is only online and isn't
// fetched for this.
struct Inside { std::optional<int> rating{}; bool away{}; };
Inside insideOf(const QString& path, const std::stop_token& stop) {
    if (isOnlineOnly(path)) return {{}, true};
    for (int attempt = 0; attempt < 2; ++attempt) {
        const MetaKeys keys = readMetaKeys(path, stop);
        if (keys.ratingKnown) return {int(keys.rating.value_or(0))};
        if (keys.state != MetaState::Failed) return {};
        QFile file;                                 // damaged, or can't be read?
        if (!detail::openSharedRead(file, path)) return {{}, true};
        const qint64 wanted = std::min(file.size(), MetaKeys::kMaxReadBytes);
        if (file.read(wanted).size() < wanted) return {{}, true};
    }
    return {};
}
// False when it was stopped.
bool pauseFor(int ms, const std::stop_token& stop) {
    std::mutex mutex;
    std::condition_variable_any never;
    std::unique_lock lock(mutex);
    never.wait_for(lock, stop, std::chrono::milliseconds(ms), [] { return false; });
    return !stop.stop_requested();
}

// ---- which sidecars --------------------------------------------------------------------------------------------------
struct Half { QString photo{}; QStringList sidecars{}; }; // the other photo that a shared sidecar belongs to, and what it has now
struct Found {
    Code code{Code::WorkerFailed};          // Written stands for "found"
    QString detail{};
    QStringList existing{};                 // full paths; the photo's own IMG.CR2.xmp before the shared IMG.xmp
    QString create{};                       // the full path of a new one, when there is none
    bool caseSensitive{};
    bool ambiguous{};                       // the shared name is taken by a sidecar that may be another photo's
    std::optional<Half> half{};             // of the shared one in `existing` or `create`
    bool reused{};                          // from a listing made for an earlier read
};
// Whether an answer from an earlier listing still agrees with the folder. Another program may have made or removed a sidecar since.
bool stillTrue(const QString& path, const Found& found) {
    if (found.code != Code::Written) return false;
    const QFileInfo info(path);
    const auto agrees = [&](const QString& name) {
        return !isThere(info.path(), name) || std::any_of(found.existing.begin(), found.existing.end(), [&](const QString& known) {
            return QFileInfo(known).fileName().compare(name, Qt::CaseInsensitive) == 0;
        });
    };
    return agrees(xmpName(info.fileName())) && (found.ambiguous || agrees(stemName(info.fileName())))
        && std::all_of(found.existing.begin(), found.existing.end(), [](const QString& known) { return QFileInfo::exists(known); });
}
// Whether an earlier listing was wrong about a photo that couldn't be read by it: the photo is there, or a sidecar that it names isn't.
bool isOver(const QString& path, const Found& found) {
    if (found.code == Code::Missing) return QFileInfo::exists(path);
    return found.code == Code::Written && std::any_of(found.existing.begin(), found.existing.end(), [](const QString& known) { return !QFileInfo::exists(known); });
}
// Who may be answered from an earlier listing of the folder: nobody, a few photos, whose answers the caller checks, or a portion of a pass.
enum class Reuse { Never, ForFew, ForPass };
// The requests of one operation. After some failures in a row it asks no more: a worker that can't run would use up its deadline for
// each photo of the selection.
class Session {
public:
    // `cancel`: whoever asked doesn't want to know any more. Nothing more is sent then, and the worker process stays. Only for a read.
    // `strict`: no answer comes from an earlier listing.
    Session(Worker& worker, const Options& options, Replaced& replaced, std::stop_token stop, std::stop_token cancel = {}, std::shared_ptr<const SidecarPass> pass = {}, bool strict = false)
        : worker_(worker), options_(options), replaced_(replaced), stop_(std::move(stop)), cancel_(std::move(cancel)), pass_(std::move(pass)), strict_(strict) {}
    std::optional<QJsonObject> ask(const QJsonObject& request, const QByteArray& document, QByteArray* body, int ms) {
        if (failures_ >= kMaxFailures || stop_.stop_requested() || cancelled()) return std::nullopt;
        auto answer = worker_.ask(request, document, body, ms, stop_);
        failures_ = answer ? 0 : failures_ + 1;
        return answer;
    }
    Code failure() const { return stop_.stop_requested() ? Code::Cancelled : Code::WorkerFailed; }
    bool failed() const { return failures_ > 0; }   // the last request, or it wasn't sent any more
    const std::stop_token& stop() const { return stop_; }
    bool cancelled() const { return cancel_.stop_requested(); }
    bool hasPass() const { return bool(pass_); }
    const SidecarPass* pass() const { return pass_.get(); }
    bool strict() const { return strict_; }
    const Options& options() const { return options_; }
    Replaced& replaced() const { return replaced_; }

    // `each` gets every photo of `paths` once, folder by folder. An empty path is left out. With `reuse`, an earlier listing of the
    // folder may answer; for a few photos the caller has to look whether that is stillTrue(). Found::half is there only with `halves`.
    void resolve(const QStringList& paths, const std::function<void(int photo, const Found& found)>& each, Reuse reuse = Reuse::Never, bool halves = false) {
        QHash<QString, std::vector<int>> byFolder;
        QStringList folders;
        for (int i = 0; i < paths.size(); ++i) {
            if (paths[i].isEmpty()) continue;
            const QString folder = QFileInfo(paths[i]).path();
            auto& photos = byFolder[folder];
            if (photos.empty()) folders << folder;
            photos.push_back(i);
        }
        for (const QString& folder : std::as_const(folders)) {
            const std::vector<int> photos = byFolder.value(folder);
            if (pass_) worker_.follow(pass_, folder);
            const quint64 replaced = replaced_.count(); // before the listing, so one that a write overlaps counts as out of date
            const bool reused = (reuse == Reuse::ForFew && worker_.knows(folder, replaced)) || (reuse == Reuse::ForPass && pass_ && worker_.knows(folder, replaced, *pass_));
            const auto began = Clock::now();
            for (std::size_t from = 0; from < photos.size(); from += protocol::kMaxPhotos) {
                const std::size_t to = std::min(from + protocol::kMaxPhotos, photos.size());
                QJsonArray names;
                for (std::size_t i = from; i < to; ++i) names.append(QFileInfo(paths[photos[i]]).fileName());
                const auto answer = ask({{"op", "resolve"}, {"folder", folder}, {"photos", names}, {"again", reused || from > 0}, {"halves", halves},
                                         {"pass", reuse == Reuse::ForPass}}, {}, nullptr, options_.listMs);
                const QJsonArray found = answer ? answer->value("photos").toArray() : QJsonArray();
                Found none;
                none.code = failure();
                if (answer && answer->value("error").toString().startsWith(QLatin1String("folder"))) none.code = Code::Unreadable;
                const bool usable = std::size_t(found.size()) == to - from;
                if (usable && !reused && from == 0) worker_.listed(folder, replaced, began);
                for (std::size_t i = from; i < to; ++i) {
                    const int photo = photos[i];
                    Found one = usable ? read(found.at(qsizetype(i - from)).toObject(), folder, names.at(qsizetype(i - from)).toString(),
                                              answer->value("caseSensitive").toBool()) : none;
                    one.reused = usable && reused;
                    each(photo, one);
                }
            }
        }
    }

private:
    static Found read(const QJsonObject& said, const QString& folder, const QString& photo, bool caseSensitive) {
        Found found;
        found.caseSensitive = caseSensitive;
        found.ambiguous = said.value("ambiguous").toBool();
        const auto refuse = [&found](Code code, const QString& why) { found.code = code; found.detail = why; return found; };
        if (said.value("missing").toBool()) return refuse(Code::Missing, {});
        if (said.value("none").toBool()) { found.code = Code::Written; return found; }
        if (said.contains("error")) return refuse(Code::Refused, said.value("error").toString().left(64));
        const QString base = folder.endsWith(QLatin1Char('/')) ? folder : folder + QLatin1Char('/');
        const QJsonArray existing = said.value("existing").toArray();
        const QString create = said.value("create").toString();
        bool right = existing.size() <= protocol::kMaxSidecars && existing.isEmpty() != create.isEmpty() && (create.isEmpty() || namesASidecar(photo, create));
        for (const QJsonValue& value : existing) {
            right = right && namesASidecar(photo, value.toString());
            found.existing << base + value.toString();
        }
        if (const QJsonObject other = said.value("half").toObject(); !other.isEmpty()) {
            const QString name = other.value("name").toString();
            const QJsonArray theirs = other.value("existing").toArray();
            right = right && name.size() <= protocol::kMaxNameLength && QFileInfo(name).fileName() == name && name != photo
                && stemName(name).compare(stemName(photo), Qt::CaseInsensitive) == 0 && theirs.size() <= protocol::kMaxSidecars;
            found.half = Half{base + name};
            for (const QJsonValue& value : theirs) {
                right = right && namesASidecar(name, value.toString());
                found.half->sidecars << base + value.toString();
            }
        }
        if (!right) { found.existing.clear(); return refuse(Code::WorkerFailed, QStringLiteral("the worker named another file")); }
        if (!create.isEmpty()) found.create = base + create;
        found.code = Code::Written;
        return found;
    }
    Worker& worker_;
    const Options& options_;
    Replaced& replaced_;
    std::stop_token stop_, cancel_;
    std::shared_ptr<const SidecarPass> pass_;
    const bool strict_;
    int failures_{};
};

// ---- what sidecars say -----------------------------------------------------------------------------------------------
struct Said : PhotoMarks { bool starsUnknown{}; }; // as in xmp::ReadResult
// From the worker's answer to `read` or `rewrite`.
std::optional<Said> marksIn(const QJsonObject& answer) {
    const auto marks = protocol::toMarks(answer.value("marks"));
    if (!marks || answer.value("refusal").toString() != QLatin1String("none")) return std::nullopt;
    Said said;
    said.known = true;
    said.marks = *marks;
    said.hasStars = answer.value("hasStars").toBool();
    said.starsUnknown = answer.value("starsUnknown").toBool();
    said.hasFlag = answer.value("hasFlag").toBool();
    said.hasLabel = answer.value("hasLabel").toBool();
    said.starsInDoubt = said.flagInDoubt = answer.value("ratingInDoubt").toBool();
    said.labelInDoubt = answer.value("labelInDoubt").toBool();
    return said;
}
// Empty when it can't be read now. An empty file may be in the middle of a save, so it doesn't count as "no marks".
std::optional<Said> saidBy(Session& session, const QString& sidecar) {
    const auto content = isOnlineOnly(sidecar) || !QFileInfo(sidecar).isFile() ? std::nullopt : contentOf(sidecar);
    if (!content || content->isEmpty()) return std::nullopt;
    const auto answer = session.ask({{"op", "read"}, {"bytes", content->size()}}, *content, nullptr, session.options().deadlineMs);
    return answer ? marksIn(*answer) : std::nullopt;
}
}
// By path, with the file as it was just before it was read: if it changes after that, the two don't match.
struct SidecarPass::Memory { QHash<QString, std::pair<fs_watch::Revision, PhotoMarks>> said; };
namespace {
constexpr qsizetype kMaxRemembered = 100000; // as many as a listing has photos
// Whether the file's last change is so old that another one would have another time.
bool restedFor(int ms, const fs_watch::Revision& file) {
#ifdef Q_OS_WIN
    FILETIME time;
    GetSystemTimePreciseAsFileTime(&time);
    const quint64 now = (quint64(time.dwHighDateTime) << 32) | time.dwLowDateTime, rest = quint64(ms) * 10000;
#else
    const quint64 now = quint64(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count()), rest = quint64(ms) * 1000000;
#endif
    return file.changed != 0 && file.changed + rest <= now; // 0: this drive doesn't keep that time
}
// For a pass: the same, but a file that is as it was isn't read again.
PhotoMarks saidInPass(Session& session, const QString& sidecar) {
    auto& memory = session.pass()->memory;
    if (!memory) memory = std::make_shared<SidecarPass::Memory>();
    const fs_watch::Revision now = fs_watch::probe(fs_watch::native(sidecar));
    const auto before = memory->said.constFind(sidecar);
    if (before != memory->said.constEnd() && now.known && before->first == now) return before->second;
    const PhotoMarks said = saidBy(session, sidecar).value_or(Said());
    if (said.known && now.regular && restedFor(session.options().restMs, now) && (before != memory->said.constEnd() || memory->said.size() < kMaxRemembered)) memory->said.insert(sidecar, {now, said});
    else memory->said.remove(sidecar);
    return said;
}
bool rejects(const PhotoMarks& m) { return m.marks.flag == xmp::Flag::Reject; }
// Also the ones that a rejection hides.
int starsOf(const PhotoMarks& m) { return m.marks.stars > 0 ? m.marks.stars : m.marks.starsBeforeReject; }
// Whether two sidecars of one photo can't both be right. One that says nothing about a mark agrees with any.
bool starsDiffer(const PhotoMarks& a, const PhotoMarks& b) {
    return a.hasStars && b.hasStars && starsOf(a) != starsOf(b) && !(rejects(a) && rejects(b));
}
bool flagsDiffer(const PhotoMarks& a, const PhotoMarks& b) {
    const auto rates = [](const PhotoMarks& m) { return m.hasStars || m.hasFlag; };
    return (rates(a) && rates(b) && rejects(a) != rejects(b)) // one of them has only stars, perhaps
        || (a.hasFlag && b.hasFlag && a.marks.flag != b.marks.flag);
}
bool labelsDiffer(const PhotoMarks& a, const PhotoMarks& b) {
    return a.hasLabel && b.hasLabel && (a.marks.label != b.marks.label || (a.marks.label == xmp::Label::Custom && a.marks.labelText != b.marks.labelText));
}
// Adds the photo's next sidecar. Its own IMG.CR2.xmp comes before the shared IMG.xmp.
void add(PhotoMarks& photo, const PhotoMarks& from) {
    photo.starsElsewhere = photo.starsElsewhere || from.starsElsewhere || (rejects(photo) && starsOf(from) > 0);
    photo.starsInDoubt = photo.starsInDoubt || from.starsInDoubt || starsDiffer(photo, from);
    photo.flagInDoubt = photo.flagInDoubt || from.flagInDoubt || flagsDiffer(photo, from);
    photo.labelInDoubt = photo.labelInDoubt || from.labelInDoubt || labelsDiffer(photo, from);
    // Stars and flag come each from the first sidecar that has them. Only a rejection doesn't mix, because it hides the stars: one that
    // comes first takes no stars from a later sidecar, and one that comes later doesn't reject a photo that has stars or a flag by then. Its
    // stars count when it kept any; else the ones inside the photo do.
    if (!photo.hasStars && !photo.hasFlag && (from.hasStars || from.hasFlag)) {
        photo.hasStars = from.hasStars;
        photo.hasFlag = from.hasFlag;
        photo.marks.stars = from.marks.stars;
        photo.marks.flag = from.marks.flag;
        photo.marks.starsBeforeReject = from.marks.starsBeforeReject;
    } else if (photo.hasFlag && !photo.hasStars && from.hasStars && !rejects(photo) && !(rejects(from) && starsOf(from) == 0)) {
        photo.hasStars = true;
        photo.marks.stars = starsOf(from);
    } else if (photo.hasStars && !photo.hasFlag && from.hasFlag && !rejects(from)) {
        photo.hasFlag = true;
        photo.marks.flag = from.marks.flag;
    }
    if (!photo.hasLabel && from.hasLabel) {
        photo.hasLabel = true;
        photo.marks.label = from.marks.label;
        photo.marks.labelText = from.marks.labelText;
    }
}

// ---- reading ---------------------------------------------------------------------------------------------------------
std::vector<PhotoMarks> readMarks(Session& session, const QStringList& photos) {
    const bool few = photos.size() <= kFewPhotos && !session.strict(), inPass = !few && session.hasPass() && !session.strict();
    std::vector<PhotoMarks> all;
    QStringList paths;
    for (const QString& photo : photos) {
        all.push_back({photo});
        paths << photoPath(photo);
        if (!few || paths.back().isEmpty() || mayHaveSidecar(paths.back())) continue;
        all.back().known = true;
        paths.back().clear();                       // nothing to ask for
    }
    QHash<QString, PhotoMarks> read;                // RAW and JPEG share one
    const auto take = [&](int index, const Found& found) {
        if (session.cancelled()) return;
        PhotoMarks& photo = all[std::size_t(index)];
        photo.known = found.code == Code::Written;
        for (const QString& path : found.existing) {
            auto said = read.constFind(path);
            if (said == read.constEnd()) said = read.insert(path, inPass ? saidInPass(session, path) : saidBy(session, path).value_or(Said()));
            photo.known = photo.known && said->known;
            if (!said->known) continue;
            photo.sidecars << path;
            add(photo, *said);
        }
    };
    // An overlay asks for one photo after the other, and a pass over a folder for one portion after the other. Listing the folder for each
    // would take minutes in a large one.
    QStringList late(paths.size());
    session.resolve(paths, [&](int index, const Found& found) {
        if (few && found.reused && !stillTrue(paths[index], found)) { late[index] = paths[index]; return; }
        take(index, found);
        // Of a portion only what couldn't be read is looked at once more. SidecarPass says how it hears of the rest.
        if (few || !found.reused || session.cancelled() || all[std::size_t(index)].known || !isOver(paths[index], found)) return;
        for (const QString& path : found.existing) read.remove(path);
        all[std::size_t(index)] = {photos[index]};
        late[index] = paths[index];
    }, few ? Reuse::ForFew : inPass ? Reuse::ForPass : Reuse::Never);
    if (std::any_of(late.begin(), late.end(), [](const QString& path) { return !path.isEmpty(); })) session.resolve(late, take);
    return all;
}

// The same, and delivers it: with each photo read again whose sidecar this app replaced meanwhile.
void readAndAnswer(Session& session, const QStringList& photos, const std::function<void(std::vector<PhotoMarks>)>& answer) {
    session.replaced().startReading();
    std::vector<quint64> since(std::size_t(photos.size()), session.replaced().count());
    std::vector<PhotoMarks> all = readMarks(session, photos);
    for (int round = 1;; ++round) {
        const auto old = session.replaced().settle(photos, since, [&] { answer(std::move(all)); });
        if (old.empty()) return;
        QStringList again;
        for (const std::size_t i : old) { again << photos[qsizetype(i)]; since[i] = session.replaced().count(); }
        if (round < kReadRounds) {
            auto now = readMarks(session, again);
            for (std::size_t i = 0; i < old.size(); ++i) all[old[i]] = std::move(now[i]);
        } else {
            for (const std::size_t i : old) all[i] = {photos[qsizetype(i)]}; // unknown, which is true whatever comes next
        }
    }
}

// ---- writing ---------------------------------------------------------------------------------------------------------
// One edit for some photos, as one operation of the journal. Every sidecar is read, edited by the worker, recorded, sealed and replaced
// in batches; the order within a batch is the contract's (OPERATION-JOURNAL.md, protocol).
class WriteRun {
public:
    WriteRun(Session& session, Kept& kept, quint64 id, const QStringList& photos, const xmp::Edit& edit) : session_(session), kept_(kept), edit_(edit) {
        result_.id = id;
        result_.photos.reserve(std::size_t(photos.size()));
        for (const QString& photo : photos) result_.photos.push_back({photo});
        own_.resize(result_.photos.size());
    }
    // Everything that can be written now. False when some sidecars may be in the middle of another program's save: finish() writes them,
    // once ready() says so, and whoever calls has time for other work until then.
    bool begin() {
        journal_ = mutation_journal::installed();
        if (!journal_) {
            result_.why = QStringLiteral("unavailable");
            for (PhotoResult& photo : result_.photos) photo.code = Code::Unrecorded;
            return true;
        }
        findTargets();
        for (std::size_t i = 0; i < targets_.size(); ++i) take(i);
        commit(batch_);
        moment_.setRemainingTime(session_.options().momentMs); // for all of them together, however many there are
        if (unfinished_.empty() && dependent_.empty()) return true;
        for (const PhotoResult& photo : result_.photos) for (const QString& name : namesFor(photo.photo)) names_.insert(name);
        return false;
    }
    // Whether the empty sidecars have content again, or their moment is over.
    bool ready() const {
        return session_.stop().stop_requested() || moment_.hasExpired() || std::none_of(unfinished_.begin(), unfinished_.end(), [this](std::size_t target) {
            const QFileInfo file(targets_[target].path);
            return file.exists() && file.size() == 0;
        });
    }
    // Whether one of these photos could share a sidecar with a photo of this write, after begin() said false. Also one that is written by
    // now: finish() says what it has, and that would be old after a later write. By name, so that another spelling of the folder isn't
    // missed.
    bool concerns(const QStringList& photos) const {
        return std::any_of(photos.begin(), photos.end(), [this](const QString& photo) {
            const auto names = namesFor(photo);
            return std::any_of(names.begin(), names.end(), [this](const QString& name) { return names_.contains(name); });
        });
    }
    // The rest, after waiting until it is ready(), and the result.
    WriteResult finish() {
        while (!ready() && pauseFor(int(std::clamp<qint64>(moment_.remainingTime(), 1, kPollMs)), session_.stop())) {}
        waited_ = true;
        for (const std::size_t target : std::exchange(unfinished_, {})) take(target);
        for (const std::size_t target : std::exchange(dependent_, {})) take(target);
        commit(batch_);
        // Without all outcomes the record stays open, and the next start finds out from the disk what happened.
        if (record_ && !lost_)
            record_->finish(refused_ ? journal::State::Failed : session_.stop().stop_requested() ? journal::State::Cancelled : journal::State::Completed);
        if (record_ && !lost_) release();
        for (std::size_t i = 0; i < result_.photos.size(); ++i) {
            PhotoResult& photo = result_.photos[i];
            PhotoMarks now;                         // what a read would say
            for (const std::size_t target : own_[i]) {
                const auto& said = targets_[target].said;
                if (!said) continue;
                photo.sidecars << targets_[target].path;
                add(now, *said);
            }
            if (sidecar::landed(photo.code)) {
                photo.marks = now.marks;
                photo.hasStars = now.hasStars;
                photo.hasFlag = now.hasFlag;
                photo.hasLabel = now.hasLabel;
                photo.starsInDoubt = now.starsInDoubt;
                photo.flagInDoubt = now.flagInDoubt;
                photo.labelInDoubt = now.labelInDoubt;
                photo.starsUnread = std::any_of(own_[i].begin(), own_[i].end(), [this](std::size_t target) { return targets_[target].starsUnread; });
            }
            ++(photo.code == Code::Unchanged ? result_.unchanged : sidecar::landed(photo.code) ? result_.written : result_.failed);
            MetadataKeyCache::instance().invalidate(directory_scan::keyFor(photo.photo));
        }
        for (const Target& target : targets_) {
            if (!target.half || !target.said) continue;
            PhotoMarks half{target.half->photo, true};
            QStringList sidecars = target.half->sidecars;
            if (!sidecars.contains(target.path)) sidecars << target.path; // it is new
            for (const QString& path : std::as_const(sidecars)) {
                const auto said = path == target.path ? target.said : saidBy(session_, path);
                half.known = half.known && said;
                if (!said) continue;
                half.sidecars << path;
                add(half, *said);
            }
            MetadataKeyCache::instance().invalidate(directory_scan::keyFor(half.photo));
            result_.halves.push_back(std::move(half));
        }
        return std::move(result_);
    }

private:
    struct Target {
        QString path;
        bool exists{};
        std::vector<int> photos{};
        std::optional<Half> half{};         // another photo that it belongs to, if that one isn't in this write
        std::optional<Said> said{};         // once it has the edit
        bool starsUnread{};                 // as in PhotoResult
    };
    struct Item {
        std::size_t target{};
        journal::ItemIntent intent{};
        QByteArray bytes{}, readHash{};     // the new content, and the checksum of what it was made from
        Said said{};                        // what the new content says
    };

    // The two names that a sidecar of this photo can have.
    static std::array<QString, 2> namesFor(const QString& photo) {
        const QString name = QFileInfo(photo).fileName();
        return {xmpName(name).toCaseFolded(), stemName(name).toCaseFolded()};
    }
    void findTargets() {
        QStringList paths;
        for (PhotoResult& photo : result_.photos) {
            paths << photoPath(photo.photo);
            if (paths.back().isEmpty()) photo.code = Code::BadPath;
        }
        QHash<QString, std::size_t> known;
        session_.resolve(paths, [&](int photo, const Found& found) {
            if (found.code != Code::Written) {
                result_.photos[std::size_t(photo)].code = found.code;
                result_.photos[std::size_t(photo)].detail = found.detail;
                return;
            }
            result_.photos[std::size_t(photo)].code = Code::Unchanged;      // until settle() says more
            for (const QString& path : found.existing.isEmpty() ? QStringList{found.create} : found.existing) {
                const QString key = found.caseSensitive ? path : path.toCaseFolded();
                const auto at = known.constFind(key);
                const std::size_t target = at == known.constEnd() ? targets_.size() : *at;
                if (at == known.constEnd()) { known.insert(key, target); targets_.push_back({path, !found.existing.isEmpty()}); }
                targets_[target].photos.push_back(photo);
                own_[std::size_t(photo)].push_back(target);
                if (found.half && QFileInfo(path).fileName().compare(stemName(QFileInfo(paths[photo]).fileName()), Qt::CaseInsensitive) == 0) targets_[target].half = found.half;
            }
        }, Reuse::Never, true);
        for (Target& target : targets_)     // a clear pair has only these two
            if (target.half && std::any_of(target.photos.begin(), target.photos.end(), [&](int photo) { return paths[photo].compare(target.half->photo, Qt::CaseInsensitive) == 0; })) target.half.reset();
    }
    // One sidecar: prepared, and written with its batch.
    void take(std::size_t target) {
        if (session_.stop().stop_requested()) return settle(target, Code::Cancelled);
        if (refused_) return settle(target, Code::Unrecorded);
        if (auto item = prepare(target)) {
            bytes_ += item->bytes.size();
            batch_.push_back(std::move(*item));
        }
        if (batch_.size() >= journal::kMaxIntentBatch || bytes_ >= kBatchBytes) commit(batch_);
    }
    // What became of one sidecar, for every photo it describes: the first failure, or what is most worth saying.
    void settle(std::size_t target, Code code, const QString& detail = {}, const QString& help = {}) {
        const auto weight = [](Code one) { return one == Code::WrittenOverEdit ? 4 : one == Code::WrittenNotChecked ? 3 : one == Code::Unconfirmed ? 2 : one == Code::Written ? 1 : 0; };
        for (const int index : targets_[target].photos) {
            PhotoResult& photo = result_.photos[std::size_t(index)];
            if (!sidecar::landed(photo.code) || (sidecar::landed(code) && weight(code) <= weight(photo.code))) continue;
            photo.code = code;
            photo.detail = detail;
            photo.help = help;
        }
    }

    // Reads one sidecar and has it edited. Empty when there is nothing to write; the target is settled then.
    std::optional<Item> prepare(std::size_t index) {
        const Target& target = targets_[index];
        const auto none = [&](Code code, const QString& why = {}, const QString& help = {}) { settle(index, code, why, help); return std::optional<Item>(); };
        // A program that saves makes the file empty first. Replaced now, the rest of its save would go into the file that we remove.
        const auto unfinished = [&](const QString& why, const QString& help = {}) {
            if (waited_) return none(Code::Changed, why, help);
            unfinished_.push_back(index);
            return std::optional<Item>();
        };
        // The snapshot comes before the content, so a change in between is noticed when the item is sealed.
        std::error_code error;
        const auto before = detail::readTarget(assets::detail::nativePath(target.path), error);
        if (error || (!before && copy_safety::presenceOf(target.path) != copy_safety::Presence::Gone)) return none(Code::Unreadable);
        if (bool(before) != target.exists) return none(Code::Changed, target.exists ? QStringLiteral("gone") : QStringLiteral("appeared"));
        QByteArray document;
        if (before) {
            if (before->kind != TargetKind::File || before->link || !QFileInfo(target.path).isFile()) return none(Code::NotAFile); // a pipe, too
            if (before->bytes > std::uintmax_t(protocol::kMaxBodyBytes)) return none(Code::Refused, QStringLiteral("too-large"));
            if (!QFileInfo(target.path).isWritable()) return none(Code::ReadOnly);
            const auto content = contentOf(target.path);
            if (!content) return none(Code::Unreadable);
            if (content->size() != qsizetype(before->bytes)) return unfinished(QStringLiteral("while it was read"));
            if (content->isEmpty())
                return unfinished(QStringLiteral("empty"), QCoreApplication::translate("Sidecar", "Its sidecar file is empty. Another program may be saving it at this moment, so mark the photo again in a moment. If the file stays empty, delete it: it ends in .xmp."));
            document = *content;
        }

        QJsonObject request{{"op", "rewrite"}, {"bytes", document.size()}};
        protocol::putEdit(request, edit_);
        Item item;
        item.target = index;
        auto answer = session_.ask(request, document, &item.bytes, session_.options().deadlineMs);
        // Stars that nobody asked for, in this edit or in an earlier one, which is in the sidecar by now. A rejection that says there were
        // none would hide the photo's own at its end. And a pick doesn't end a rejection that is inside a photo, as long as no sidecar
        // says anything about the stars.
        const bool rejects = edit_.flag == xmp::Flag::Reject;
        if (answer && edit_.flag && !edit_.stars && answer->value("refusal").toString() == QLatin1String("none") && !answer->value("hadStars").toBool()
            && (!rejects || answer->value("changed").toBool())) {
            const bool unknown = answer->value("hadUnknown").toBool();
            const There there = starsThere(index, rejects || unknown);
            if (there.sidecarUnknown && !waited_ && (there.stars == 0 || !rejects)) {
                dependent_.push_back(index);
                return std::nullopt;
            }
            if (rejects && there.stars == 0) {
                if (there.sidecarUnknown) return none(there.workerFailed ? session_.failure() : Code::Unreadable, QStringLiteral("another sidecar"));
                if (there.photoAway && !there.photoHere && !unknown) // one photo is enough, and so is a rejection that is there already
                    return none(Code::Unreadable, QStringLiteral("photo"), QCoreApplication::translate("Sidecar", "Glancelot can't read this photo now, so it can't tell which stars to keep. Check that its drive is connected and that the file is on this computer, then reject the photo again."));
            }
            // Where nobody can tell, it never counts as 0 stars. A rejection says then that they aren't known, and its end takes the rating out.
            // Only a rejection inside a file needs a number to end, and the person is told.
            const bool certain = !there.sidecarUnknown && !there.photoUnknown && !there.halfUnknown;
            const bool number = there.stars > 0 ? rejects || unknown || there.rejected : there.rejected && !rejects;
            if (number) request["photoStars"] = there.stars;
            else if (there.stars == 0 && (!certain || there.starsElsewhere) && (rejects || unknown)) request["starsUnknown"] = true;
            targets_[index].starsUnread = number && there.stars == 0 && !certain;
            if (number || request.contains("starsUnknown")) answer = session_.ask(request, document, &item.bytes, session_.options().deadlineMs);
        }
        if (!answer) return none(session_.failure());
        const QString refusal = answer->value("refusal").toString();
        if (refusal.isEmpty()) return none(Code::WorkerFailed, answer->value("error").toString().left(64));
        if (refusal != QLatin1String("none")) return none(Code::Refused, refusal.left(64));
        const auto said = marksIn(*answer);
        const bool changed = answer->value("changed").toBool();
        if (!said || changed == item.bytes.isEmpty()) return none(Code::WorkerFailed, QStringLiteral("an answer that makes no sense"));
        item.said = *said;
        if (!changed) { targets_[index].said = item.said; return none(Code::Unchanged); }

        item.intent.kind = journal::Kind::SidecarWrite;
        if (before) {
            item.readHash = hashOf(document);
            item.intent.source = mutation_journal::snapshotOf(*before);
            item.intent.backupPath = copy_safety::backupPathFor(item.intent.source.path);
            if (item.intent.backupPath.isEmpty()) return none(Code::Failed, QStringLiteral("no free name beside the sidecar"));
        } else {
            item.intent.source.path = target.path;
        }
        item.intent.target = item.intent.source.path;
        item.intent.partialPath = copy_safety::temporaryPathFor(item.intent.target);
        return item;
    }
    // What the photos of this sidecar show, which says no stars itself: the stars that one of them has in another sidecar, also behind a
    // rejection, or else inside. And whether one of them is rejected only inside. What this write did to its other sidecars by now
    // changes nothing, because a rejection keeps their stars. With `onlyStars`, the first stars end the search.
    struct There {
        int stars{};
        bool rejected{};
        bool photoHere{}, photoAway{};              // of the photos that were passed, one could be read, and one couldn't
        bool photoUnknown{}, halfUnknown{};         // nobody can tell what is inside one of them, or about the other half
        bool starsElsewhere{};                      // the other half has stars in a sidecar of its own, so a 0 here would contradict them
        bool sidecarUnknown{}, workerFailed{};
    };
    There starsThere(std::size_t index, bool onlyStars) {
        const Target& target = targets_[index];
        There there;
        const auto lookInside = [&](const QString& photo, bool& unknown) {
            const Inside inside = insideOf(photo, session_.stop());
            unknown = unknown || !inside.rating;
            there.rejected = there.rejected || inside.rating.value_or(0) < 0;
            if (there.stars == 0) there.stars = std::max(0, inside.rating.value_or(0));
            return !inside.away;
        };
        const auto saysStars = [](const Said& said) { return said.hasStars && !said.starsUnknown; };
        for (const bool first : {true, false}) {                    // the photos that show what this sidecar says come first
            for (const int photo : target.photos) {
                const auto& own = own_[std::size_t(photo)];
                if ((own.front() == index) != first) continue;
                PhotoMarks now;
                int hidden = 0;
                const bool known = own.size() < 2 || std::all_of(own.begin(), own.end(), [&](std::size_t one) {
                    auto said = saidBy(session_, targets_[one].path);
                    if (!said) return false;
                    said->hasStars = saysStars(*said);
                    add(now, *said);
                    if (said->hasStars && hidden == 0) hidden = starsOf(*said);
                    return true;
                });
                if (!known) { there.sidecarUnknown = true; there.workerFailed = there.workerFailed || session_.failed(); continue; }
                if (!now.hasStars && hidden == 0) (lookInside(result_.photos[std::size_t(photo)].photo, there.photoUnknown) ? there.photoHere : there.photoAway) = true;
                else if (there.stars == 0) there.stars = now.hasStars ? starsOf(now) : hidden;
                if (onlyStars && there.stars > 0) return there;
            }
            // The other half counts with what is inside it, unless it has a sidecar of its own with stars, which stay there, or one that
            // can't be read.
            if (!target.half) continue;
            QStringList own = target.half->sidecars;
            own.removeAll(target.path);
            if (own.isEmpty() != first) continue;
            bool inside = true;
            for (const QString& path : std::as_const(own)) {
                const auto said = saidBy(session_, path);
                there.halfUnknown = there.halfUnknown || !said;
                there.starsElsewhere = there.starsElsewhere || (said && saysStars(*said));
                inside = inside && said && !saysStars(*said);
            }
            if (inside) lookInside(target.half->photo, there.halfUnknown);
            if (onlyStars && there.stars > 0) return there;
        }
        return there;
    }

    void refuse(const journal::Status& status, std::vector<Item>& batch) {
        refused_ = true;
        result_.why = journal_->reason(status);
        for (const Item& item : batch) settle(item.target, Code::Unrecorded, status.detail);
        batch.clear();
    }
    void commit(std::vector<Item>& batch) {
        bytes_ = 0;
        if (batch.empty()) return;
        if (!record_) {
            journal::OperationHeader header;
            header.kind = journal::Kind::SidecarWrite;
            header.origin = QStringLiteral("command");
            header.scope = QStringLiteral("file");
            header.itemCount = quint32(targets_.size());
            for (const Target& target : targets_) header.totalPathBytes += 5 * (mutation_journal::pathBytes(target.path) + 32); // its own, the temporary and the held name, the preimage's
            journal::Status status;
            record_ = journal_->begin(header, &status);
            if (!record_) return refuse(status, batch);
        }
        std::vector<journal::ItemIntent> intents;
        for (Item& item : batch) {
            item.intent.index = next_++;
            if (!item.readHash.isEmpty()) item.intent.preimagePath = record_->preimagePathFor(item.intent.index);
            intents.push_back(item.intent);
        }
        if (const journal::Status status = record_->intents(intents); status.code != journal::Code::Ok) return refuse(status, batch);
        std::vector<journal::ItemOutcome> done;
        for (Item& item : batch) {
            if (refused_ || session_.stop().stop_requested()) {
                done.push_back({item.intent.index, journal::Outcome::Cancelled, {}, {}, {}, 0, {}});
                settle(item.target, refused_ ? Code::Unrecorded : Code::Cancelled);
            } else if (auto outcome = write(item)) {
                done.push_back(std::move(*outcome));
            }
        }
        if (!done.empty() && !lost_ && record_->outcomes(done).code != journal::Code::Ok) lose();
        batch.clear();
    }
    // The journal stopped working partway. What it can't take back stays open for the next start, and nothing more is written.
    void lose() {
        lost_ = refused_ = true;
        if (result_.why.isEmpty()) result_.why = journal_->reason({journal::Code::Unwritable, {}});
    }

    // One sidecar whose intent is on the disk. A failure is recorded here, before the temporary copy goes; what worked is returned.
    std::optional<journal::ItemOutcome> write(const Item& item) {
        const journal::ItemIntent& intent = item.intent;
        const bool exists = !item.readHash.isEmpty();
        bool made = false;                          // the temporary copy is this item's
        const auto fail = [&](Code code, journal::Outcome outcome, const QString& why) {
            if (record_->outcomes({{intent.index, outcome, {}, {}, {}, 0, why}}).code != journal::Code::Ok) lose();
            else if (made) QFile::remove(intent.partialPath);
            settle(item.target, code, why);
            return std::nullopt;
        };
        {
            QFile partial(intent.partialPath);
            made = partial.open(QIODevice::WriteOnly | QIODevice::NewOnly);
            if (!made || partial.write(item.bytes) != item.bytes.size() || !synced(partial)) {
                const QString why = partial.errorString();
                partial.close();
                return fail(Code::Failed, journal::Outcome::Failed, why);
            }
        }
        if (const journal::Status sealed = record_->seal(intent.index); sealed.code != journal::Code::Ok) {
            if (sealed.code == journal::Code::Conflict) return fail(Code::Changed, journal::Outcome::Changed, sealed.detail);
            result_.why = journal_->reason(sealed);
            return fail(Code::Unrecorded, journal::Outcome::Failed, sealed.detail);
        }
        // The seal compares size, time and identity. A save of the same size within one tick of the drive's clock changes none of them,
        // and the new content would undo it. The copy in the journal shows what is really being replaced.
        if (exists) {
            const auto kept = contentOf(intent.preimagePath);
            if (!kept) return fail(Code::Failed, journal::Outcome::Failed, QStringLiteral("the copy in the journal can't be read"));
            if (hashOf(*kept) != item.readHash) return fail(Code::Changed, journal::Outcome::Changed, QStringLiteral("the content changed after it was read"));
        }
        const auto written = snapshotAt(intent.partialPath);
        QString why;
        bool displaced = false;
        const bool replaced = record_->replaceInPlace(intent, &why, &displaced, session_.stop());
        session_.replaced().add(intent.target);
        if (!replaced) {
            if (displaced) return fail(Code::Failed, journal::Outcome::OriginalDisplaced, why);
            const bool taken = copy_safety::presenceOf(intent.target) == copy_safety::Presence::Present && (!exists || !mutation_journal::isStill(intent.source));
            return fail(taken ? Code::Changed : Code::Failed, taken ? journal::Outcome::Changed : journal::Outcome::Failed, why);
        }
        made = false;                               // it has the sidecar's name now
        const auto now = snapshotAt(intent.target);
        // For a new file only an error that is reported now gives a text.
        const QString folder = QFileInfo(intent.target).absolutePath();
        const bool failing = (!why.isEmpty() || !exists) && copy_safety::isInUnsavedFolder(folder);
        const bool confirmed = why.isEmpty() && !failing;
        if (failing && why.isEmpty()) why = QStringLiteral("the drive reported an error for this folder earlier");
        // A file that is still held is another program's version only if it says something else. The original can be left there too, while
        // another program has it open; the journal remembers it.
        const auto isHeld = [&] { return exists && copy_safety::presenceOf(intent.backupPath) != copy_safety::Presence::Gone; };
        bool held = isHeld();
        Code code = confirmed ? Code::Written : Code::Unconfirmed;
        const auto aside = held ? snapshotAt(intent.backupPath) : std::nullopt;
        if (held) {
            const auto content = contentOf(intent.backupPath);
            if (content ? hashOf(*content) != item.readHash : aside && aside->bytes != intent.source.bytes) code = Code::WrittenOverEdit;
            else if (!content) code = Code::WrittenNotChecked;
        }
        // Only the chain of this service's own writes can show that a file is no longer needed. In doubt it stays: one more copy, never one
        // too few.
        auto chain = kept_.end(intent.target, intent.source, item.readHash);
        if (confirmed) {
            if (chain && code == Code::Written) released_.push_back({chain->operation, chain->index, hashOf(item.bytes)});
        } else {
            if (chain && held && code != Code::WrittenOverEdit && aside && Kept::isSame(*aside, chain->last) && untouched(chain->copy)) {
                record_->removeHeld(intent, session_.stop()); // the drive didn't confirm this one either, and an earlier one is kept
                held = isHeld();
                if (!held) code = Code::Unconfirmed;
            } else {
                chain.reset();
                if (aside) chain = Kept::Chain{record_->id(), intent.index, *aside};
            }
            // It goes on only if the file in place is the one that was written.
            if (chain && written && now && Kept::isSame(*written, *now)) {
                chain->last = *now;
                chain->content = hashOf(item.bytes);
                kept_.chains.insert(intent.target, *chain);
            }
        }
        if (failing && result_.note.isEmpty() && !kept_.told.contains(folder)) {
            kept_.told.insert(folder);
            result_.note = QCoreApplication::translate("Sidecar", "Your change is saved, but the drive reported an error for the folder “%1”. Check the drive, or make a backup of your photos.").arg(glancelot::detail::displayName(QDir::toNativeSeparators(folder)));
        }
        targets_[item.target].said = item.said;
        settle(item.target, code, code == Code::Unconfirmed ? why : held ? intent.backupPath : QString());
        if (!confirmed) return journal::ItemOutcome{intent.index, journal::Outcome::Failed, {}, {}, {}, 0, why};
        journal::ItemOutcome outcome;
        outcome.index = intent.index;
        outcome.outcome = journal::Outcome::Done;
        if (now) outcome.resultIdentity = now->identity;
        outcome.undo = std::uint32_t(exists ? journal::UndoCapability::RestorePreimage : journal::UndoCapability::TrashCopy);
        return outcome;
    }
    static bool untouched(const journal::TargetSnapshot& copy) {
        const auto now = snapshotAt(copy.path);
        return now && Kept::isSame(copy, *now);
    }
    // The kept files that this write made superfluous. One that can't go now stays for the person, in the window for kept files.
    void release() {
        for (const Released& one : released_) {
            if (session_.stop().stop_requested()) return;
            (void)record_->release(one.operation, one.index, one.content.toHex());
        }
    }

    Session& session_;
    Kept& kept_;
    const xmp::Edit edit_;
    WriteResult result_;
    std::vector<std::vector<std::size_t>> own_;     // by photo: its targets, in its own order
    std::vector<Target> targets_;
    std::vector<Item> batch_;                       // prepared, and not written yet
    qsizetype bytes_{};                             // of new content in it
    std::vector<std::size_t> unfinished_;           // targets that another program may be saving. finish() writes them
    std::vector<std::size_t> dependent_;            // and those that need to know what such a one says
    QSet<QString> names_;                           // while there are any: every sidecar that a photo of this write can have
    QDeadlineTimer moment_;                         // what they get
    bool waited_{};                                 // and have had
    std::shared_ptr<mutation_journal::Journal> journal_;
    std::unique_ptr<mutation_journal::Record> record_;
    quint32 next_{};
    bool refused_{};                                // the journal takes no more, so nothing more is written
    bool lost_{};                                   // an outcome is missing in the record
    struct Released { journal::OperationId operation{}; quint32 index{}; QByteArray content{}; };
    std::vector<Released> released_;                // kept files of earlier writes, with the checksum of what the drive has now instead
};

// ---- the two threads -------------------------------------------------------------------------------------------------
struct Work {
    quint64 id{};
    bool write{};
    QStringList photos{};
    xmp::Edit edit{};
    Clock::time_point due{};                        // a write waits until then for the next key press
    std::shared_ptr<std::promise<std::vector<PhotoMarks>>> answer{}; // who waits for it, instead of the signal
    std::stop_token cancel{};                       // and waits no more
    std::shared_ptr<const SidecarPass> pass{};
    bool strict{};
};
// A queue and the thread that works on it, one item after the other, with a worker process of its own. Writes and reads have one each,
// so that a large selection doesn't hold up the rows on screen. The thread owns a share, so one that hangs in the system can be left.
struct Lane {
    Lane(Options given, std::shared_ptr<Replaced> shared) : options(std::move(given)), replaced(std::move(shared)) {}
    const Options options;
    const std::shared_ptr<Replaced> replaced;       // both lanes have the same
    std::stop_source stop;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Work> queue;
    std::size_t works{}, photos{};                  // how much waits or runs
    std::unique_ptr<QThread> thread;
    QObject* receiver{};                            // null once the service is gone
    std::function<void(const WriteResult&)> written;
    std::function<void(quint64, const std::vector<PhotoMarks>&)> read;
    bool closing{};
};
template <typename Call> void deliver(Lane& lane, Call call) {
    const std::lock_guard lock(lane.mutex);
    if (lane.receiver) QMetaObject::invokeMethod(lane.receiver, std::move(call), Qt::QueuedConnection);
}
struct Started {
    std::size_t photos{};
    std::unique_ptr<Session> session;
    std::unique_ptr<WriteRun> run;
};
void serve(Lane& lane) {
    Worker worker(lane.options.program, lane.options.listingMs);
    Kept kept;                                      // for all writes
    std::deque<Started> waiting;                    // writes that wait for another program's save, oldest first
    const auto done = [&lane](std::size_t photos) {
        const std::lock_guard lock(lane.mutex);
        --lane.works;
        lane.photos -= photos;
    };
    const auto finish = [&](Started one) {
        auto result = one.run->finish();            // the record is closed before anyone hears of it
        done(one.photos);
        deliver(lane, [call = lane.written, result = std::move(result)] { call(result); });
    };
    // Finishes the oldest one that this is true of, if there is any.
    const auto finishOne = [&](const auto& which) {
        const auto found = std::find_if(waiting.begin(), waiting.end(), [&](const Started& one) { return which(*one.run); });
        if (found == waiting.end()) return false;
        Started one = std::move(*found);
        waiting.erase(found);
        finish(std::move(one));
        return true;
    };
    for (;;) {
        if (finishOne([](const WriteRun& run) { return run.ready(); })) continue;
        QStringList next;
        {
            std::unique_lock lock(lane.mutex);
            const auto something = [&lane] { return lane.closing || !lane.queue.empty(); };
            const auto due = [&lane] { return !lane.queue.empty() && (lane.closing || !lane.queue.front().write || lane.queue.front().due <= Clock::now()); };
            if (!waiting.empty()) {                 // until the next write, or the next look at the files
                Clock::time_point until = Clock::now() + std::chrono::milliseconds(kPollMs);
                if (!lane.queue.empty()) until = std::min(until, lane.queue.front().due);
                if (!lane.wake.wait_until(lock, until, due)) continue;
            } else {
                if (!lane.wake.wait_for(lock, std::chrono::milliseconds(lane.options.idleMs), something)) {
                    lock.unlock();
                    worker.quit();
                    lock.lock();
                    lane.wake.wait(lock, something);
                }
                if (lane.queue.empty()) return;
                if (lane.queue.front().write) lane.wake.wait_until(lock, lane.queue.front().due, [&lane] { return lane.closing; });
            }
            next = lane.queue.front().photos;
        }
        // The same sidecar, so the older one goes first. Else its value would land over the newer one.
        if (finishOne([&next](const WriteRun& run) { return run.concerns(next); })) continue;
        Work work;
        {
            const std::lock_guard lock(lane.mutex); // the first one is still the same: only this thread takes any
            work = std::move(lane.queue.front());
            lane.queue.pop_front();
        }
        auto session = std::make_unique<Session>(worker, lane.options, *lane.replaced, lane.stop.get_token(), work.cancel, work.pass, work.strict);
        if (work.write) {
            auto run = std::make_unique<WriteRun>(*session, kept, work.id, work.photos, work.edit);
            const bool whole = run->begin();
            Started one{std::size_t(work.photos.size()), std::move(session), std::move(run)};
            if (whole) finish(std::move(one));
            else waiting.push_back(std::move(one));
        } else {
            if (lane.options.beforeReadForTesting) lane.options.beforeReadForTesting();
            readAndAnswer(*session, work.photos, [&](std::vector<PhotoMarks> marks) {
                done(std::size_t(work.photos.size()));
                if (work.answer) work.answer->set_value(std::move(marks));
                else deliver(lane, [call = lane.read, id = work.id, marks = std::move(marks)] { call(id, marks); });
            });
        }
    }
}
// With the mutex held.
bool push(const std::shared_ptr<Lane>& lane, Work work) {
    const std::size_t photos = std::size_t(work.photos.size());
    const bool full = lane->works >= std::size_t(SidecarService::kMaxQueued) || (lane->works > 0 && lane->photos + photos > std::size_t(lane->options.maxQueuedPhotos));
    if (lane->closing || full) return false;
    ++lane->works;
    lane->photos += photos;
    lane->queue.push_back(std::move(work));
    if (!lane->thread) {
        lane->thread.reset(QThread::create([lane] { serve(*lane); }));
        lane->thread->start();
    }
    lane->wake.notify_all();
    return true;
}
void close(Lane& lane, int ms) {
    {
        const std::lock_guard lock(lane.mutex);
        lane.closing = true;
        if (ms <= 0) lane.stop.request_stop();
        lane.wake.notify_all();
    }
    if (!lane.thread) return;                       // push() starts no other from now on
    if (ms > 0 && !lane.thread->wait(QDeadlineTimer(ms))) lane.stop.request_stop();
    if (lane.thread->wait(QDeadlineTimer(kEndMs))) lane.thread.reset();
    else (void)lane.thread.release();               // it hangs in the system; a QThread must not go while it runs
}
bool sensible(const xmp::Edit& edit) {
    return (edit.stars || edit.flag || edit.label) && (!edit.stars || (*edit.stars >= 0 && *edit.stars <= 5))
        && (!edit.label || edit.label->size() <= xmp::kMaxLabelLength);
}
Options withProgram(Options options) {
    if (options.program.isEmpty()) {
        options.program = QCoreApplication::applicationDirPath() + QStringLiteral("/glancelot-decoder");
#ifdef Q_OS_WIN
        options.program += QStringLiteral(".exe");
#endif
    }
    return options;
}
}

struct SidecarService::Private {
    explicit Private(const Options& options) : writes(std::make_shared<Lane>(options, replaced)), reads(std::make_shared<Lane>(options, replaced)) {}
    const std::shared_ptr<Replaced> replaced = std::make_shared<Replaced>(); // before the lanes, which take it
    const std::shared_ptr<Lane> writes, reads;
    quint64 lastId{};
    QHash<QString, std::vector<std::pair<quint64, xmp::Edit>>> pending; // by photo, oldest first
    bool finishing{};
    bool saidPending{};                             // what the last writesPendingChanged() was about

    void forget(const WriteResult& result) {
        for (const PhotoResult& photo : result.photos) {
            const auto edits = pending.find(photo.photo);
            if (edits == pending.end()) continue;
            std::erase_if(*edits, [&](const auto& edit) { return edit.first == result.id; });
            if (edits->empty()) pending.erase(edits);
        }
    }
};

SidecarService::SidecarService(QObject* parent, Options options) : QObject(parent), d(std::make_unique<Private>(withProgram(std::move(options)))) {
    d->writes->receiver = d->reads->receiver = this;
    d->writes->written = [this](const WriteResult& result) {
        d->forget(result);
        emit finished(result);
        QStringList photos;
        for (const PhotoResult& photo : result.photos) photos << photo.photo;
        emit pendingChanged(photos);
        tellPending();
    };
    d->reads->read = [this](quint64 id, const std::vector<PhotoMarks>& marks) { emit marksRead(id, marks); };
    if (auto* app = QCoreApplication::instance()) connect(app, &QCoreApplication::aboutToQuit, this, &SidecarService::finishQueue);
}
SidecarService::~SidecarService() {
    for (const auto& lane : {d->writes, d->reads}) {
        const std::lock_guard lock(lane->mutex);
        lane->receiver = nullptr;
    }
    finishQueue();
}
void SidecarService::finishQueue() {
    const auto began = Clock::now();
    if (!std::exchange(d->finishing, true)) emit finishing();
    const auto spent = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - began).count();
    const int ms = d->writes->options.closeMs;
    close(*d->reads, 0);
    close(*d->writes, ms > 0 ? int(std::max<qint64>(ms - spent, 1)) : ms); // who hangs there doesn't add to the wait for the photos' drive
}

quint64 SidecarService::write(const QStringList& photos, const xmp::Edit& edit) {
    if (photos.isEmpty() || photos.size() > kMaxPhotos || !sensible(edit)) return 0;
    quint64 id = 0;
    std::optional<xmp::Edit> joined;
    {
        Lane& lane = *d->writes;
        const std::lock_guard lock(lane.mutex);
        // Only the last one, so that the order of the edits stays: another photo's write in between may go to the same sidecar.
        if (!lane.closing && !lane.queue.empty() && lane.queue.back().photos == photos) {
            Work& last = lane.queue.back();
            last.edit = sidecar::combined(last.edit, edit);
            joined = last.edit;
            id = last.id;
        } else if (push(d->writes, {d->lastId + 1, true, photos, edit, Clock::now() + std::chrono::milliseconds(lane.options.settleMs)})) {
            id = ++d->lastId;
        }
    }
    if (id == 0) return 0;
    for (const QString& photo : photos) {
        auto& edits = d->pending[photo];
        const auto same = std::find_if(edits.begin(), edits.end(), [id](const auto& known) { return known.first == id; });
        if (same == edits.end()) edits.push_back({id, joined ? *joined : edit});
        else if (joined) same->second = *joined;
    }
    emit pendingChanged(photos);
    tellPending();
    return id;
}
bool SidecarService::writesPending() const { return !d->pending.isEmpty(); }
// Only when it changed. Whoever hears of a finished write may have asked for another one by now.
void SidecarService::tellPending() {
    if (std::exchange(d->saidPending, writesPending()) != writesPending()) emit writesPendingChanged();
}
std::optional<xmp::Edit> SidecarService::pendingEdit(const QString& photo) const {
    const auto edits = d->pending.constFind(photo);
    if (edits == d->pending.constEnd()) return std::nullopt;
    xmp::Edit all;
    for (const auto& edit : *edits) all = sidecar::combined(all, edit.second);
    return all;
}
quint64 SidecarService::read(const QStringList& photos, bool strict) {
    if (photos.isEmpty()) return 0;
    const std::lock_guard lock(d->reads->mutex);
    return push(d->reads, {d->lastId + 1, false, photos, {}, {}, {}, {}, {}, strict}) ? ++d->lastId : 0;
}
SidecarService::Reader SidecarService::reader(std::shared_ptr<const SidecarPass> pass, bool strict) const {
    return [lane = d->reads, pass = std::move(pass), strict](const QStringList& photos, std::stop_token cancel) -> std::vector<PhotoMarks> {
        // Most photos have no sidecar. That is found out here, without waiting for the other thread. But where capital letters count, an
        // IMG.Xmp is only found in a listing, so a strict reader always asks for one.
        if (photos.isEmpty()) return {};
        if (!strict && photos.size() <= kFewPhotos && std::none_of(photos.begin(), photos.end(), [](const QString& photo) {
                const QString path = photoPath(photo);
                return path.isEmpty() || mayHaveSidecar(path);
            })) {
            std::vector<PhotoMarks> none;
            for (const QString& photo : photos) none.push_back({photo, true});
            return none;
        }
        const auto answer = std::make_shared<std::promise<std::vector<PhotoMarks>>>();
        auto marks = answer->get_future();
        {
            const std::lock_guard lock(lane->mutex);
            if (!push(lane, {0, false, photos, {}, {}, answer, cancel, pass, strict})) return {};
        }
        while (marks.wait_for(std::chrono::milliseconds(kPollMs)) != std::future_status::ready) if (cancel.stop_requested()) return {};
        if (cancel.stop_requested()) return {};     // it may have been left in the middle
        return marks.get();
    };
}
}
