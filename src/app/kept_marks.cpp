#include "kept_marks.hpp"
#include "../core/read_target.hpp"
#include "../core/same_file.hpp"
#include "copy_safety.hpp"
#include "directory_scan.hpp"
#include "file_lock.hpp"
#include "name_guard.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <utility>

namespace glancelot::kept_marks {
namespace {
namespace fs = std::filesystem;
constexpr int kVersion = 1;
constexpr int kMostFiles = 999;
constexpr qint64 kMostBytes = qint64(256) << 20;
constexpr qsizetype kMostPath = 32768;              // as in the recovery record
constexpr int kReadAtOnce = 2048;                   // photos whose sidecars are asked for together
constexpr qint64 kClockMs = 2000;                   // the clock of a drive may be this coarse
constexpr qint64 kLastMs = 253402300799999;         // the end of the year 9999
const QByteArray kMagic = "glancelot-marks-to-save ";
const QString kName = QStringLiteral("marks-to-save-");
const QString kLate = QStringLiteral("marks-saved-late");

// The rules for a path in the journal, and nothing here takes a sidecar for a photo.
bool isPhotoPath(const QString& path) {
    return !path.isEmpty() && path.size() <= kMostPath && !path.contains(QChar(0)) && QDir::isAbsolutePath(path) && path == QDir::cleanPath(path)
        && !name_guard::ambiguous({path}) && !path.endsWith(QLatin1Char('/')) && !path.endsWith(QLatin1String(".xmp"), Qt::CaseInsensitive);
}
// A JSON number is a double, which doesn't hold all of these.
QJsonArray numbersOf(const SeenFile& file) {
    return {QString::number(file.identity.volume), QString::number(file.identity.file), QString::number(file.born), QString::number(file.changed),
            QString::number(file.modified), QString::number(quint64(file.bytes)), file.link};
}
bool readNumbers(const QJsonValue& value, SeenFile& file) {
    if (value.isUndefined()) return true;           // nobody knew
    const QJsonArray all = value.toArray();
    if (all.size() != 7 || !all[6].isBool()) return false;
    std::array<bool, 6> good{};
    file.identity.volume = all[0].toString().toULongLong(&good[0]);
    file.identity.file = all[1].toString().toULongLong(&good[1]);
    file.born = all[2].toString().toULongLong(&good[2]);
    file.changed = all[3].toString().toULongLong(&good[3]);
    file.modified = all[4].toString().toLongLong(&good[4]);
    file.bytes = std::uintmax_t(all[5].toString().toULongLong(&good[5]));
    file.link = all[6].toBool();
    file.known = true;
    return std::all_of(good.begin(), good.end(), [](bool one) { return one; });
}
// -1 if it isn't a whole number from 0 to `most`.
template <typename Number> Number wholeNumber(const QJsonValue& value, Number most) {
    const double number = value.toDouble(-1);
    return number >= 0 && number <= double(most) && number == double(Number(number)) ? Number(number) : Number(-1);
}
// Stars, flag and label, each only if it is there. False if one of them can't be.
template <typename Marks> bool readMarks(const QJsonObject& from, Marks& to) {
    if (from.contains("stars")) { to.stars = wholeNumber(from["stars"], 5); if (*to.stars < 0) return false; }
    if (from.contains("flag")) { const int flag = wholeNumber(from["flag"], int(xmp::Flag::Reject)); if (flag < 0) return false; to.flag = xmp::Flag(flag); }
    if (from.contains("label")) { to.label = from["label"].toString(); if (!from["label"].isString()) return false; }
    return true;
}
bool isNothing(const xmp::Edit& edit) { return !edit.stars && !edit.flag && !edit.label; }
void inOrder(std::vector<Mark>& marks) { std::stable_sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.at < b.at; }); }
int sumOf(int a, int b) { return int(std::min<qint64>(qint64(a) + b, std::numeric_limits<int>::max())); }
QByteArray sumOf(const QByteArray& body) { return QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex(); }
}

