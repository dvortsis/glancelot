#include "glancelot/mutation_service.hpp"
#include "display_text.hpp"
#include "../core/link_policy.hpp"
#include "../core/read_target.hpp"
#include "glancelot/seen_files.hpp"
#include "name_guard.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "mutation_journal.hpp"
#include "sidecar_rule.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QSet>
#include <QThreadPool>
#include <QUuid>
#include <QRegularExpression>
#include <QtConcurrent/QtConcurrentRun>
#include "../core/same_file.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <stop_token>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace glancelot {

namespace {

QString clean(const QString& path) {
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

QString nameIn(const QString& path) { return path.section(QLatin1Char('/'), -1); }
QString shownName(const QString& path) { return glancelot::detail::displayName(nameIn(path)); } // for sentences

// Why the item at this path isn't renamed, whatever the new name is. Empty when nothing speaks against it.
QString renameRefusal(const QString& path) {
    if (const QString why = name_guard::refusal({path}); !why.isEmpty()) return why;
    return glancelot::detail::tooLongForCommands(assets::detail::nativePath(path))
        ? QCoreApplication::translate("Rename", "The path is too long to rename this here. Shorten the name of a folder above it, then try again.") : QString();
}
QVariantMap validateName(const QString& parentDirectory, const QString& newName, const QString& currentPath);
// Never: a call that returns its result at once, perhaps on the GUI thread, where the journal must not be used. Required: nothing runs
// when it can't be recorded. IfPossible: the user has seen the notice.
enum class Journaling { Never, Required, IfPossible };
// An .xmp file of the renamed one, and the name that it gets. `copy`: another file, `neededBy`, may need it too, so that one stays and the
// renamed file gets a copy. `stays`: the same, where the two names are one file for the drive.
struct Along { QString from, to, neededBy{}; bool copy{}, stays{}, gone{}, full{}; }; // `full`: it has the whole name of its file
// Who shares marks under the new name, by name: the files there that would read an .xmp file that goes along, and the .xmp files there that
// the renamed file would read.
struct Shared { QStringList files, ratings; };
// What the folder has beside a file that gets a new name. Filled from a listing that is made anyway, where there is one.
struct Around {
    Shared shared;
    std::vector<Along> own;                 // the .xmp files that the file has under its present name
};
struct RenamePlan;
// `confirmed`: what the preview showed. The file must still be that one right before the rename, after the journal was written, and nobody may
// share marks with it that the preview didn't name.
QVariantMap performRename(const QString& sourcePath, const QString& newName, Journaling journaling, const RenamePlan* confirmed = nullptr);
QVariantMap makeFolder(const QString& parentDirectory, const QString& folderName, Journaling journaling);

struct RenamePlan {
    QVariantMap summary;
    QString source, newName;
    std::optional<MutationTarget> snapshot;
    std::vector<Along> along; // scope "sidecars"
    bool takesAlong{};        // that scope, for a file
    Shared shared;            // what the person was told
    QStringList own;          // the .xmp files that were there, also those that stay with another file
    bool executable{}; // not scope "asset", a valid changed name, no collision
    bool cancelled{};
};

// Why the item at this path isn't the one the preview named. Empty: it is.
QString notThePreviewed(const MutationTarget& snapshot) {
    switch (assets::detail::compareToSnapshot(snapshot)) {
    case assets::detail::SnapshotState::Same: return {};
    case assets::detail::SnapshotState::Missing: return QStringLiteral("Missing: it no longer exists.");
    case assets::detail::SnapshotState::Unknown: return QStringLiteral("Unreadable: it couldn't be checked, so it wasn't renamed.");
    case assets::detail::SnapshotState::Changed: break;
    }
    return QStringLiteral("Changed: it changed after the preview, so it wasn't renamed.");
}

// An .xmp file with its new name: that of the file where it has its whole name, else the part before the last dot.
Along alongAs(const QString& from, bool full, const QString& parent, const QString& newName) {
    const QString stem = full ? newName : assets::detail::splitAssetName(newName, assets::SidecarStyle::None).stem;
    Along one{from, clean(QDir(parent).filePath(stem + from.mid(from.lastIndexOf(QLatin1Char('.')))))};
    one.full = full;
    return one;
}
// Those that go along.
std::vector<Along> alongWith(const assets::Expansion& expansion, const QString& parent, const QString& newName) {
    std::vector<Along> along;
    for (const auto& item : expansion.included)
        if (assets::detail::goesByName(item)) along.push_back(alongAs(clean(assets::detail::displayPath(item.member.path)), item.member.sidecar == assets::SidecarStyle::FullName, parent, newName));
    return along;
}
// Finds what `Around` has, one entry of the folder after the other. `brings`: an IMG.xmp goes along to the new name.
class Neighbours {
public:
    Neighbours(const QString& photo, const QString& newName, bool brings) : photo_(photo), newName_(newName), parent_(clean(QFileInfo(photo).dir().absolutePath())),
        target_(assets::detail::nativePath(clean(QDir(parent_).filePath(newName)))), was_(assets::detail::sidecarKeysOf(assets::detail::nativePath(photo))),
        willBe_(assets::detail::sidecarKeysOf(target_)), withPhoto_(assets::detail::isPhotoToo(assets::detail::nativePath(photo))), reads_(!assets::detail::neverHasSidecar(target_)) {
        sidecar_ = target_.parent_path() / assets::detail::nativePath(assets::detail::splitAssetName(newName, assets::SidecarStyle::None).stem + QStringLiteral(".xmp"));
        itself_ = assets::detail::namedAsSidecar(target_); // an .xmp file that gets a new name by itself
        const std::filesystem::path now = assets::detail::nativePath(photo);
        if (itself_ && !(assets::detail::namedAsSidecar(now) && assets::detail::sidecarKeyOf(now) == assets::detail::sidecarKeyOf(target_))) namesakes_.expect({target_, {}, true, true});
        if (brings && willBe_[1] != was_[1]) namesakes_.expect({sidecar_, {}, true, true}); // else they share it already
    }
    void add(const assets::ListingInput& entry) {
        const QString name = assets::detail::displayPath(entry.path.filename()), path = clean(QDir(parent_).filePath(name));
        if (path == photo_) return;
        namesakes_.add(target_.parent_path(), entry);
        if (!entry.regularFile || !assets::detail::namedAsSidecar(entry.path)) return;
        const std::string key = assets::detail::sidecarKeyOf(assets::detail::nativePath(path));
        if (key == was_[0] || key == was_[1]) around_.own.push_back(alongAs(path, key == was_[0], parent_, newName_));
        else if (reads_ && (key == willBe_[0] || key == willBe_[1])) around_.shared.ratings << name;
    }
    void readFolder(const std::stop_token& cancel) {
        assets::detail::activeLookupBackend().readDirectory(target_.parent_path(), [&](const assets::ListingInput& entry) { add(entry); return !cancel.stop_requested(); });
    }
    // Without a listing: the four names that matter, as they are usually written. Who reads an .xmp file only a listing says.
    void askForNames() {
        if (itself_) return readFolder({});
        QSet<QString> asked;
        const QString stem = assets::detail::splitAssetName(nameIn(photo_), assets::SidecarStyle::None).stem, newStem = assets::detail::splitAssetName(newName_, assets::SidecarStyle::None).stem;
        for (const QString& base : {nameIn(photo_), stem, newName_, newStem}) {
            const QString path = clean(QDir(parent_).filePath(base + QStringLiteral(".xmp")));
            if (asked.contains(path.toCaseFolded())) continue;
            asked.insert(path.toCaseFolded());
            const auto now = assets::detail::activeLookupBackend().snapshot(assets::detail::nativePath(path));
            if (now && now->kind == TargetKind::File && !now->link) { assets::ListingInput entry; entry.path = assets::detail::nativePath(path); entry.regularFile = true; add(entry); }
        }
    }
    Around take() {
        for (const auto& path : namesakes_.of(itself_ ? target_ : sidecar_, true, itself_ ? namesakes_.hasPhoto(target_) : withPhoto_)) around_.shared.files << assets::detail::displayPath(path.filename());
        around_.shared.files.sort();
        around_.shared.ratings.sort();
        return std::move(around_);
    }
private:
    QString photo_, newName_, parent_;
    std::filesystem::path target_, sidecar_;
    std::array<std::string, 2> was_, willBe_;
    bool withPhoto_, reads_, itself_{}; // `reads_`: under its new name it can have an .xmp file
    assets::detail::Namesakes namesakes_;
    Around around_;
};
// Whether a rename can make two files share marks: one of the names is that of a file that can have an .xmp file, or the new one is an .xmp file.
bool mayShare(const std::filesystem::path& from, const std::filesystem::path& to) {
    using namespace assets::detail;
    return !neverHasSidecar(from) || !neverHasSidecar(to) || namedAsSidecar(to);
}
// The line that the dialog shows before the rename. Nothing is asked, because it may be what the person wants.
QString sharingText(const Shared& shared, const QString& newName) {
    using glancelot::detail::displayName;
    QStringList said;
    if (shared.files.size() == 1) said << QCoreApplication::translate("Rename", "“%1” will share these ratings.").arg(displayName(shared.files.front()));
    else if (!shared.files.isEmpty()) said << QCoreApplication::translate("Rename", "“%1” and other files with this name will share these ratings.").arg(displayName(shared.files.front()));
    if (!shared.ratings.isEmpty()) said << QCoreApplication::translate("Rename", "“%1” will show the ratings of “%2”.").arg(displayName(newName), displayName(shared.ratings.join(QStringLiteral("”, “"))));
    return said.join(QLatin1Char(' '));
}
// Which of them another file needs as well, by the rule of a delete and a move. Looks at the folder once, if there are any, and shows it to
// `neighbours`. A folder that can't be read may have such a file, so then they are copied.
std::vector<Along> whoNeedsThem(const QString& photo, std::vector<Along> along, const std::stop_token& cancel, Neighbours* neighbours = nullptr) {
    using namespace assets::detail;
    if (std::all_of(along.begin(), along.end(), [](const Along& one) { return one.from == one.to; })) {
        if (neighbours) neighbours->readFolder(cancel);
        return along;
    }
    std::vector<MutationTarget> files;
    if (auto now = activeLookupBackend().snapshot(nativePath(photo))) files.push_back(std::move(*now));
    for (Along& one : along) {
        one.copy = one.stays = false;
        one.neededBy.clear();
        auto now = activeLookupBackend().snapshot(nativePath(one.from));
        one.gone = now ? !requestedByName({}, *now) : copy_safety::presenceOf(one.from) == copy_safety::Presence::Gone; // or it is a folder or a link now
        if (now && !one.gone) files.push_back(std::move(*now));
    }
    SidecarRule rule(files, true);
    LeftInPlace left;
    bool read = true;
    for (const auto& folder : rule.folders()) read = rule.look(folder.first, true, left, cancel, [&](const assets::ListingInput& entry) { if (neighbours) neighbours->add(entry); }) && read;
    if (neighbours && rule.folders().empty()) neighbours->readFolder(cancel);
    for (Along& one : along) {
        if (one.gone || one.from == one.to) continue;
        one.neededBy = nameIn(left.neededBy(nativePath(one.from)));
        if (read && one.neededBy.isEmpty()) continue;
        one.stays = one.from.compare(one.to, Qt::CaseInsensitive) == 0 && copy_safety::presenceOf(one.to) != copy_safety::Presence::Gone
            && copy_safety::compareFileIdentity(one.from, one.to) != copy_safety::FileIdentityMatch::Different;
        one.copy = !one.stays;
    }
    return along;
}
// Whether one of them has a new name afterwards that every file called so reads.
bool bringsStem(const std::vector<Along>& along) { return std::any_of(along.begin(), along.end(), [](const Along& one) { return !one.full && !one.gone && one.from != one.to; }); }
// What came under the very name of an .xmp file that goes along isn't shared: the name is taken, and the rename says so. The photo reads one of
// the other kind (IMG.xmp, IMG.jpg.xmp) as well, whatever goes along.
void leaveOutOwn(Shared& shared, const std::vector<Along>& along, const QString& target) {
    const auto keys = assets::detail::sidecarKeysOf(assets::detail::nativePath(target));
    for (const bool full : {true, false}) if (std::any_of(along.begin(), along.end(), [full](const Along& one) { return !one.gone && one.full == full; }))
        shared.ratings.removeIf([&](const QString& name) { return assets::detail::sidecarKeyOf(assets::detail::nativePath(QDir(QFileInfo(target).path()).filePath(name))) == keys[full ? 0 : 1]; });
}
// A copy reads the file, and of one that is only online that would be a download nobody asked for. Nothing else in a rename reads one.
QString whyNoCopy(const std::vector<Along>& along) {
    for (const Along& one : along)
        if (one.copy && !one.stays && !one.gone && one.from != one.to && glancelot::detail::isOnlineOnly(assets::detail::nativePath(one.from)))
            return (one.neededBy.isEmpty() // whoNeedsThem() couldn't read the folder
                ? QCoreApplication::translate("Rename", "The folder couldn't be read, so the ratings in “%1” may belong to another file as well. This one then needs a copy of them, and “%1” is only online. Download it, then try again.")
                : QCoreApplication::translate("Rename", "The ratings in “%1” also belong to another file, so this one needs a copy of them, and “%1” is only online. Download it, then try again.")).arg(shownName(one.from));
    return {};
}
// Why the .xmp files can't get their names, or empty. `collisions` gets each name that is taken.
QString whyNotAlong(const std::vector<Along>& along, const QString& parent, const QString& target, QVariantList& collisions) {
    QString why;
    QStringList given{target};
    for (const Along& one : along) {
        if (one.stays || one.gone || one.from == one.to) continue;
        const bool itself = !one.copy && one.from.compare(one.to, Qt::CaseInsensitive) == 0
            && copy_safety::compareFileIdentity(one.from, one.to) != copy_safety::FileIdentityMatch::Different;
        const bool taken = given.contains(one.to, Qt::CaseInsensitive) || (!itself && copy_safety::presenceOf(one.to) == copy_safety::Presence::Present);
        given << one.to;
        if (taken) collisions.append(QVariantMap{{"path", one.from}, {"target", one.to}});
        if (!why.isEmpty()) continue;
        if (taken) why = QCoreApplication::translate("Rename", "The .xmp file with the ratings would be called “%1”, and that name is taken. Choose another name.").arg(shownName(one.to));
        else if (!validateName(parent, nameIn(one.to), one.from).value(QStringLiteral("valid")).toBool())
            why = QCoreApplication::translate("Rename", "This name is too long for the .xmp file with the ratings. Choose a shorter one.");
    }
    return why;
}

// Worker: the preview of a rename. Reads only.
RenamePlan buildRenamePlan(const QString& sourcePath, const QString& newName, const QString& scopeName, const SeenFiles& seen, std::stop_token cancel) {
    namespace fs = std::filesystem;
    const bool ownSidecars = scopeName == QLatin1String(assets::detail::kSidecarsScope);
    const assets::Scope scope = ownSidecars ? assets::Scope::FileOnly : assets::detail::scopeFromName(scopeName); // for all but the .xmp files
    RenamePlan plan;
    plan.source = clean(sourcePath);
    plan.newName = newName;
    const fs::path source = assets::detail::nativePath(plan.source);
    // The .xmp files as a move finds them: a rename of the whole set would leave out more where the files share their names with others.
    auto expansion = assets::expand({source}, ownSidecars ? assets::Scope::Asset : scope, ownSidecars ? assets::Operation::Move : assets::Operation::Rename, nullptr, cancel);
    if (expansion.cancelled || cancel.stop_requested()) { plan.cancelled = true; return plan; }
    if (ownSidecars) assets::detail::onlyOwnSidecars(expansion);

    QVariantMap summary;
    assets::detail::addCompanionSummary(summary, expansion, scope);
    if (ownSidecars) {
        summary.insert(QStringLiteral("scope"), scopeName);
        if (!expansion.excluded.empty()) summary.insert(QStringLiteral("otherCompanions"), true);
    }
    QVariantList excluded;
    bool collisionFallback = false;
    for (const auto& row : summary.value(QStringLiteral("companions")).toList()) {
        const QVariantMap companion = row.toMap();
        if (companion.value(QStringLiteral("included")).toBool()) continue;
        excluded.append(companion);
        const QString why = companion.value(QStringLiteral("exclusion")).toString();
        collisionFallback = collisionFallback || why == QLatin1String("collision") || why == QLatin1String("ambiguous");
    }
    summary.insert(QStringLiteral("excluded"), excluded);
    summary.insert(QStringLiteral("source"), plan.source);
    summary.insert(QStringLiteral("newName"), newName);

    std::error_code probeError;
    plan.snapshot = snapshotTarget(source, probeError);
    QString error;
    if (error = renameRefusal(plan.source); !error.isEmpty()) {}
    else if (probeError || !plan.snapshot) error = QStringLiteral("Source item does not exist.");
    else if (const SeenFile was = seen.find(plan.source); assets::detail::requestedByName(was, *plan.snapshot)) {}
    else if (const auto match = glancelot::detail::matchSeen(was, *plan.snapshot); match != glancelot::detail::SeenMatch::Same) {
        summary.insert(QStringLiteral("notShown"), true);
        error = match == glancelot::detail::SeenMatch::Changed ? QCoreApplication::translate("Rename", "It changed after it was shown here, so it wasn't renamed. Cancel, check it, then try again.")
            : plan.snapshot->kind == TargetKind::Folder ? QCoreApplication::translate("Rename", "It's another folder by now, so it wasn't renamed. Cancel, check it, then try again.")
                                                        : QCoreApplication::translate("Rename", "It's another file by now, so it wasn't renamed. Cancel, check it, then try again.");
    }

    QVariantList renames, collisions;
    const QFileInfo sourceInfo(plan.source);
    const QString parent = clean(sourceInfo.dir().absolutePath());
    bool asset = scope == assets::Scope::Asset && !expansion.included.empty();
    if (asset) {
        // One new stem for every member, from what was typed for this file. The extension typed, if any, is ignored:
        // every member keeps its own.
        const auto& requested = expansion.included.front().member;
        const QString own = assets::detail::splitAssetName(sourceInfo.fileName(), requested.sidecar).suffix;
        const QString stem = !own.isEmpty() && newName.endsWith(own, Qt::CaseInsensitive)
            ? newName.chopped(own.size()) : assets::detail::splitAssetName(newName, assets::SidecarStyle::None).stem;
        std::vector<std::pair<fs::path, fs::path>> pairs;
        if (error.isEmpty()) pairs = assets::renameAsset(expansion, stem.toStdString());
        if (pairs.empty() && error.isEmpty() && MutationService::isValidFileName(stem, &error)) error = QStringLiteral("Name cannot exceed 255 characters.");
        QSet<QString> froms, tos;
        for (const auto& [from, to] : pairs) froms.insert(clean(assets::detail::displayPath(from)).toCaseFolded());
        for (const auto& [from, to] : pairs) {
            const QString target = clean(assets::detail::displayPath(to));
            renames.append(QVariantMap{{"from", assets::detail::displayPath(from)}, {"to", target}});
            // Case folding included: a target that is only another member's old name is fine, because it moves away.
            const QString key = target.toCaseFolded();
            const bool repeated = tos.contains(key);
            tos.insert(key);
            if (repeated || (!froms.contains(key) && (QFileInfo::exists(target) || QFileInfo(target).isSymLink()))) {
                collisions.append(QVariantMap{{"path", assets::detail::displayPath(from)}, {"target", target}});
            }
        }
    } else if (error.isEmpty()) {
        const QVariantMap validation = validateName(parent, newName, plan.source);
        const QString target = clean(QDir(parent).filePath(newName));
        if (!validation.value(QStringLiteral("valid")).toBool()) {
            error = validation.value(QStringLiteral("error")).toString();
            if (QFileInfo::exists(target)) collisions.append(QVariantMap{{"path", plan.source}, {"target", target}});
        }
        renames.append(QVariantMap{{"from", plan.source}, {"to", target}});
        // Whose marks it shares under the new name.
        const bool looksAround = newName != sourceInfo.fileName() && plan.snapshot && plan.snapshot->kind == TargetKind::File && mayShare(source, assets::detail::nativePath(target));
        if (ownSidecars && error.isEmpty()) {
            plan.takesAlong = looksAround && !assets::detail::neverHasSidecar(source);
            plan.along = alongWith(expansion, parent, newName);
            std::optional<Neighbours> neighbours;
            if (looksAround) neighbours.emplace(plan.source, newName, bringsStem(plan.along));
            plan.along = whoNeedsThem(plan.source, std::move(plan.along), cancel, neighbours ? &*neighbours : nullptr);
            if (cancel.stop_requested()) { plan.cancelled = true; return plan; }
            if (neighbours) {
                Around around = neighbours->take();
                plan.shared = std::move(around.shared);
                for (const Along& one : around.own) plan.own << one.from;
            }
            if (error = whyNotAlong(plan.along, parent, target, collisions); error.isEmpty()) error = whyNoCopy(plan.along);
            if (!error.isEmpty()) summary.insert(QStringLiteral("sidecarProblem"), error);
            std::map<QString, const Along*> byPath;
            for (const Along& one : plan.along) {
                byPath.emplace(one.from, &one);
                if (!one.stays && !one.gone && one.from != one.to) renames.append(QVariantMap{{"from", one.from}, {"to", one.to}});
            }
            QVariantList companions = summary.value(QStringLiteral("companions")).toList();
            for (QVariant& value : companions) { // what becomes of each
                QVariantMap row = value.toMap();
                const auto one = byPath.find(clean(row.value(QStringLiteral("path")).toString()));
                if (one == byPath.end()) continue;
                if (one->second->stays || one->second->gone) row.insert(QStringLiteral("included"), false);
                if (one->second->gone) row.insert(QStringLiteral("exclusion"), QStringLiteral("missing"));
                else if (!one->second->neededBy.isEmpty()) {
                    row.insert(QStringLiteral("exclusion"), one->second->stays ? QStringLiteral("needed") : QStringLiteral("copied"));
                    row.insert(QStringLiteral("neededBy"), one->second->neededBy);
                }
                else if (one->second->copy) summary.insert(QStringLiteral("companionsIncomplete"), true); // nobody knows who needs it
                value = row;
            }
            summary.insert(QStringLiteral("companions"), companions);
        }
        else if (looksAround && error.isEmpty()) {
            Neighbours neighbours(plan.source, newName, false);
            neighbours.readFolder(cancel);
            if (cancel.stop_requested()) { plan.cancelled = true; return plan; }
            plan.shared = neighbours.take().shared;
        }
        if (const QString sharing = error.isEmpty() ? sharingText(plan.shared, newName) : QString(); !sharing.isEmpty()) summary.insert(QStringLiteral("sharing"), sharing);
        plan.executable = error.isEmpty() && newName != sourceInfo.fileName();
    }
    summary.insert(QStringLiteral("renames"), renames);
    summary.insert(QStringLiteral("collisions"), collisions);
    summary.insert(QStringLiteral("valid"), error.isEmpty());
    summary.insert(QStringLiteral("error"), error);
    summary.insert(QStringLiteral("collisionFallback"), scope == assets::Scope::Asset && collisionFallback);
    summary.insert(QStringLiteral("refused"), scope == assets::Scope::Asset);
    if (scope == assets::Scope::Asset) {
        summary.insert(QStringLiteral("refusal"), QCoreApplication::translate("Rename", "Renaming a whole set of files together isn't available yet. If one file failed partway, the others couldn't be put back automatically."));
    }
    plan.summary = std::move(summary);
    return plan;
}

} // namespace

struct MutationService::Private {
    QThreadPool* pool = new QThreadPool; // heap-allocated so a worker wedged on a dead share can be abandoned at teardown
    std::stop_source planStop;
    quint64 nextId{}, planningId{}, readyId{}, runningId{};
    std::optional<RenamePlan> ready;
    quint64 folderId{};                     // the folder being created
    QString unrecordedFolder;               // could not be recorded; asking for it again accepts that

