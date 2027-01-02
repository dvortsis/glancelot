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
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <algorithm>
#include <array>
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
const QByteArray kMagic = "glancelot-marks-to-save ";
const QString kName = QStringLiteral("marks-to-save-");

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
int wholeNumber(const QJsonValue& value, int most) {
    const double number = value.toDouble(-1);
    return number >= 0 && number <= most && number == double(int(number)) ? int(number) : -1;
}
QByteArray sumOf(const QByteArray& body) { return QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex(); }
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
        if (mark.before) one["before"] = QJsonArray{mark.before->stars, mark.before->starsBeforeReject, int(mark.before->flag), mark.before->labelText};
        marks.append(one);
    }
    const QByteArray body = QJsonDocument(QJsonObject{{"folders", folders}, {"marks", marks}, {"left", kept.left}}).toJson(QJsonDocument::Compact);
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
    if (found.left < 0 || marks.isEmpty() || std::size_t(marks.size()) > kMost) return std::nullopt;
    found.marks.reserve(std::size_t(marks.size()));
    for (const auto& value : marks) {
        const QJsonObject one = value.toObject();
        const int folder = wholeNumber(one["folder"], int(folders.size()) - 1);
        const QString name = one["name"].toString();
        if (folder < 0 || name.isEmpty() || name.contains(QLatin1Char('/'))) return std::nullopt;
        Mark mark{folders[folder].toString() + name};
        mark.at = qint64(one["at"].toDouble());
        if (!isPhotoPath(mark.photo) || !readNumbers(one["file"], mark.seen)) return std::nullopt;
        if (one.contains("stars")) { mark.edit.stars = wholeNumber(one["stars"], 5); if (*mark.edit.stars < 0) return std::nullopt; }
        if (one.contains("flag")) { const int flag = wholeNumber(one["flag"], int(xmp::Flag::Reject)); if (flag < 0) return std::nullopt; mark.edit.flag = xmp::Flag(flag); }
        if (one.contains("label")) { mark.edit.label = one["label"].toString(); if (!one["label"].isString() || mark.edit.label->size() > xmp::kMaxLabelLength) return std::nullopt; }
        if (!mark.edit.stars && !mark.edit.flag && !mark.edit.label) return std::nullopt;
        if (one.contains("before")) {
            const QJsonArray all = one["before"].toArray();
            const int stars = wholeNumber(all.at(0), 5), hidden = wholeNumber(all.at(1), 5), flag = wholeNumber(all.at(2), int(xmp::Flag::Reject));
            if (all.size() != 4 || stars < 0 || hidden < 0 || flag < 0) return std::nullopt;
            mark.before = xmp::Marks{};
            mark.before->stars = stars; mark.before->starsBeforeReject = hidden; mark.before->flag = xmp::Flag(flag); mark.before->labelText = all.at(3).toString();
        }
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
Found Store::load() {
    std::vector<int> numbers;
    for (const QString& name : QDir(folder_).entryList({kName + QStringLiteral("*.json")}, QDir::Files)) {
        bool good = false;
        const int number = name.mid(kName.size()).chopped(5).toInt(&good);
        if (good && number > 0 && number <= kMostFiles && QFileInfo(pathOf(number)).fileName() == name) numbers.push_back(number);
    }
    std::sort(numbers.begin(), numbers.end());
    std::vector<Found> all;
    for (const int number : numbers) {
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
    std::stable_sort(all.begin(), all.end(), [](const Found& a, const Found& b) { return a.marks.front().at < b.marks.front().at; });
    for (Found& one : all) {
        loaded_.left += one.left;
        std::move(one.marks.begin(), one.marks.end(), std::back_inserter(loaded_.marks));
    }
    if (all.size() > 1) save(nullptr, {});          // if that doesn't work, each stays where it is
    return loaded_;
}
bool Store::save(const Found* before, const std::vector<Mark>& now) {
    Found all = before ? *before : loaded_;
    std::copy_if(now.begin(), now.end(), std::back_inserter(all.marks), [](const Mark& mark) { return isPhotoPath(mark.photo); }); // or none of them could be read
    if (all.marks.size() > kMost) {
        const std::size_t over = all.marks.size() - kMost;
        all.marks.erase(all.marks.begin(), all.marks.begin() + std::ptrdiff_t(over));
        all.left += int(over);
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
        written = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    }
    if (!written) return false;
    (void)copy_safety::saveNamesIn(folder_);
    removeFrom(std::next(mine_.begin()));
    return true;
}

// ---- whether they may still be written
namespace {
int starsOf(const xmp::Marks& marks) { return marks.stars > 0 ? marks.stars : marks.starsBeforeReject; }
bool rejected(const xmp::Marks& marks) { return marks.flag == xmp::Flag::Reject; }
Verdict lookAt(const Mark& mark) {
    std::error_code error;
    const fs::path path = directory_scan::nativePath(mark.photo);
    const auto now = glancelot::detail::readTarget(path, error);
    if (!now) {
        // A drive that is away and a file that is gone can give the same answer. Only the folder tells them apart.
        std::error_code failed;
        return !error && fs::is_directory(glancelot::detail::systemPath(path.parent_path()), failed) && !failed ? Verdict::Gone : Verdict::Later;
    }
    if (!mark.seen.known || now->kind != TargetKind::File) return Verdict::Another; // matchSeen() takes the unknown for the same
    return glancelot::detail::matchSeen(mark.seen, *now) == glancelot::detail::SeenMatch::Same ? Verdict::Write : Verdict::Another;
}
// Nobody has written these since. For a photo whose sidecars weren't read yet when it was marked.
bool areOlder(const QStringList& sidecars, qint64 than) {
    return std::all_of(sidecars.begin(), sidecars.end(), [than](const QString& path) {
        const QDateTime modified = QFileInfo(path).lastModified();
        return modified.isValid() && modified.toMSecsSinceEpoch() < than - kClockMs;
    });
}
// What these edits may still change, for one photo. `steps`: all edits that go to its sidecar, in order, with those of its other half.
// What the sidecar says now counts as the person knew it if it is what it said before, or what one of these edits has made of it: the
// app can have ended in the middle of them. Each mark stands for itself.
struct Fields { Verdict stars{Verdict::Write}, flag{Verdict::Write}, label{Verdict::Write}; };
Fields decide(const sidecar::PhotoMarks& now, const std::vector<const Mark*>& steps, const Mark& first) {
    const bool doubt = now.starsInDoubt || now.flagInDoubt || now.labelInDoubt;
    const bool older = (!first.before || doubt) && areOlder(now.sidecars, first.at);
    const bool known = first.before && !doubt;
    std::vector<xmp::Marks> were{known ? *first.before : now.marks};
    for (const Mark* step : steps) were.push_back(sidecar::preview(were.back(), step->edit));
    const xmp::Marks wanted = were.back();
    if (!known && !older) were.clear();
    const auto any = [&were](auto same) { return std::any_of(were.begin(), were.end(), same); };
    const xmp::Marks& is = now.marks;
    Fields fields;
    if (now.hasStars && !doubt && is.stars == wanted.stars && rejected(is) == rejected(wanted)) fields.stars = Verdict::Saved;
    else if (!any([&is](const xmp::Marks& was) { return starsOf(was) == starsOf(is) && (!rejected(is) || rejected(was)); })) fields.stars = Verdict::Overruled;
    if (now.hasFlag && !doubt && is.flag == wanted.flag) fields.flag = Verdict::Saved;
    else if (!any([&is](const xmp::Marks& was) { return was.flag == is.flag; })) fields.flag = Verdict::Overruled;
    if (now.hasLabel && !doubt && is.labelText == wanted.labelText) fields.label = Verdict::Saved;
    else if (!any([&is](const xmp::Marks& was) { return was.labelText == is.labelText; })) fields.label = Verdict::Overruled;
    return fields;
}
}
Answer check(const std::vector<Mark>& marks, const SidecarService::Reader& read, const std::function<QString(const QString&)>& stemOf, std::stop_token stop) {
    Answer answer;
    answer.marks.reserve(marks.size());
    for (const Mark& mark : marks) answer.marks.push_back({mark, Verdict::Later, false});
    struct Photo { std::vector<std::size_t> at; Verdict verdict{Verdict::Later}; int said{-1}; };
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
    for (const QString& path : std::as_const(paths)) {
        if (stop.stop_requested()) return answer;
        Photo& photo = photos[path];
        photo.verdict = lookAt(marks[photo.at.back()]); // the last look that the person had at it
        if (photo.verdict == Verdict::Write) there << path;
    }
    for (qsizetype from = 0; from < there.size(); from += kReadAtOnce) {
        const QStringList asked = there.mid(from, kReadAtOnce);
        auto said = read(asked, stop);
        if (stop.stop_requested()) return answer;
        for (qsizetype i = 0; i < asked.size(); ++i) {
            Photo& photo = photos[asked[i]];
            if (said.size() != std::size_t(asked.size()) || !said[std::size_t(i)].known) { photo.verdict = Verdict::Later; continue; }
            photo.said = int(answer.said.size());
            answer.said.push_back(std::move(said[std::size_t(i)]));
        }
    }
    for (const QString& path : std::as_const(paths)) {
        const Photo& photo = photos[path];
        if (photo.verdict != Verdict::Write) {
            for (const std::size_t i : photo.at) answer.marks[i].verdict = photo.verdict;
            continue;
        }
        const sidecar::PhotoMarks& now = answer.said[std::size_t(photo.said)];
        const QSet<QString> files(now.sidecars.begin(), now.sidecars.end());
        std::vector<const Mark*> steps;
        for (const std::size_t i : groups[stemOf(path)]) {
            const Photo& other = photos[marks[i].photo];
            const bool shares = marks[i].photo == path || (other.said >= 0 && std::any_of(answer.said[std::size_t(other.said)].sidecars.begin(), answer.said[std::size_t(other.said)].sidecars.end(),
                                                                                           [&files](const QString& file) { return files.contains(file); }));
            if (shares) steps.push_back(&marks[i]);
        }
        const Fields fields = decide(now, steps, marks[photo.at.front()]);
        for (const std::size_t i : photo.at) {
            xmp::Edit& edit = answer.marks[i].mark.edit;
            const bool overruled = (edit.stars && fields.stars == Verdict::Overruled) || (edit.flag && fields.flag == Verdict::Overruled) || (edit.label && fields.label == Verdict::Overruled);
            if (fields.stars != Verdict::Write) edit.stars.reset();
            if (fields.flag != Verdict::Write) edit.flag.reset();
            if (fields.label != Verdict::Write) edit.label.reset();
            answer.marks[i].verdict = edit.stars || edit.flag || edit.label ? Verdict::Write : overruled ? Verdict::Overruled : Verdict::Saved;
            if (overruled) answer.marks[i].partly = true;
        }
    }
    return answer;
}
}