xmp::Edit leftOf(xmp::Edit older, const xmp::Edit& newer) {
    if (newer.stars || newer.flag == xmp::Flag::Reject) older.stars.reset();
    if (newer.flag || (newer.stars && older.flag == xmp::Flag::Reject)) older.flag.reset();
    if (newer.label) older.label.reset();
    return older;
}
bool isAfter(const Mark& later, const Mark& earlier) {
    const qint64 apart = later.at - earlier.at, moved = std::abs(later.clock - earlier.clock);
    return apart >= 0 && (moved <= kClockMs || moved <= apart);
}
bool endOlder(std::vector<Mark>& kept, const QHash<QString, SeenFile>& photos, const xmp::Edit& newer, qint64 at) {
    using namespace glancelot::detail;
    bool news = false;
    for (Mark& mark : kept) {
        if (mark.at > at || !mark.seen.known) continue; // what nobody saw is never written
        const auto photo = photos.constFind(directory_scan::keyFor(mark.photo));
        if (photo == photos.constEnd()) continue;
        const bool listed = mark.seen.identity.file == 0 || photo->identity.file == 0;
        const auto canBe = [&](Numbers worth) {
            const SeenMatch found = matchSeen(mark.seen, *photo, [worth] { return worth; }, kBornTravels, true);
            return found == SeenMatch::Same || (found == SeenMatch::Changed && listed);
        };
        if (!canBe(Numbers::Lasting) && !canBe(Numbers::Unsure)) continue;
        const xmp::Edit left = leftOf(mark.edit, newer);
        news = news || left.stars != mark.edit.stars || left.flag != mark.edit.flag || left.label != mark.edit.label;
        mark.edit = left;
    }
    std::erase_if(kept, [](const Mark& mark) { return isNothing(mark.edit); });
    return news;
}