    Private() { pool->setMaxThreadCount(3); } // a preview, a rename and a new folder; a wedged one never blocks another
    ~Private() {
        planStop.request_stop();
        if (pool->waitForDone(5000)) delete pool;
    }
};

MutationService::MutationService(QObject* parent)
    : QObject(parent), d(std::make_unique<Private>()) {}

MutationService::~MutationService() = default;

QVariantMap MutationService::validateTargetName(const QString& parentDirectory,
                                               const QString& newName,
                                               const QString& currentPath) const {
    return validateName(parentDirectory, newName, currentPath);
}

namespace {
QVariantMap validateName(const QString& parentDirectory, const QString& newName, const QString& currentPath) {
    QVariantMap result;
    result[QStringLiteral("valid")] = false;
    result[QStringLiteral("error")] = QString();
    result[QStringLiteral("isCaseOnly")] = false;

    QString syntaxError;
    if (!MutationService::isValidFileName(newName, &syntaxError)) {
        result[QStringLiteral("error")] = syntaxError;
        return result;
    }

    if (const QString why = name_guard::refusal({parentDirectory, currentPath}); !why.isEmpty()) {
        result[QStringLiteral("error")] = why;
        return result;
    }
    const QString cleanParent = clean(parentDirectory);
    const QString targetPath = clean(QDir(cleanParent).filePath(newName));

    if (!currentPath.isEmpty()) {
        const QString cleanCurrent = clean(currentPath);
        if (const QString why = renameRefusal(cleanCurrent); !why.isEmpty()) {
            result[QStringLiteral("error")] = why;
            result[QStringLiteral("isFolder")] = QFileInfo(cleanCurrent).isDir(); // the dialog still says what it is
            return result;
        }
        if (glancelot::detail::tooLongForCommands(assets::detail::nativePath(targetPath))) {
            result[QStringLiteral("error")] = QCoreApplication::translate("Rename", "This name makes the path too long. Choose a shorter one.");
            return result;
        }
        if (cleanCurrent == targetPath) {
            // Name is unchanged - valid
            result[QStringLiteral("valid")] = true;
            result[QStringLiteral("isFolder")] = QFileInfo(cleanCurrent).isDir(); // what the dialog is renaming, asked once as it opens
            return result;
        }

        if (cleanCurrent.compare(targetPath, Qt::CaseInsensitive) == 0) {
            // Case-only rename of the current item - valid!
            result[QStringLiteral("valid")] = true;
            result[QStringLiteral("isCaseOnly")] = true;
            return result;
        }
    } else if (glancelot::detail::tooLongForCommands(assets::detail::nativePath(targetPath))) { // a new folder, which no command could change again
        const bool anyName = glancelot::detail::tooLongForCommands(assets::detail::nativePath(cleanParent + QStringLiteral("/x")));
        result[QStringLiteral("error")] = anyName ? QCoreApplication::translate("Rename", "The path is too long to add a folder here. Shorten the name of a folder above it, then try again.") : QCoreApplication::translate("Rename", "This name makes the path too long. Choose a shorter one.");
        return result;
    }

    // Check collision with another item in parent directory
    if (QFileInfo::exists(targetPath) || QDir(targetPath).exists()) {
        result[QStringLiteral("error")] = QStringLiteral("An item with this name already exists.");
        return result;
    }

    result[QStringLiteral("valid")] = true;
    return result;
}
}

QString MutationService::suggestNewFolderName(const QString& parentDirectory,
                                             const QString& baseName) const {
    const QString cleanParent = clean(parentDirectory);
    const QString initial = baseName.trimmed().isEmpty() ? QStringLiteral("New Folder") : baseName.trimmed();

    QString candidate = initial;
    QString targetPath = clean(QDir(cleanParent).filePath(candidate));
    if (!QFileInfo::exists(targetPath) && !QDir(targetPath).exists()) {
        return candidate;
    }

    int suffix = 2;
    while (suffix < 10000) {
        candidate = QStringLiteral("%1 (%2)").arg(initial).arg(suffix);
        targetPath = clean(QDir(cleanParent).filePath(candidate));
        if (!QFileInfo::exists(targetPath) && !QDir(targetPath).exists()) {
            return candidate;
        }
        ++suffix;
    }

    return candidate;
}

QVariantMap MutationService::renamePath(const QString& sourcePath, const QString& newName) {
    QVariantMap result = performRename(sourcePath, newName, Journaling::Never);
    const bool unchanged = result.take(QStringLiteral("unchanged")).toBool();
    if (result.value(QStringLiteral("success")).toBool() && !unchanged) {
        emit pathRenamed(result.value(QStringLiteral("oldPath")).toString(), result.value(QStringLiteral("newPath")).toString());
    }
    return result;
}

quint64 MutationService::planRename(const QString& sourcePath, const QString& newName, const QString& scope, const QVariant& seen) {
    // A newer preview supersedes the one being built and the one waiting. Empty only withdraws.
    d->planStop.request_stop();
    d->planStop = std::stop_source{};
    d->ready.reset();
    d->readyId = d->planningId = 0;
    if (sourcePath.isEmpty()) return 0;
    const quint64 id = ++d->nextId;
    d->planningId = id;
    auto* watcher = new QFutureWatcher<RenamePlan>(this);
    connect(watcher, &QFutureWatcher<RenamePlan>::finished, this, [this, watcher, id] {
        RenamePlan plan = watcher->result();
        watcher->deleteLater();
        if (id != d->planningId) return; // superseded: an older name can't replace a newer preview
        d->planningId = 0;
        if (plan.cancelled) return;
        plan.summary.insert(QStringLiteral("id"), id);
        d->ready = std::move(plan);
        d->readyId = id;
        const QVariantMap summary = d->ready->summary; // a receiver may withdraw the plan while the next one still reads this
        emit renamePlanReady(id, summary);
    });
    watcher->setFuture(QtConcurrent::run(d->pool, [sourcePath, newName, scope, expected = SeenFiles::from(seen), cancel = d->planStop.get_token()] {
        RenamePlan plan = buildRenamePlan(sourcePath, newName, scope, expected, cancel);
        if (plan.executable && !plan.cancelled) mutation_journal::markUnrecorded(plan.summary, mutation_journal::cannotRecord());
        return plan;
    }));
    return id;
}

bool MutationService::confirmRename(quint64 id) {
    // Asset scope is never executable until B2: it needs the journal to recover from a partial failure.
    if (id == 0 || id != d->readyId || !d->ready || !d->ready->executable || d->runningId) return false;
    const auto plan = std::make_shared<const RenamePlan>(std::move(*d->ready));
    d->ready.reset();
    d->readyId = 0; // one confirmation per plan
    d->runningId = id;
    using Outcome = QVariantMap;
    auto* watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher, id, plan] {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        d->runningId = 0;
        if (result.value(QStringLiteral("unrecorded")).toBool() && !d->planningId && !d->readyId) {
            // Nothing was renamed. Back to the prompt once, which now says that this can't be recorded. Once something newer was
            // asked for, it is a failure like any other, whose error is the whole notice.
            d->ready = *plan;
            d->readyId = ++d->nextId;
            d->ready->summary.insert(QStringLiteral("id"), d->readyId);
            d->ready->summary.insert(QStringLiteral("replaces"), id);
            mutation_journal::markUnrecorded(d->ready->summary, result.value(QStringLiteral("unrecordedReason")).toString());
            const QVariantMap summary = d->ready->summary; // as above
            emit renamePlanReady(d->readyId, summary);
            return;
        }
        const bool success = result.value(QStringLiteral("success")).toBool();
        const QString from = result.value(QStringLiteral("oldPath")).toString(), to = result.value(QStringLiteral("newPath")).toString();
        // Once, for the file itself, after its .xmp files. Also when it couldn't get its old name back.
        if ((success && !result.value(QStringLiteral("unchanged")).toBool()) || result.value(QStringLiteral("moved")).toBool()) emit pathRenamed(from, to);
        emit renameFinished(id, QVariantList{QVariantMap{{"from", from}, {"to", to}, {"success", success}, {"error", result.value(QStringLiteral("error"))},
                                                        {"stranded", result.value(QStringLiteral("stranded")).toBool()}}});
    });
    watcher->setFuture(QtConcurrent::run(d->pool, [plan]() -> QVariantMap {
        // What the preview named or nothing: a replaced or vanished source is reported, never substituted.
        if (const QString why = plan->snapshot ? notThePreviewed(*plan->snapshot) : QStringLiteral("Missing: it no longer exists."); !why.isEmpty())
            return {{"success", false}, {"oldPath", plan->source}, {"newPath", QString()}, {"error", why}};
        return performRename(plan->source, plan->newName, plan->summary.value(QStringLiteral("unrecorded")).toBool() ? Journaling::IfPossible : Journaling::Required, plan.get());
    }));
    return true;
}