QByteArray encode(const Found& kept) {
    QJsonArray folders, marks;
    QHash<QString, int> known;
    for (const Mark& mark : kept.marks) {
        const qsizetype cut = mark.photo.lastIndexOf(QLatin1Char('/')) + 1;
        const QString folder = mark.photo.left(cut);
        auto at = known.constFind(folder);
        if (at == known.constEnd()) { at = known.insert(folder, int(folders.size())); folders.append(folder); }
        QJsonObject one{{"folder", *at}, {"name", mark.photo.mid(cut)}, {"at", double(mark.at)}};
        if (mark.edit.stars) one["stars"] = *mark.edit.stars;
        if (mark.edit.flag) one["flag"] = int(*mark.edit.flag);
        if (mark.edit.label) one["label"] = *mark.edit.label;
        if (mark.seen.known) one["file"] = numbersOf(mark.seen);
        QJsonObject before;
        if (mark.before.stars) before["stars"] = *mark.before.stars;
        if (mark.before.flag) before["flag"] = int(*mark.before.flag);
        if (mark.before.label) before["label"] = *mark.before.label;
        if (mark.before.inside) before["inside"] = *mark.before.inside - kNoRating; // from 0
        if (!before.isEmpty()) one["before"] = before;
        if (mark.clock > 0) one["clock"] = double(mark.clock);
        marks.append(one);
    }
    QJsonObject root{{"folders", folders}, {"marks", marks}, {"left", kept.left}};
    if (kept.waiting) root["waiting"] = true;
    const QByteArray body = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return kMagic + QByteArray::number(kVersion) + ' ' + sumOf(body) + '\n' + body;
}
std::optional<Found> decode(const QByteArray& bytes, bool* newer) {
    if (newer) *newer = false;
    const qsizetype end = bytes.indexOf('\n');
    if (!bytes.startsWith(kMagic) || end < 0) return std::nullopt;
    const QList<QByteArray> head = bytes.mid(kMagic.size(), end - kMagic.size()).split(' ');
    bool number = false;
    const int version = head[0].toInt(&number);
    if (!number || version < 1) return std::nullopt;
    if (version > kVersion) { if (newer) *newer = true; return std::nullopt; }
    const QByteArray body = bytes.mid(end + 1);
    if (head.size() != 2 || head[1] != sumOf(body)) return std::nullopt;
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    const QJsonArray folders = root["folders"].toArray(), marks = root["marks"].toArray();
    Found found;
    found.left = wholeNumber(root["left"], std::numeric_limits<int>::max());
    found.waiting = root["waiting"].toBool();
    if (found.left < 0 || marks.isEmpty() || std::size_t(marks.size()) > kMost) return std::nullopt;
    found.marks.reserve(std::size_t(marks.size()));
    for (const auto& value : marks) {
        const QJsonObject one = value.toObject();
        const int folder = wholeNumber(one["folder"], int(folders.size()) - 1);
        const QString name = one["name"].toString();
        if (folder < 0 || name.isEmpty() || name.contains(QLatin1Char('/'))) return std::nullopt;
        Mark mark{folders[folder].toString() + name};
        mark.at = wholeNumber(one["at"], kLastMs);  // one in the future is no damage: the clock can have been wrong. check() knows
        if (mark.at < 0 || !isPhotoPath(mark.photo) || !readNumbers(one["file"], mark.seen)) return std::nullopt;
        if (!readMarks(one, mark.edit) || isNothing(mark.edit) || (mark.edit.label && mark.edit.label->size() > xmp::kMaxLabelLength)) return std::nullopt;
        const QJsonObject before = one["before"].toObject();
        if (!readMarks(before, mark.before)) return std::nullopt;
        if (before.contains("inside")) {
            const int inside = wholeNumber(before["inside"], 5 - kNoRating);
            if (inside < 0) return std::nullopt;
            mark.before.inside = inside + kNoRating;
        }
        if (one.contains("clock") && (mark.clock = wholeNumber(one["clock"], kLastMs)) < 0) return std::nullopt;
        found.marks.push_back(std::move(mark));
    }
    return found;
}

// ---- the files
Store::Store(QString folder) : folder_(std::move(folder)) {}
Store::~Store() = default;
QString Store::pathOf(int number) const { return QDir(folder_).filePath(kName + QString::number(number) + QStringLiteral(".json")); }
std::unique_ptr<FileLock> Store::lockOf(int number) const {
    auto lock = std::make_unique<FileLock>(QDir(folder_).filePath(kName + QString::number(number) + QStringLiteral(".lock")));
    return lock->acquire(0) ? std::move(lock) : nullptr;
}
std::vector<int> Store::numbers() const {
    std::vector<int> all;
    for (const QString& name : QDir(folder_).entryList({kName + QStringLiteral("*.json")}, QDir::Files)) {
        bool good = false;
        const int number = name.mid(kName.size()).chopped(5).toInt(&good);
        if (good && number > 0 && number <= kMostFiles && QFileInfo(pathOf(number)).fileName() == name) all.push_back(number);
    }
    std::sort(all.begin(), all.end());
    return all;
}
std::optional<std::vector<Mark>> Store::others() const {
    std::vector<Mark> all;
    for (const int number : numbers()) {
        if (mine_.contains(number)) continue;
        QFile file(pathOf(number));
        bool open = file.open(QIODevice::ReadOnly);
        for (int attempt = 1; attempt < 5 && !open && file.exists(); ++attempt) { // its window may be replacing it
            QThread::msleep(quint32(20 * attempt));
            open = file.open(QIODevice::ReadOnly);
        }
        if (!open && !file.exists()) continue;  // its marks have been saved
        bool newer = false;
        auto found = open && file.size() <= kMostBytes ? decode(file.readAll(), &newer) : std::nullopt;
        if (!found && !newer) return std::nullopt;
        if (found) std::move(found->marks.begin(), found->marks.end(), std::back_inserter(all));
    }
    return all;
}
void Store::noteLate(qint64 at) {
    QFile file(QDir(folder_).filePath(kLate));
    if (file.open(QIODevice::WriteOnly)) file.write(QByteArray::number(at));
}
qint64 Store::lastLate() const {
    QFile file(QDir(folder_).filePath(kLate));
    if (!file.exists()) return -1;
    bool good = false;
    const qint64 at = file.open(QIODevice::ReadOnly) ? file.read(32).toLongLong(&good) : 0;
    return good ? at : std::numeric_limits<qint64>::max(); // another window may be writing it, and until it can be read it may be now
}
Found Store::load() {
    // What a window has left that ended while it was writing its file: the new one, before it got its name. It names photos too. Such a name
    // ends in six random letters. One without a capital stays, because a person can have chosen it.
    static const QRegularExpression unnamed(QStringLiteral("^%1([1-9][0-9]{0,2})\\.json\\.(?=[a-z]*[A-Z])[A-Za-z]{6}$").arg(kName));
    for (const QString& name : QDir(folder_).entryList({kName + QStringLiteral("*.json.*")}, QDir::Files | QDir::Hidden)) {
        const auto match = unnamed.match(name);
        if (match.hasMatch() && lockOf(match.captured(1).toInt())) QFile::remove(QDir(folder_).filePath(name)); // else its window is still there
    }
    std::vector<Found> all;
    for (const int number : numbers()) {
        auto lock = lockOf(number);
        if (!lock) continue;                        // its window is still there
        QFile file(pathOf(number));
        if (!file.open(QIODevice::ReadOnly)) continue;
        bool newer = false;
        auto found = file.size() > kMostBytes ? std::nullopt : decode(file.readAll(), &newer);
        if (file.error() != QFileDevice::NoError || newer) continue;
        file.close();
        if (found) {
            all.push_back(std::move(*found));
            mine_.emplace(number, std::move(lock));
            continue;
        }
        for (int copy = 1; copy <= kMostFiles; ++copy) { // never used and never thrown away
            const QString aside = QFileInfo(pathOf(number)).completeBaseName() + QStringLiteral("-damaged-%1").arg(copy);
            if (QFileInfo::exists(QDir(folder_).filePath(aside))) continue;
            if (QFile::rename(pathOf(number), QDir(folder_).filePath(aside))) loaded_.damaged << aside;
            break;
        }
    }
    for (Found& one : all) {
        loaded_.left = sumOf(loaded_.left, one.left);
        loaded_.waiting = loaded_.waiting || one.waiting;
        std::move(one.marks.begin(), one.marks.end(), std::back_inserter(loaded_.marks));
    }
    inOrder(loaded_.marks);                         // mark by mark: the windows were open at the same time
    if (all.size() > 1) save(nullptr, {});          // if that doesn't work, each stays where it is
    return loaded_;
}
bool Store::save(const Found* before, const std::vector<Mark>& now, bool waiting) {
    if (beforeSaveForTesting) beforeSaveForTesting();
    Found all = before ? *before : loaded_;
    all.waiting = all.waiting || waiting;
    std::copy_if(now.begin(), now.end(), std::back_inserter(all.marks), [](const Mark& mark) { return isPhotoPath(mark.photo); }); // or none of them could be read
    inOrder(all.marks);
    if (all.marks.size() > kMost) {
        const std::size_t over = all.marks.size() - kMost;
        all.marks.erase(all.marks.begin(), all.marks.begin() + std::ptrdiff_t(over));
        all.left = sumOf(all.left, int(over));
    }
    const auto removeFrom = [this](auto first) {
        bool gone = true;
        for (auto one = first; one != mine_.end(); ++one) gone = (QFile::remove(pathOf(one->first)) || !QFileInfo::exists(pathOf(one->first))) && gone;
        if (gone) mine_.erase(first, mine_.end());
        return gone;
    };
    if (all.marks.empty()) return removeFrom(mine_.begin());
    if (mine_.empty()) {
        QDir().mkpath(folder_);
        for (int number = 1; number <= kMostFiles && mine_.empty(); ++number) {
            if (QFileInfo::exists(pathOf(number))) continue; // another window's, or one for its next start
            auto lock = lockOf(number);
            if (lock && !QFileInfo::exists(pathOf(number))) mine_.emplace(number, std::move(lock));
        }
        if (mine_.empty()) return false;
    }
    const QByteArray bytes = encode(all);
    bool written = false;
    for (int attempt = 0; attempt < 5 && !written; ++attempt) { // another program may have it open for a moment
        if (attempt > 0) QThread::msleep(quint32(20 * attempt + QRandomGenerator::global()->bounded(20)));
        QSaveFile file(pathOf(mine_.begin()->first)); // its commit() waits for the drive
        written = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        if (beforeNameForTesting) beforeNameForTesting();
        written = written && file.commit();
    }
    if (!written) return false;
    if (!copy_safety::saveNamesIn(folder_)) return false; // the other files stay, and the next time may do better
    removeFrom(std::next(mine_.begin()));
    return true;
}