namespace {
bool renameItem(const QString& from, const QString& to, int& code) {
    if (copy_safety::renameNoReplace(from, to, &code)) return true;
#ifndef Q_OS_WIN
    // A filesystem without a no-replace rename, for a file: take the name with an empty file of our own, which fails if anything
    // has it, and rename over that.
    if (code != EINVAL && code != ENOSYS && code != EOPNOTSUPP) return false;
    const QByteArray source = QFile::encodeName(from), target = QFile::encodeName(to);
    struct stat info {};
    if (::lstat(source.constData(), &info) != 0 || S_ISDIR(info.st_mode)) return false;
    const int placeholder = ::open(target.constData(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (placeholder < 0) { code = errno; return false; }
    ::close(placeholder);
    if (::rename(source.constData(), target.constData()) == 0) return true;
    code = errno;
    ::unlink(target.constData());
#endif
    return false;
}
enum class RenameFailure { Taken, InUse, Denied, Other };
RenameFailure renameFailure(int code) {
#ifdef Q_OS_WIN
    const bool taken = code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS;
    const bool inUse = code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION;
    const bool denied = code == ERROR_ACCESS_DENIED || code == ERROR_WRITE_PROTECT;
#else
    const bool taken = code == EEXIST || code == ENOTEMPTY;
    const bool inUse = code == EBUSY;
    const bool denied = code == EACCES || code == EPERM || code == EROFS;
#endif
    return taken ? RenameFailure::Taken : inUse ? RenameFailure::InUse : denied ? RenameFailure::Denied : RenameFailure::Other;
}
// What the system said, in words that help where they can.
QString renameError(int code) {
    switch (renameFailure(code)) {
    case RenameFailure::Taken: return QStringLiteral("An item with this name already exists.");
    case RenameFailure::InUse: return QCoreApplication::translate("Rename", "It's open in another app. Close it there and try again.");
    case RenameFailure::Denied: return QCoreApplication::translate("Rename", "It couldn't be renamed. You may not have permission, or it may be open in another app.");
    case RenameFailure::Other: break;
    }
    return QCoreApplication::translate("Rename", "It couldn't be renamed: %1").arg(qt_error_string(code).trimmed());
}
journal::Outcome journalOutcome(int code) {
    switch (renameFailure(code)) {
    case RenameFailure::Taken: return journal::Outcome::Collision;
    case RenameFailure::InUse: return journal::Outcome::InUse;
    case RenameFailure::Denied: return journal::Outcome::Denied;
    case RenameFailure::Other: break;
    }
    return journal::Outcome::Failed;
}
// Records an operation: `items` takes one number for each intent. False when it must not run; `result` then says why.
bool record(mutation_journal::Recording& recording, std::vector<journal::ItemIntent> intents, Journaling journaling, QVariantMap& result, std::vector<mutation_journal::Recording::Item>& items) {
    using mutation_journal::Recording;
    if (journaling == Journaling::Never) return true;
    journal::OperationHeader header;
    header.kind = intents.front().kind;
    header.itemCount = quint32(intents.size());
    for (const journal::ItemIntent& intent : intents)
        for (const QString& path : {intent.source.path, intent.target, intent.backupPath, intent.partialPath, intent.requestedBy}) header.totalPathBytes += mutation_journal::pathBytes(path);
    if (recording.begin(header) == Recording::Begin::Failed && journaling == Journaling::Required) {
        mutation_journal::markUnrecorded(result, recording.why());
        result[QStringLiteral("error")] = mutation_journal::unrecordedText(recording.why()); // the reason too, for whoever is no longer asked
        return false;
    }
    if (!recording.on()) return true;
    if (!recording.plan(intents, items)) {
        result[QStringLiteral("error")] = mutation_journal::stoppedText();
        return false;
    }
    return true;
}
journal::TargetSnapshot journalSnapshot(const QString& path) {
    std::error_code error;
    const auto now = glancelot::detail::readTarget(assets::detail::nativePath(path), error);
    journal::TargetSnapshot snapshot = now ? mutation_journal::snapshotOf(*now) : journal::TargetSnapshot{};
    snapshot.path = path;
    return snapshot;
}
QString notCopied() { return QCoreApplication::translate("Rename", "It couldn't be copied. Check that there is free space on the drive, then try again."); }
// One file that gets a new name, or with `partial` a copy that gets it. `at` is the name it has now, empty for a copy without one.
struct Step {
    QString from, to, between, partial, at; // `between`: the name that a case-only rename may go through
    bool made{};                            // the copy is there, as `partial`
    journal::Outcome outcome{journal::Outcome::Cancelled};
    QString why{};
    bool copies() const { return !partial.isEmpty(); }
    void failed(journal::Outcome what, const QString& message) { outcome = what; why = message; }
};
// Gives the file at `from` the name `to`, never over anything that stands there, whenever it appeared: an earlier check only gives an early
// answer. Returns the name that it has now; `code` is the system's error when that isn't `to`.
QString giveName(const QString& from, const QString& to, const QString& between, int& code) {
    if (renameItem(from, to, code)) return to;
    // Where names ignore case, a new name that differs only in case can count as taken by the item itself. It then goes
    // through a name of its own. Anything else at the new name is another item.
    if (between.isEmpty()
        || (copy_safety::presenceOf(to) == copy_safety::Presence::Present
            && copy_safety::compareFileIdentity(from, to) != copy_safety::FileIdentityMatch::Same)) return from;
    if (!renameItem(from, between, code)) return from;
    if (renameItem(between, to, code)) return to;
    int back = 0;
    return renameItem(between, from, back) ? from : between;
}
bool take(Step& step) {
    if (step.copies()) {
        QString said;
        const bool placed = copy_safety::placeNewFile(step.partial, step.to, &said);
        if (placed) step.at = step.to;
        step.outcome = placed && said.isEmpty() ? journal::Outcome::Done : journal::Outcome::Failed;
        if (step.outcome == journal::Outcome::Done) return true;
        if (!placed && copy_safety::presenceOf(step.to) == copy_safety::Presence::Present) step.failed(journal::Outcome::Collision, QStringLiteral("An item with this name already exists."));
        else step.why = notCopied();
        return false;
    }
    int code = 0;
    step.at = giveName(step.from, step.to, step.between, code);
    if (step.at == step.to) { step.outcome = journal::Outcome::Done; return true; }
    step.failed(journalOutcome(code), renameError(code));
    return false;
}
bool giveBack(Step& step) { // after take()
    int code = 0;
    if (step.copies()) {
        if (!renameItem(step.to, step.partial, code)) return false;
        step.at.clear();
        return true;
    }
    step.at = giveName(step.to, step.from, step.between, code);
    return step.at == step.from;
}
// Performs the rename and reports it, without touching the service, so a worker can run it too. Only a worker may record it.
QVariantMap performRename(const QString& sourcePath, const QString& newName, Journaling journaling, const RenamePlan* confirmed) {
    QVariantMap result;
    result[QStringLiteral("success")] = false;
    result[QStringLiteral("oldPath")] = clean(sourcePath);
    result[QStringLiteral("newPath")] = QString();
    result[QStringLiteral("error")] = QString();

    const QString cleanSource = clean(sourcePath);
    const QString unsupported = renameRefusal(cleanSource);
    QFileInfo srcInfo(cleanSource);
    if (!unsupported.isEmpty() || !srcInfo.exists()) {
        result[QStringLiteral("error")] = !unsupported.isEmpty() ? unsupported : QStringLiteral("Source item does not exist.");
        return result;
    }

    const QString parentDir = clean(srcInfo.dir().absolutePath());
    const QVariantMap validation = validateName(parentDir, newName, cleanSource);
    if (!validation.value(QStringLiteral("valid")).toBool()) {
        result[QStringLiteral("error")] = validation.value(QStringLiteral("error")).toString();
        return result;
    }

    const QString cleanTarget = clean(QDir(parentDir).filePath(newName));
    if (cleanSource == cleanTarget) {
        result[QStringLiteral("success")] = true;
        result[QStringLiteral("newPath")] = cleanTarget;
        result[QStringLiteral("unchanged")] = true;
        return result;
    }

    // The name a case-only rename may go through is recorded before the first step: after a crash, nothing else tells whose it is.
    const auto between = [&parentDir](bool caseOnly) { return caseOnly ? clean(QDir(parentDir).filePath(QStringLiteral(".tmp_rename_%1").arg(QUuid::createUuid().toString(QUuid::Id128)))) : QString(); };
    std::vector<Step> steps{{cleanSource, cleanTarget, between(validation.value(QStringLiteral("isCaseOnly")).toBool()), {}, cleanSource}};
    // Who else needs the .xmp files is asked again, and before the photo has its new name: where case tells names apart, it would then
    // look like another file that needs them. The copies come last, because only a rename can part the photo from its ratings.
    std::vector<Along> along = confirmed ? confirmed->along : std::vector<Along>{};
    if (confirmed && confirmed->snapshot && confirmed->snapshot->kind == TargetKind::File && mayShare(assets::detail::nativePath(cleanSource), assets::detail::nativePath(cleanTarget))) {
        const auto lookAround = [&] {
            Neighbours neighbours(cleanSource, newName, bringsStem(along));
            if (!along.empty()) along = whoNeedsThem(cleanSource, std::move(along), {}, &neighbours); // one listing for both
            else neighbours.askForNames();
            return neighbours.take();
        };
        Around around = lookAround();
        // An .xmp file that came while the dialog was open goes along as well, as if it had been there.
        const auto known = [&](const Along& one) {
            return confirmed->own.contains(one.from, Qt::CaseInsensitive) || std::any_of(along.begin(), along.end(), [&](const Along& other) { return other.from.compare(one.from, Qt::CaseInsensitive) == 0; });
        };
        std::vector<Along> came;
        if (confirmed->takesAlong) for (Along& one : around.own) if (!known(one)) came.push_back(std::move(one));
        if (!came.empty()) {
            const auto planned = std::ptrdiff_t(along.size());
            std::move(came.begin(), came.end(), std::back_inserter(along));
            around = lookAround();
            // IMG.xmp beside a photo is the photo's, and a video has only its own.
            if (assets::detail::namedAsVideo(assets::detail::nativePath(cleanSource)))
                along.erase(std::remove_if(along.begin() + planned, along.end(), [](const Along& one) { return !one.full && !one.neededBy.isEmpty(); }), along.end());
            QVariantList taken;
            if (const QString why = whyNotAlong(along, parentDir, cleanTarget, taken); !why.isEmpty()) {
                result[QStringLiteral("error")] = why;
                return result;
            }
        }
        leaveOutOwn(around.shared, along, cleanTarget);
        const auto untold = [](const QStringList& now, const QStringList& told) {
            const auto one = std::find_if(now.begin(), now.end(), [&](const QString& name) { return !told.contains(name, Qt::CaseInsensitive); });
            return one == now.end() ? QString() : *one;
        };
        if (const QString name = untold(around.shared.files, confirmed->shared.files); !name.isEmpty())
            result[QStringLiteral("error")] = QCoreApplication::translate("Rename", "It wasn't renamed, because “%1” has come into this folder and would share these ratings. Press Rename again if that is right.").arg(glancelot::detail::displayName(name));
        else if (const QString ratings = untold(around.shared.ratings, confirmed->shared.ratings); !ratings.isEmpty())
            result[QStringLiteral("error")] = QCoreApplication::translate("Rename", "It wasn't renamed, because “%1” has come into this folder and it would show those ratings. Press Rename again if that is right.").arg(glancelot::detail::displayName(ratings));
        else if (const QString why = whyNoCopy(along); !why.isEmpty()) result[QStringLiteral("error")] = why;
        if (!result.value(QStringLiteral("error")).toString().isEmpty()) return result;
    }
    for (const bool copies : {false, true}) for (const Along& one : along) {
        if (one.stays || one.gone || one.from == one.to || one.copy != copies) continue;
        steps.push_back(copies ? Step{one.from, one.to, {}, copy_safety::temporaryPathFor(one.to), {}}
                               : Step{one.from, one.to, between(one.from.compare(one.to, Qt::CaseInsensitive) == 0), {}, one.from});
    }
    mutation_journal::Recording recording;
    std::vector<mutation_journal::Recording::Item> items;
    if (journaling != Journaling::Never) {
        std::vector<journal::ItemIntent> intents;
        for (const Step& step : steps) {
            journal::ItemIntent intent;
            intent.kind = step.copies() ? journal::Kind::Copy : journal::Kind::Rename;
            intent.source = journalSnapshot(step.from);
            intent.target = step.to;
            intent.backupPath = step.between;
            intent.partialPath = step.partial;
            if (!intents.empty()) intent.requestedBy = cleanSource;
            intents.push_back(std::move(intent));
        }
        if (!record(recording, std::move(intents), journaling, result, items)) return result;
    }
    const auto finish = [&] {
        for (const Step& step : steps) if (step.made && step.at != step.to) QFile::remove(step.partial); // our own copy, which got no name
        if (!recording.on()) return;
        for (std::size_t i = 0; i < steps.size(); ++i) {
            const Step& step = steps[i];
            journal::ItemOutcome done;
            done.outcome = step.outcome;
            done.message = step.why;
            if (step.outcome == journal::Outcome::Done) {
                done.resultIdentity = journalSnapshot(step.to).identity;
                done.undo = std::uint32_t(step.copies() ? journal::UndoCapability::TrashCopy : journal::UndoCapability::ReverseRename);
            }
            recording.outcome(items[i], std::move(done));
        }
        recording.finish(journal::State::Completed);
    };
    Step& photo = steps.front();

    if (const QString why = confirmed && confirmed->snapshot ? notThePreviewed(*confirmed->snapshot) : QString(); !why.isEmpty()) {
        result[QStringLiteral("error")] = why;
        photo.failed(why.startsWith(QLatin1String("Missing")) ? journal::Outcome::Missing : why.startsWith(QLatin1String("Changed")) ? journal::Outcome::Changed : journal::Outcome::Failed, why);
        finish();
        return result;
    }
    // Each in turn. The copies are made before anything gets a new name, and take theirs at the end.
    Step* broken = nullptr;
    for (Step& step : steps) if (!broken && step.copies() && !(step.made = copy_safety::copyToTemporary(step.from, step.partial))) {
        step.failed(journal::Outcome::Failed, notCopied());
        broken = &step;
    }
    for (Step& step : steps) if (!broken && !take(step)) broken = &step;
    if (!broken) {
        for (const Step& step : steps) // as every copy takes it over
            if (step.copies() && !(QFile::permissions(step.from) & QFileDevice::WriteOwner)) copy_safety::makeReadOnly(step.to);
        finish();
        result[QStringLiteral("success")] = true;
        result[QStringLiteral("newPath")] = cleanTarget;
        return result;
    }
    // All or nothing: a photo whose .xmp file has another name has lost its ratings. The photo goes back first. If it can't, what has its
    // new name already stays with it.
    if (broken != &photo) for (Step& step : steps) {
        if (step.at != step.to) continue;
        if (!giveBack(step)) { if (&step == &photo) break; continue; }
        if (&step != broken) step.failed(journal::Outcome::Cancelled, {});
    }
    for (Step& step : steps) {
        if (!step.copies() && step.at != step.to && step.at != step.from) step.outcome = journal::Outcome::OriginalDisplaced;
    }
    const bool whole = std::all_of(steps.begin(), steps.end(), [](const Step& step) { return step.copies() || step.at == step.from; });
    if (whole) {
        QString error = broken == &photo ? photo.why
            : QCoreApplication::translate("Rename", "The file keeps its name, because its .xmp file “%1” couldn't be renamed with it. %2").arg(shownName(broken->from), broken->why);
        // Our copy has its name and couldn't be removed again. Nothing is lost, but it would be read for a photo that gets that name.
        for (const Step& step : steps) if (step.copies() && step.at == step.to)
            error += QLatin1Char(' ') + QCoreApplication::translate("Rename", "The copy “%1” couldn't be removed from this folder. Delete it if you don't need it.").arg(shownName(step.to));
        result[QStringLiteral("error")] = error;
    } else {
        result[QStringLiteral("stranded")] = true; // something isn't under its old name, and only this says what
        if (broken == &photo) {
            result[QStringLiteral("error")] = QCoreApplication::translate("Rename", "The rename stopped halfway, and the old name couldn't be put back. The item is now called “%1”, in “%2”. Nothing in it was changed.")
                .arg(shownName(photo.at), glancelot::detail::displayName(QDir::toNativeSeparators(parentDir)));
            photo.why = result.value(QStringLiteral("error")).toString();
        } else {
            QStringList ratings;
            for (const Step& step : steps) if (&step != &photo) ratings << shownName(step.copies() && step.at.isEmpty() ? step.from : step.at);
            result[QStringLiteral("error")] = QCoreApplication::translate("Rename", "The rename stopped halfway, and not every old name could be put back. The file is now called “%1”, and its ratings are in “%2”. Nothing in them was changed.")
                .arg(shownName(photo.at), ratings.join(QStringLiteral("”, “")));
        }
        if (photo.at == photo.to) { // the program follows it
            result[QStringLiteral("newPath")] = cleanTarget;
            result[QStringLiteral("moved")] = true;
        }
    }
    finish();
    return result;
}

QVariantMap makeFolder(const QString& parentDirectory, const QString& folderName, Journaling journaling) {
    QVariantMap result;
    result[QStringLiteral("success")] = false;
    result[QStringLiteral("path")] = QString();
    result[QStringLiteral("error")] = QString();

    const QString cleanParent = clean(parentDirectory);
    const QString unsupported = name_guard::refusal({cleanParent});
    QDir parentDir(cleanParent);
    if (!unsupported.isEmpty() || !parentDir.exists()) {
        result[QStringLiteral("error")] = !unsupported.isEmpty() ? unsupported : QStringLiteral("Parent directory does not exist.");
        return result;
    }

    const QVariantMap validation = validateName(cleanParent, folderName, {});
    if (!validation.value(QStringLiteral("valid")).toBool()) {
        result[QStringLiteral("error")] = validation.value(QStringLiteral("error")).toString();
        return result;
    }

    const QString cleanTarget = clean(parentDir.filePath(folderName));
    mutation_journal::Recording recording;
    std::vector<mutation_journal::Recording::Item> items;
    journal::ItemIntent intent;
    intent.kind = journal::Kind::CreateFolder;
    intent.source.path = intent.target = cleanTarget;
    intent.source.kind = TargetKind::Folder;
    if (!record(recording, {std::move(intent)}, journaling, result, items)) return result;
    bool made = parentDir.mkdir(folderName);
    if (!made) result[QStringLiteral("error")] = QStringLiteral("The system didn't allow it. Check that you can write to this folder.");
    // Not in a call that answers at once: it would wait for the drive, perhaps on the GUI thread.
    const bool saved = !made || journaling == Journaling::Never || copy_safety::saveNamesIn(cleanParent);
    if (!saved) {
        made = false;
        result[QStringLiteral("error")] = QStringLiteral("The drive reported an error.");
    }
    if (recording.on()) {
        journal::ItemOutcome outcome;
        outcome.outcome = made ? journal::Outcome::Done : journal::Outcome::Failed;
        outcome.message = result.value(QStringLiteral("error")).toString();
        if (made) outcome.resultIdentity = journalSnapshot(cleanTarget).identity;
        recording.outcome(items.front(), std::move(outcome));
        recording.finish(journal::State::Completed);
    }
    if (!saved && !parentDir.rmdir(folderName)) { // our own, and only while it is empty
        result[QStringLiteral("left")] = true;
        result[QStringLiteral("error")] = QStringLiteral("The drive reported an error, and the new folder couldn't be removed again.");
    }
    if (!made) return result;

    result[QStringLiteral("success")] = true;
    result[QStringLiteral("path")] = cleanTarget;
    // After an earlier error for the place the drive isn't believed any more, so the person is told.
    if (journaling != Journaling::Never && copy_safety::isInUnsavedFolder(cleanParent)) result[QStringLiteral("unconfirmed")] = true;
    return result;
}
}

QVariantMap MutationService::createFolder(const QString& parentDirectory, const QString& folderName) {
    const QVariantMap result = makeFolder(parentDirectory, folderName, Journaling::Never);
    if (result.value(QStringLiteral("success")).toBool()) emit folderCreated(result.value(QStringLiteral("path")).toString());
    return result;
}

quint64 MutationService::startCreateFolder(const QString& parentDirectory, const QString& folderName) {
    if (folderName.isEmpty()) { d->unrecordedFolder.clear(); return 0; } // only withdraws the offer, as an empty planRename does
    if (d->folderId) return 0;
    const quint64 id = d->folderId = ++d->nextId;
    const QString wanted = clean(QDir(clean(parentDirectory)).filePath(folderName));
    const Journaling journaling = std::exchange(d->unrecordedFolder, QString()) == wanted ? Journaling::IfPossible : Journaling::Required;
    auto* watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, id, wanted] {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        d->folderId = 0;
        if (result.value(QStringLiteral("unrecorded")).toBool()) d->unrecordedFolder = wanted;
        if (result.value(QStringLiteral("success")).toBool()) emit folderCreated(result.value(QStringLiteral("path")).toString());
        emit folderFinished(id, result);
    });
    watcher->setFuture(QtConcurrent::run(d->pool, [parentDirectory, folderName, journaling] { return makeFolder(parentDirectory, folderName, journaling); }));
    return id;
}

} // namespace glancelot