// ---- whether they may still be written
namespace {
int starsOf(const xmp::Marks& marks) { return marks.stars > 0 ? marks.stars : marks.starsBeforeReject; }
bool rejected(const xmp::Marks& marks) { return marks.flag == xmp::Flag::Reject; }
std::optional<MutationTarget> lookAt(const QString& photo, Verdict& without) {
    std::error_code error;
    const fs::path path = directory_scan::nativePath(photo);
    auto now = glancelot::detail::readTarget(path, error);
    if (!now) {
        // A drive that is away and a file that is gone can give the same answer. Only the folder tells them apart.
        std::error_code failed;
        without = !error && fs::is_directory(glancelot::detail::systemPath(path.parent_path()), failed) && !failed ? Verdict::Gone : Verdict::Later;
    }
    return now;
}
bool isItsPhoto(const Mark& mark, const MutationTarget& now) { // matchSeen() takes the unknown for the same
    return mark.seen.known && now.kind == TargetKind::File && glancelot::detail::matchSeen(mark.seen, now) == glancelot::detail::SeenMatch::Same;
}
// When one of these was written last. Nothing if the drive doesn't say, or there is none.
std::optional<qint64> lastWritten(const QStringList& sidecars) {
    std::optional<qint64> last;
    for (const QString& path : sidecars) {
        const QDateTime modified = QFileInfo(path).lastModified();
        if (!modified.isValid()) return std::nullopt;
        last = std::max(last.value_or(std::numeric_limits<qint64>::min()), modified.toMSecsSinceEpoch());
    }
    return last;
}
// What can be newer inside the photo than the mark.
struct Newer { bool rating{}, others{}; };          // stars or a rejection; and a pick or a label, which nobody here reads there
struct Step { const Mark* mark{}; Newer newer{}; };
struct Fields { Verdict stars{Verdict::Saved}, flag{Verdict::Saved}, label{Verdict::Saved}; }; // for what a mark doesn't ask for, nothing is left to do
// What the sidecars say now, and how it stands to what a mark saw when it was given.
class Judge {
public:
    // `steps`: all marks that go to these sidecars. The app can have ended in the middle of them, so a value that one of them asks for is no
    // change by somebody else.
    Judge(const sidecar::PhotoMarks& now, const std::vector<Step>& steps, qint64 late) : now_(now), is_(now.marks), written_(lastWritten(now.sidecars)), late_(late) {
        for (const Step& step : steps) {
            const xmp::Edit& edit = step.mark->edit;
            ourStars_ = ourStars_ || edit.stars == starsOf(is_);
            ourFlag_ = ourFlag_ || edit.flag == is_.flag;
            ourLabel_ = ourLabel_ || edit.label == is_.labelText;
            flagged_ = flagged_ || edit.flag;
            starred_ = starred_ || edit.stars;
        }
    }
    Verdict stars(const Mark& mark) const {
        if (now_.starsInDoubt || now_.flagInDoubt) return Verdict::Unsure;
        if (now_.hasStars && starsOf(is_) == *mark.edit.stars && !rejected(is_)) return Verdict::Saved;
        return rejected(is_) ? worst(starsState(mark), flagState(mark)) : starsState(mark); // stars would end a rejection
    }
    Verdict flag(const Mark& mark) const {
        if (now_.flagInDoubt) return Verdict::Unsure;
        if (now_.hasFlag && is_.flag == *mark.edit.flag) return Verdict::Saved;
        if (*mark.edit.flag != xmp::Flag::Reject) return flagState(mark);
        return now_.starsInDoubt ? Verdict::Unsure : worst(flagState(mark), starsState(mark)); // stars that are newer would have ended it
    }
    Verdict both(const Mark& mark) const {          // stars behind a rejection
        if (now_.starsInDoubt || now_.flagInDoubt) return Verdict::Unsure;
        return rejected(is_) && starsOf(is_) == *mark.edit.stars ? Verdict::Saved : worst(starsState(mark), flagState(mark));
    }
    Verdict label(const Mark& mark) const {
        if (now_.labelInDoubt) return Verdict::Unsure;
        return is_.labelText == *mark.edit.label ? Verdict::Saved : state(mark, mark.before.label == is_.labelText || ourLabel_, mark.before.label.has_value());
    }
private:
    static Verdict worst(Verdict a, Verdict b) { return a == Verdict::Overruled || b == Verdict::Overruled ? Verdict::Overruled : a == Verdict::Unsure || b == Verdict::Unsure ? Verdict::Unsure : Verdict::Write; }
    // `same`: as it was. Else somebody has changed it, unless that isn't known: then only a sidecar that is older than the mark says that
    // nobody has. And one that says something else although it is older, or that is gone, tells of no newer mark. Neither does one that
    // another window can have written with an older mark: right after this one, or late.
    Verdict state(const Mark& mark, bool same, bool known) const {
        if (same) return Verdict::Write;
        const bool timed = written_ && mark.at <= QDateTime::currentMSecsSinceEpoch() + kClockMs; // else the clock was wrong, and the time says nothing
        if (!known) return now_.sidecars.isEmpty() || (timed && *written_ < mark.at - kClockMs) ? Verdict::Write : Verdict::Unsure;
        return timed && *written_ > mark.at + kLateMs && late_ < mark.at ? Verdict::Overruled : Verdict::Unsure;
    }
    Verdict starsState(const Mark& mark) const {
        const Verdict found = state(mark, mark.before.stars == starsOf(is_) || ourStars_, mark.before.stars.has_value());
        // A rejection, and the end of one, brings stars along that are only inside the photo.
        const bool fromInside = flagged_ && mark.before.stars == 0 && (rejected(is_) || mark.before.flag == xmp::Flag::Reject);
        return found == Verdict::Overruled && fromInside ? Verdict::Unsure : found;
    }
    Verdict flagState(const Mark& mark) const {
        const bool ended = starred_ && is_.flag == xmp::Flag::None && mark.before.flag == xmp::Flag::Reject; // by stars of ours
        return state(mark, mark.before.flag == is_.flag || ourFlag_ || ended, mark.before.flag.has_value());
    }
    const sidecar::PhotoMarks& now_;
    const xmp::Marks& is_;
    const std::optional<qint64> written_;
    const qint64 late_;
    bool ourStars_{}, ourFlag_{}, ourLabel_{}, flagged_{}, starred_{};
};
// The last mark decides, for stars, flag and label each, and the older ones go its way: what is written is written in their order, and where
// the last one is in doubt, no older one takes its place. Nobody knows which is the last one if the clock was set back between two windows.
std::vector<Fields> decide(const sidecar::PhotoMarks& now, const std::vector<Step>& steps, qint64 late) {
    const Judge judge(now, steps, late);
    std::vector<Fields> all(steps.size());
    struct Ender { Verdict verdict{}; const Mark* mark{}; };
    std::optional<Ender> stars, flag, reject, label; // the next newer mark that ends such an older one, as leftOf() has it
    bool inOrder = true;
    for (std::size_t i = steps.size(); i-- > 0;) {
        const Mark& mark = *steps[i].mark;
        const Newer& newer = steps[i].newer;
        const xmp::Edit& edit = mark.edit;
        Fields& fields = all[i];
        const auto of = [&](const Ender& ender) { inOrder = inOrder && isAfter(*ender.mark, mark); return ender.verdict; };
        const auto unless = [](bool doubt, Verdict found) { return doubt && found == Verdict::Write ? Verdict::Unsure : found; };
        const bool rejects = edit.flag == xmp::Flag::Reject, ended = rejects ? reject.has_value() : flag.has_value();
        if (edit.stars) fields.stars = stars ? of(*stars) : unless(newer.rating, rejects && !ended ? judge.both(mark) : judge.stars(mark));
        if (edit.flag) fields.flag = ended ? of(rejects ? *reject : *flag) : rejects && edit.stars ? fields.stars : unless(rejects ? newer.rating : newer.others, judge.flag(mark));
        if (edit.label) fields.label = label ? of(*label) : unless(newer.others, judge.label(mark));
        if (edit.label) label = Ender{fields.label, &mark};
        if (edit.stars) stars = reject = Ender{fields.stars, &mark};
        if (edit.flag) {
            if (rejects && !ended) stars = Ender{fields.flag, &mark};
            flag = reject = Ender{fields.flag, &mark};
        }
    }
    if (!inOrder) all.assign(steps.size(), Fields{Verdict::Unsure, Verdict::Unsure, Verdict::Unsure});
    return all;
}
}
Answer check(const std::vector<Mark>& marks, const SidecarService::Reader& read, const Inside& inside, const std::function<QString(const QString&)>& stemOf, const std::function<qint64()>& late,
             std::stop_token stop) {
    Answer answer;
    answer.marks.reserve(marks.size());
    for (const Mark& mark : marks) answer.marks.push_back({mark, Verdict::Later, false});
    struct Photo { std::vector<std::size_t> at; bool isThere{}; int said{-1}; };
    QHash<QString, Photo> photos;
    QHash<QString, std::vector<std::size_t>> groups; // by stem
    QStringList paths;
    for (std::size_t i = 0; i < marks.size(); ++i) {
        Photo& photo = photos[marks[i].photo];
        if (photo.at.empty()) paths << marks[i].photo;
        photo.at.push_back(i);
        groups[stemOf(marks[i].photo)].push_back(i);
    }
    QStringList there;
    std::vector<Newer> newer(marks.size());
    for (const QString& path : std::as_const(paths)) {
        if (stop.stop_requested()) return answer;
        Photo& photo = photos[path];
        Verdict without{};
        const auto now = lookAt(path, without);
        std::optional<std::optional<int>> rating;   // read once, and only if something has happened to the file
        for (const std::size_t i : photo.at) {      // each with the photo that the person saw at this mark. The name can have gone to another one
            answer.marks[i].verdict = !now ? without : isItsPhoto(marks[i], *now) ? Verdict::Write : Verdict::Another;
            if (answer.marks[i].verdict != Verdict::Write) continue;
            photo.isThere = true;
            const SeenFile file = glancelot::detail::seenOf(*now), &seen = marks[i].seen;
            const bool contents = glancelot::detail::sameContents(seen, file);
            if (contents && (seen.changed == 0 || file.changed == 0 || seen.changed == file.changed)) continue;
            if (!rating) rating.emplace(inside(path, stop));
            const std::optional<int>& was = marks[i].before.inside;
            const bool known = was && *rating, other = known && *was != **rating;
            // A new name or a backup moves the change time alone, so that is only a doubt where the rating says so.
            newer[i] = {other || (!contents && !known), other || !contents};
        }
        if (photo.isThere) there << path;
    }
    for (qsizetype from = 0; from < there.size(); from += kReadAtOnce) {
        const QStringList asked = there.mid(from, kReadAtOnce);
        auto said = read(asked, stop);
        if (stop.stop_requested()) return answer;
        for (qsizetype i = 0; i < asked.size(); ++i) {
            Photo& photo = photos[asked[i]];
            if (said.size() != std::size_t(asked.size()) || !said[std::size_t(i)].known) continue;
            photo.said = int(answer.said.size());
            answer.said.push_back(std::move(said[std::size_t(i)]));
        }
    }
    const qint64 lastLate = late();
    std::vector<char> isHere(marks.size());         // the others are neither written nor of any weight for those that are
    for (std::size_t i = 0; i < marks.size(); ++i) isHere[i] = answer.marks[i].verdict == Verdict::Write;
    for (const QString& path : std::as_const(there)) {
        const Photo& photo = photos[path];
        if (photo.said < 0) {
            for (const std::size_t i : photo.at) if (isHere[i]) answer.marks[i].verdict = Verdict::Later;
            continue;
        }
        const sidecar::PhotoMarks& now = answer.said[std::size_t(photo.said)];
        const QSet<QString> files(now.sidecars.begin(), now.sidecars.end());
        std::vector<Step> steps;
        std::vector<std::size_t> places;
        for (const std::size_t i : groups[stemOf(path)]) {
            const Photo& other = photos[marks[i].photo];
            const bool shares = marks[i].photo == path || (other.said >= 0 && std::any_of(answer.said[std::size_t(other.said)].sidecars.begin(), answer.said[std::size_t(other.said)].sidecars.end(),
                                                                                           [&files](const QString& file) { return files.contains(file); }));
            if (shares && isHere[i]) { steps.push_back({&marks[i], newer[i]}); places.push_back(i); }
        }
        const std::vector<Fields> decided = decide(now, steps, lastLate);
        for (std::size_t step = 0; step < steps.size(); ++step) {
            if (steps[step].mark->photo != path) continue;
            Checked& one = answer.marks[places[step]];
            const Fields& fields = decided[step];
            const auto sort = [&one](auto& wanted, auto& unsure, Verdict verdict) {
                if (!wanted) return;
                if (verdict == Verdict::Overruled) one.partly = true;
                if (verdict == Verdict::Unsure) unsure = wanted;
                if (verdict != Verdict::Write) wanted.reset();
            };
            sort(one.mark.edit.stars, one.unsure.stars, fields.stars);
            sort(one.mark.edit.flag, one.unsure.flag, fields.flag);
            sort(one.mark.edit.label, one.unsure.label, fields.label);
            one.verdict = !isNothing(one.mark.edit) ? Verdict::Write : !isNothing(one.unsure) ? Verdict::Unsure : one.partly ? Verdict::Overruled : Verdict::Saved;
        }
    }
    return answer;
}
std::vector<Mark> withoutSaved(const std::vector<Mark>& marks, const Answer& answer, const std::function<QString(const QString&)>& stemOf) {
    if (answer.marks.size() != marks.size()) return marks;
    std::vector<QString> stems;
    stems.reserve(marks.size());
    QSet<QString> open;
    for (std::size_t i = 0; i < marks.size(); ++i) {
        stems.push_back(stemOf(marks[i].photo));
        if (answer.marks[i].verdict != Verdict::Saved) open.insert(stems.back());
    }
    std::vector<Mark> left;
    for (std::size_t i = 0; i < marks.size(); ++i) if (open.contains(stems[i])) left.push_back(marks[i]);
    return left;
}
}
