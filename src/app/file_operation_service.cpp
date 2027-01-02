#include "../core/link_policy.hpp"
#include "../core/perf_context.hpp"
#include "../core/read_target.hpp"
#include "../core/same_file.hpp"
#include "name_guard.hpp"
#include <QCoreApplication>
#include "glancelot/file_operation_service.hpp"
#include "glancelot/file_operations.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/seen_files.hpp"
#include "asset_group_internal.hpp"
#include "mutation_journal.hpp"
#include "platform_trash.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPromise>
#include <QThreadPool>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <compare>
#include <map>
#include <optional>
#include <set>
#include <stop_token>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <sherrors.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#endif

namespace fs = std::filesystem;
using namespace glancelot;

namespace {
QString displayPath(const fs::path& path) {
#ifdef Q_OS_WIN
    return QDir::fromNativeSeparators(QString::fromStdWString(path.native()));
#else
    return QFile::decodeName(path.native().c_str());
#endif
}
fs::path nativePath(const QString& path) {
#ifdef Q_OS_WIN
    return fs::path(QDir::toNativeSeparators(path).toStdWString());
#else
    return fs::path(QFile::encodeName(path).constData());
#endif
}
// After a reported success the original must be gone (or be a different item that appeared since).
bool stillPresent(const MutationTarget& target) {
    std::error_code error;
    const auto now = snapshotTarget(target.path, error);
    return error || (now && now->identity == target.identity);
}

#ifdef Q_OS_WIN
class RecycleOnlySink final : public IFileOperationProgressSink {
public:
    bool refused{}, posted{}, recycled{};
    std::string token;                      // the Recycle Bin item, for the operation journal
    HRESULT result{S_OK};
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --references; if (left == 0) delete this; return left; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IFileOperationProgressSink)) *object = static_cast<IFileOperationProgressSink*>(this);
        if (!*object) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return E_FAIL; } // never copies
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    // The safety gate: the shell asks before deleting each item; anything it would not recycle is refused.
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem*) override {
        const HRESULT decision = HRESULT(platform_trash::preDeleteDecision(flags));
        if (FAILED(decision)) refused = true;
        return decision;
    }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem*, HRESULT hrDelete, IShellItem* newlyCreated) override {
        posted = true; result = hrDelete;
        recycled = newlyCreated != nullptr; // null means the item was deleted outright, not recycled
        PWSTR name = nullptr;
        if (newlyCreated && SUCCEEDED(newlyCreated->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &name))) {
            token = QString::fromWCharArray(name).toStdString();
            CoTaskMemFree(name);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return E_FAIL; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
private:
    ULONG references{1};
};
template<class T> struct ComRef {
    T* p{};
    ~ComRef() { if (p) p->Release(); }
    T** out() { return &p; }
};
std::string hresultText(HRESULT hr) {
    std::string text = std::system_category().message(int(hr));
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == '.')) text.pop_back();
    const std::string code = "0x" + QString::number(quint32(hr), 16).toStdString();
    return text.empty() || text == "unknown error" ? "shell error " + code : text + " (" + code + ")";
}
DeleteOutcome outcomeFor(HRESULT hr) {
    switch (hr) {
    case __HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED): case COPYENGINE_E_ACCESS_DENIED_SRC: // E_ACCESSDENIED is the first
    case COPYENGINE_E_REQUIRES_ELEVATION: case __HRESULT_FROM_WIN32(ERROR_WRITE_PROTECT):
        return DeleteOutcome::Denied;
    case __HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION): case __HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION):
    case COPYENGINE_E_SHARING_VIOLATION_SRC: case __HRESULT_FROM_WIN32(ERROR_USER_MAPPED_FILE):
        return DeleteOutcome::InUse;
    case __HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND): case __HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND): case COPYENGINE_E_PATH_NOT_FOUND_SRC:
        return DeleteOutcome::Missing;
    case COPYENGINE_E_RECYCLE_BIN_NOT_FOUND:
        return DeleteOutcome::TrashUnavailable;
    default:
        return DeleteOutcome::Failed;
    }
}
class ShellTrash final : public TrashBackend {
public:
    DeleteResult moveToTrash(const MutationTarget& target) override {
        DeleteResult out{target.path, DeleteOutcome::Failed, {}};
        if (name_guard::ambiguous({displayPath(target.path)})) { out.message = name_guard::text().toStdString(); return out; }
        // Windows doesn't keep such a file in the Recycle Bin of this computer (Microsoft, "Save disk space with OneDrive Files On-Demand").
        const auto content = target.kind == TargetKind::File ? glancelot::detail::contentOf(target.path) : glancelot::detail::Content::Here;
        if (content == glancelot::detail::Content::Unknown) {
            std::error_code error;
            if (!snapshotTarget(target.path, error) && !error) out.outcome = DeleteOutcome::Missing;
            out.message = QCoreApplication::translate("Delete","Windows couldn't tell whether its content is on this computer. Check that you can open its folder, then try again").toStdString();
            return out;
        }
        if (content == glancelot::detail::Content::Online) {
            out.message = QCoreApplication::translate("Delete","it is only online, and the Recycle Bin takes only files that are on this computer. Open it first, or delete it with the app or website that syncs it").toStdString();
            return out;
        }
        // IFileOperation requires a single-threaded apartment; each call owns its own initialization.
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (init == RPC_E_CHANGED_MODE) { out.message = QCoreApplication::translate("Delete","the shell file operation is unavailable on this thread").toStdString(); return out; }
        struct Uninit { bool on; ~Uninit() { if (on) CoUninitialize(); } } uninit{SUCCEEDED(init)};
        ComRef<IFileOperation> operation;
        HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(operation.out()));
        if (FAILED(hr)) { out.message = hresultText(hr); return out; }
        // No UI of any kind; recycle on delete; fail early. FOF_NOCONFIRMATION also answers the shell's "delete
        // permanently instead?" question with yes, which is why the sink's PreDeleteItem refusal is mandatory.
        hr = operation.p->SetOperationFlags(FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI
                                            | FOFX_EARLYFAILURE | FOF_NOCONFIRMMKDIR);
        if (FAILED(hr)) { out.message = hresultText(hr); return out; }
        ComRef<IShellItem> item;
        hr = SHCreateItemFromParsingName(target.path.c_str(), nullptr, IID_PPV_ARGS(item.out()));
        if (FAILED(hr)) { out.outcome = outcomeFor(hr); out.message = hresultText(hr); return out; }
        // The shell reads the path in its own way. What it found must be the very item that was checked.
        if (!platform_trash::isTarget(item.p, target)) {
            out.outcome = DeleteOutcome::Changed;
            out.message = QCoreApplication::translate("Delete","Windows found a different item under this name").toStdString();
            return out;
        }
        auto* sink = new RecycleOnlySink;
        struct Release { RecycleOnlySink* s; ~Release() { s->Release(); } } release{sink};
        hr = operation.p->DeleteItem(item.p, sink);
        if (FAILED(hr)) { out.message = hresultText(hr); return out; }
        hr = operation.p->PerformOperations();
        BOOL aborted = FALSE;
        operation.p->GetAnyOperationsAborted(&aborted);
        if (sink->refused) {
            out.outcome = DeleteOutcome::TrashUnavailable;
            out.message = QCoreApplication::translate("Delete","the Recycle Bin cannot take this item (no Recycle Bin on this drive, or the item is too large)").toStdString();
            return out;
        }
        if (sink->posted && FAILED(sink->result)) { out.outcome = outcomeFor(sink->result); out.message = hresultText(sink->result); return out; }
        if (FAILED(hr)) { out.outcome = outcomeFor(hr); out.message = hresultText(hr); return out; }
        if (aborted || !sink->posted) { out.message = QCoreApplication::translate("Delete","the shell stopped the operation").toStdString(); return out; }
        if (!sink->recycled) { out.message = QCoreApplication::translate("Delete","Windows did not report a Recycle Bin item").toStdString(); return out; }
        if (stillPresent(target)) { out.message = QCoreApplication::translate("Delete","the item is still in place after the move").toStdString(); return out; }
        out.outcome = DeleteOutcome::Trashed;
        out.trashToken = sink->token;
        return out;
    }
};
#else
class FreedesktopTrash final : public TrashBackend {
public:
    DeleteResult moveToTrash(const MutationTarget& target) override {
        DeleteResult out{target.path, DeleteOutcome::Failed, {}};
        const QString path = displayPath(target.path);
        QFile file(path);
        // Qt's freedesktop implementation renames into $XDG_DATA_HOME/Trash or the volume's .Trash-$uid; it never
        // copies, and a cross-device or permission failure leaves the original untouched.
        if (file.moveToTrash()) {
            if (stillPresent(target)) { out.message = QCoreApplication::translate("Delete","a copy reached the Trash but the original could not be removed").toStdString(); return out; }
            out.outcome = DeleteOutcome::Trashed;
            out.trashToken = file.fileName().toStdString(); // where it is now; Qt reports it when the platform does
            if (file.fileName() == path) out.trashToken.clear();
            return out;
        }
        std::error_code error;
        if (!snapshotTarget(target.path, error) && !error) { out.outcome = DeleteOutcome::Missing; out.message = QCoreApplication::translate("Delete","it no longer exists").toStdString(); return out; }
        const QFileInfo parent(QFileInfo(path).absolutePath());
        if (!parent.isWritable()) { out.outcome = DeleteOutcome::Denied; out.message = QCoreApplication::translate("Delete","you don't have permission to change its folder").toStdString(); return out; }
        out.outcome = DeleteOutcome::TrashUnavailable;
        out.message = (file.errorString().isEmpty() ? QStringLiteral("no usable Trash for this location") : file.errorString()).toStdString();
        return out;
    }
};
#endif

QString outcomeName(DeleteOutcome outcome) {
    switch (outcome) {
    case DeleteOutcome::Trashed: return "trashed";
    case DeleteOutcome::Missing: return "missing";
    case DeleteOutcome::Changed: return "changed";
    case DeleteOutcome::Denied: return "denied";
    case DeleteOutcome::InUse: return "inUse";
    case DeleteOutcome::TrashUnavailable: return "trashUnavailable";
    case DeleteOutcome::Cancelled: return "cancelled";
    default: return "failed";
    }
}
QString reasonName(const RejectedTarget& rejected) {
    switch (rejected.reason) {
    case PlanRejection::Missing: return "missing";
    case PlanRejection::Root: return "root";
    case PlanRejection::Duplicate: return "duplicate";
    case PlanRejection::ReadOnlyVolume: return "readOnlyVolume";
    case PlanRejection::Special: return "special";
    case PlanRejection::UnsupportedPath: return glancelot::detail::ambiguousName(rejected.path) ? "unsupportedPath"
        : rejected.message == glancelot::detail::kPathTooLong ? "pathTooLong" : rejected.message == glancelot::detail::kNotChecked ? "notChecked" : "pathInsideTooLong";
    case PlanRejection::AnotherFile: return rejected.message == glancelot::detail::kAnotherFolder ? "anotherFolder" : "anotherFile";
    case PlanRejection::ChangedSinceSeen: return "changedSinceSeen";
    default: return "inaccessible";
    }
}
// What a file that was asked for itself has to be: the one that was seen, or for a sidecar the one that is there now.
SeenFile expectedOf(const fs::path& path, const SeenFiles& seen) {
    const SeenFile was = seen.find(displayPath(path));
    std::error_code error;
    if (!was.known || !assets::detail::namedAsSidecar(path)) return was;
    const auto now = snapshotTarget(path, error);
    return now && assets::detail::requestedByName(was, *now) ? glancelot::detail::seenOf(*now) : was;
}
// ---- C2B: photos with their own sidecars
const QString kSidecars = QStringLiteral("sidecars"), kAssetInOrder = QStringLiteral("assetInOrder");
bool inOrder(const QString& scope) { return scope == kSidecars || scope == kAssetInOrder; }
bool isPhoto(const fs::path& path) { return assets::detail::namedAsPhoto(path) || isSupportedImage(path); }
// Of the companions, only the sidecars go. The others are listed as what stays.
void leaveOthers(assets::Expansion& expansion) {
    std::erase_if(expansion.included, [&expansion](const assets::Planned& one) {
        if (!one.companion || assets::detail::goesByName(one)) return false;
        if (expansion.excluded.size() < assets::kMaxExcludedListed) expansion.excluded.push_back({one.member.path, one.requestedBy, assets::Exclusion::NotApplicable});
        else ++expansion.excludedNotListed;
        return true;
    });
}
// ---- Which sidecars stay
bool isSidecar(const MutationTarget& target) { return target.kind == TargetKind::File && assets::detail::namedAsSidecar(target.path); }
// A sidecar goes only when no file is left that it may belong to, whatever the format of that file and whatever the reason that it stays.
// look() finds these files. It is asked for the plan, so that the question and its number are true, and again right before the sidecars
// of a folder go. Both times it reads the folder itself, once, because no list of formats has every file that can have a sidecar.
class SidecarRule {
public:
    // `wholeFolder`: the command takes what belongs with its files, so every file in the folder counts. Else the person named each file,
    // and a sidecar stays only for one of these.
    SidecarRule(const std::vector<MutationTarget>& targets, bool wholeFolder) : wholeFolder_(wholeFolder) {
        for (const auto& target : targets) if (isSidecar(target)) {
            wanted_[assets::detail::sidecarKeyOf(target.path)];
            folders_.try_emplace(target.path.parent_path(), target.path.filename());
        }
        if (!empty()) for (const auto& target : targets) if (target.kind == TargetKind::File && !isSidecar(target)) asked(target.path, true);
    }
    bool empty() const { return wanted_.empty(); }
    const std::map<fs::path, fs::path>& folders() const { return folders_; } // that have sidecars of the command, with one of them
    // A file of this command. False when it needs none of the sidecars.
    bool asked(const fs::path& file, bool goes) {
        const auto keys = assets::detail::sidecarKeysOf(file);
        bool needs = false;
        for (const std::string& key : keys) if (const auto one = wanted_.find(key); one != wanted_.end()) {
            needs = one->second.asked = true;
            one->second.photo = one->second.photo || (goes && isPhoto(file));
        }
        if (needs) asked_.insert(keys[0]);
        if (needs && goes) going_.insert(file.native());
        return needs;
    }
    bool hasAsked(const fs::path& sidecar) const { const auto one = wanted_.find(assets::detail::sidecarKeyOf(sidecar)); return one != wanted_.end() && one->second.asked; }
    // A file that the plan leaves out. The same file under the same name may be in the plan all the same, when it was asked for twice.
    void leftOut(const fs::path& file, assets::detail::LeftInPlace& left) const {
        const auto keys = assets::detail::sidecarKeysOf(file);
        if ((wanted_.contains(keys[0]) || wanted_.contains(keys[1])) && !goes(file, keys[0]) && !isFolder(file)) left.photo(file, true);
    }
    // One listing. Every file in the folder that needs one of the sidecars is noted in `left`; for the plan, without those that go. False
    // when the folder couldn't be read to its end.
    bool look(const fs::path& folder, bool forPlan, assets::detail::LeftInPlace& left, const std::stop_token& cancel) {
        const bool read = assets::detail::activeLookupBackend().readDirectory(folder, [&](const assets::ListingInput& entry) {
            if (cancel.stop_requested()) return false;
            if (assets::detail::namedAsSidecar(entry.path)) {
                if (const auto one = wanted_.find(assets::detail::sidecarKeyOf(entry.path)); one != wanted_.end()) one->second.listed = true;
                return true;
            }
            const auto keys = assets::detail::sidecarKeysOf(entry.path);
            const auto stem = wanted_.find(keys[1]);
            if (stem == wanted_.end() && !wanted_.contains(keys[0])) return true;
            const bool own = asked_.contains(keys[0]);
            if (forPlan ? goes(entry.path, keys[0]) : !wholeFolder_ && !own) return true;
            if (!entry.regularFile && isFolder(entry.path)) return true;
            // IMG.xmp is the photo's. A video beside it that the command doesn't take has only IMG.mov.xmp.
            left.photo(entry.path, true, !own && stem != wanted_.end() && stem->second.photo && assets::detail::namedAsVideo(entry.path));
            return true;
        });
        return read && !cancel.stop_requested();
    }
    // Whether the last look saw the sidecar itself. A folder that may not be read can look like an empty one.
    bool listed(const fs::path& sidecar) const { const auto one = wanted_.find(assets::detail::sidecarKeyOf(sidecar)); return one != wanted_.end() && one->second.listed; }
private:
    static bool isFolder(const fs::path& path) { const auto now = assets::detail::activeLookupBackend().snapshot(path); return now && now->kind == TargetKind::Folder; }
    bool goes(const fs::path& file, const std::string& key) const {
        if (going_.contains(file.native())) return true;
        if (!asked_.contains(key)) return false;             // and here it is called that in another case: the same file, or another one
        const auto folder = folders_.find(file.parent_path());
        return folder != folders_.end() && !assets::detail::activeLookupBackend().caseSensitive(folder->first, folder->second);
    }
    struct Wanted { bool asked{}, photo{}, listed{}; };      // whether a file of the command has it, and whether that is a photo that goes
    bool wholeFolder_;
    std::unordered_map<std::string, Wanted> wanted_;         // the sidecars of the command, by what they are called
    std::map<fs::path, fs::path> folders_;
    std::unordered_set<std::string> asked_;                  // the files of the command that have one of them, in any case
    std::unordered_set<fs::path::string_type> going_;        // and as they are written
};
// The sidecars of a folder right after the last file that goes from it, so that one look in between tells what is left there.
void putInOrder(std::vector<MutationTarget>& targets) {
    if (std::none_of(targets.begin(), targets.end(), isSidecar)) return;
    std::unordered_map<fs::path::string_type, std::size_t> last;
    for (std::size_t i = 0; i < targets.size(); ++i) if (!isSidecar(targets[i])) last[targets[i].path.parent_path().native()] = i;
    struct Place { std::size_t after; bool sidecar; std::size_t was; auto operator<=>(const Place&) const = default; };
    std::vector<Place> places;
    places.reserve(targets.size());
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const bool sidecar = isSidecar(targets[i]);
        const auto file = sidecar ? last.find(targets[i].path.parent_path().native()) : last.end();
        places.push_back({file == last.end() ? i : file->second, sidecar, i});
    }
    std::sort(places.begin(), places.end());
    std::vector<MutationTarget> ordered;
    ordered.reserve(targets.size());
    for (const Place& place : places) ordered.push_back(std::move(targets[place.was]));
    targets = std::move(ordered);
}
// Takes the files, and a sidecar only when none of its files is left. Each file of the command must have gone by this command too.
class FilesThenSidecars final : public TrashBackend {
public:
    FilesThenSidecars(TrashBackend& real, const DeletionPlan& plan, bool wholeFolder, std::stop_token cancel)
        : real_(real), wholeFolder_(wholeFolder), cancel_(std::move(cancel)), rule_(plan.targets, wholeFolder) {
        if (rule_.empty()) return;
        for (const auto& target : plan.targets)
            if (target.kind == TargetKind::File && !isSidecar(target) && rule_.asked(target.path, true)) waiting_[target.path.parent_path()].insert(target.path.native());
        for (const auto& rejected : plan.rejected) rule_.asked(rejected.path, false);
    }
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const fs::path folder = target.path.parent_path();
        const auto waiting = waiting_.find(folder);
        if (!isSidecar(target)) {
            DeleteResult result = real_.moveToTrash(target);
            if (result.outcome == DeleteOutcome::Trashed && waiting != waiting_.end()) waiting->second.erase(target.path.native());
            return result;
        }
        if (!wholeFolder_ && !rule_.hasAsked(target.path)) return real_.moveToTrash(target); // the person named the sidecar and none of its files
        auto seen = seen_.find(folder);
        if (seen == seen_.end()) {
            seen = seen_.try_emplace(folder).first;
            seen->second.read = rule_.look(folder, false, seen->second.left, cancel_);
            if (waiting != waiting_.end()) for (const auto& file : waiting->second) seen->second.gone.photo(fs::path(file), true);
        }
        if (cancel_.stop_requested()) return {target.path, DeleteOutcome::Cancelled, {}};
        const auto stays = [&](const char* reason, const QString& text) {
            kept_.emplace(target.path.native(), QString::fromLatin1(reason));
            return DeleteResult{target.path, DeleteOutcome::Cancelled, text.toStdString()};
        };
        Seen& now = seen->second;
        if (now.left.sidecar(target.path)) return stays("needed", QCoreApplication::translate("Delete", "It stays in place, because “%1” is still there and may need it.").arg(nameIn(now.left, target.path)));
        if (!now.read || !rule_.listed(target.path)) return stays("unread", QCoreApplication::translate("Delete", "It stays in place, because its folder couldn't be read again."));
        if (now.gone.sidecar(target.path)) return stays("gone", QCoreApplication::translate("Delete", "It stays in place, because “%1” was gone before it could be moved.").arg(nameIn(now.gone, target.path)));
        return real_.moveToTrash(target);
    }
    // The sidecars that stayed, each with the kind of reason.
    const std::unordered_map<fs::path::string_type, QString>& kept() const { return kept_; }
private:
    struct Seen { assets::detail::LeftInPlace left, gone; bool read{}; }; // what is still in the folder, and what was gone without us
    static QString nameIn(const assets::detail::LeftInPlace& files, const fs::path& sidecar) { return files.neededBy(sidecar).section(QLatin1Char('/'), -1); }
    TrashBackend& real_;
    bool wholeFolder_;
    std::stop_token cancel_;
    SidecarRule rule_;
    std::map<fs::path, std::unordered_set<fs::path::string_type>> waiting_; // files of the command that haven't gone yet, by folder
    std::map<fs::path, Seen> seen_;
    std::unordered_map<fs::path::string_type, QString> kept_;
};
struct KeptSidecar { QString path, neededBy; bool companion{}; }; // `neededBy` is empty when its folder couldn't be read
struct ScopedPlan { DeletionPlan plan; QVariantMap companions; QString unrecorded{}; assets::detail::LeftInPlace left{}; std::vector<KeptSidecar> kept{}; };
// Takes the sidecars that stay out of the plan, and notes for which file each one does.
void keepSidecars(ScopedPlan& result, const assets::Expansion& expansion, const std::vector<RejectedTarget>& refused, bool wholeFolder, const std::stop_token& cancel) {
    SidecarRule rule(result.plan.targets, wholeFolder);
    if (rule.empty()) return;
    std::vector<fs::path> missing;
    for (const auto* list : {&refused, &std::as_const(result.plan.rejected)}) for (const auto& rejected : *list) {
        if (cancel.stop_requested()) return;
        if (rejected.reason == PlanRejection::Missing) missing.push_back(rejected.path);
        else rule.leftOut(rejected.path, result.left);
    }
    std::set<fs::path> unread;
    if (wholeFolder) for (const auto& folder : rule.folders()) if (!rule.look(folder.first, true, result.left, cancel)) unread.insert(folder.first);
    if (cancel.stop_requested()) return;
    std::unordered_set<fs::path::string_type> companions;
    for (const auto& one : expansion.included) if (assets::detail::goesByName(one)) companions.insert(one.member.path.native());
    const auto keep = [&](bool onlyCompanions) {
        std::erase_if(result.plan.targets, [&](const MutationTarget& target) {
            if (!isSidecar(target)) return false;
            const bool companion = companions.contains(target.path.native());
            if (onlyCompanions && !companion) return false;
            const bool needed = result.left.sidecar(target.path);
            if (!needed && (!wholeFolder || (!unread.contains(target.path.parent_path()) && rule.listed(target.path)))) return false;
            if (!needed) result.companions.insert(QStringLiteral("companionsIncomplete"), true);
            result.kept.push_back({displayPath(target.path), needed ? result.left.neededBy(target.path) : QString(), companion});
            return true;
        });
    };
    keep(false);
    // A companion was found beside its photo a moment ago, so in doubt it stays. A sidecar that the person named goes also when its photo
    // has been gone for long.
    if (missing.empty()) return;
    for (const fs::path& path : missing) rule.leftOut(path, result.left);
    keep(true);
}
// The confirmation names each sidecar that stays, and the file that may need it.
void describeKept(QVariantMap& summary, const std::vector<KeptSidecar>& kept) {
    if (kept.empty()) return;
    std::map<QString, const KeptSidecar*> byPath;
    for (const KeptSidecar& one : kept) byPath.emplace(one.path, &one);
    const auto nameOf = [](const QString& path) { return path.section(QLatin1Char('/'), -1); };
    QVariantList companions = summary.value(QStringLiteral("companions")).toList(), rejected = summary.value(QStringLiteral("rejected")).toList();
    for (QVariant& value : companions) {
        QVariantMap row = value.toMap();
        const auto one = byPath.find(row.value(QStringLiteral("path")).toString());
        if (one == byPath.end()) continue;
        row.insert(QStringLiteral("included"), false);
        row.insert(QStringLiteral("exclusion"), one->second->neededBy.isEmpty() ? QStringLiteral("folderUnread") : QStringLiteral("needed"));
        row.insert(QStringLiteral("neededBy"), nameOf(one->second->neededBy));
        value = row;
        byPath.erase(one);
    }
    // The list of companions has an end, and one that stays is named past it too.
    double notListed = summary.value(QStringLiteral("companionsNotListed")).toDouble();
    std::size_t room = assets::kMaxExcludedListed;
    for (const auto& [path, one] : byPath) if (one->companion && room > 0) {
        --room; --notListed;
        companions.append(QVariantMap{{"path", path}, {"name", nameOf(path)}, {"role", "sidecar"}, {"requestedBy", QString()}, {"included", false},
                                      {"exclusion", one->neededBy.isEmpty() ? "folderUnread" : "needed"}, {"neededBy", nameOf(one->neededBy)}});
    }
    summary.insert(QStringLiteral("companionsNotListed"), std::max(0.0, notListed));
    std::set<QString> refused;                               // a sidecar is named with the refused file that it stays for
    for (const QVariant& value : std::as_const(rejected)) refused.insert(value.toMap().value(QStringLiteral("path")).toString());
    for (const KeptSidecar& one : kept) if (!one.companion && !refused.contains(one.neededBy))
        rejected.append(QVariantMap{{"path", one.path}, {"name", nameOf(one.path)}, {"reason", one.neededBy.isEmpty() ? "folderUnread" : "needed"}, {"message", nameOf(one.neededBy)}});
    summary.insert(QStringLiteral("companions"), companions);
    summary.insert(QStringLiteral("rejected"), rejected);
}
// Worker: what the confirmation shows. A requested file that isn't the one that was seen takes its companions with it: they belong to
// the photo that was meant. The rest is then planned anew, because a companion may belong to another requested file as well. A sidecar
// doesn't come back that way, see SidecarRule.
ScopedPlan buildPlan(std::vector<fs::path> requested, const QString& scopeName, const SeenFiles& seen, std::stop_token cancel) {
    const bool ordered = inOrder(scopeName);
    const assets::Scope scope = ordered ? assets::Scope::Asset : assets::detail::scopeFromName(scopeName);
    std::vector<RejectedTarget> refused;
    assets::detail::LeftInPlace left;
    for (;;) {
        ScopedPlan result;
        auto expansion = assets::expand(requested, scope, assets::Operation::Trash, nullptr, cancel);
        if (expansion.cancelled) { result.plan.cancelled = true; return result; }
        if (scopeName == kSidecars) leaveOthers(expansion);
        assets::detail::addCompanionSummary(result.companions, expansion, scope);
        if (ordered) result.companions.insert(QStringLiteral("scope"), scopeName);
        std::vector<fs::path> included;
        if (scope == assets::Scope::FileOnly) included = requested; // exactly the named items, whatever the lookups found
        else for (const auto& item : expansion.included) included.push_back(item.member.path);
        std::vector<SeenFile> expected;
        expected.reserve(included.size());
        for (std::size_t i = 0; i < included.size(); ++i) {
            if (cancel.stop_requested()) { result.plan.cancelled = true; return result; }
            const bool byName = scope != assets::Scope::FileOnly && assets::detail::goesByName(expansion.included[i]);
            expected.push_back(byName ? SeenFile{} : expectedOf(included[i], seen));
        }
        result.plan = planDeletion(included, cancel, 100000, expected);
        if (result.plan.cancelled) return result;
        const auto before = refused.size();
        if (std::any_of(expansion.included.begin(), expansion.included.end(), [](const auto& item) { return item.companion; })) {
            std::map<QString, const RejectedTarget*> others; // by path, those that aren't the ones that were seen
            for (const auto& rejected : result.plan.rejected)
                if (rejected.reason == PlanRejection::AnotherFile || rejected.reason == PlanRejection::ChangedSinceSeen) others.emplace(displayPath(rejected.path), &rejected);
            std::vector<fs::path> rest;
            for (const auto& path : requested) {
                if (cancel.stop_requested()) { result.plan.cancelled = true; return result; }
                const auto other = others.empty() ? others.end() : others.find(displayPath(path.lexically_normal()));
                if (other == others.end()) { rest.push_back(path); continue; }
                if (other->second) refused.push_back(*other->second);
                other->second = nullptr; // named once, however often it was asked for
            }
            requested = std::move(rest);
        }
        if (refused.size() > before) { // the sidecars of what was refused are named with it, also when nothing else of the next plan has them
            for (std::size_t i = before; i < refused.size(); ++i) left.photo(refused[i].path, true);
            for (const MutationTarget& target : result.plan.targets) if (isSidecar(target)) left.sidecar(target.path);
            continue;
        }
        result.left = left;
        keepSidecars(result, expansion, refused, scope == assets::Scope::Asset, cancel);
        if (cancel.stop_requested()) { result.plan = DeletionPlan{}; result.plan.cancelled = true; return result; }
        // One that is a companion of what is left is in this plan's list already.
        std::set<fs::path> named;
        for (const auto& rejected : result.plan.rejected) named.insert(rejected.path);
        std::erase_if(refused, [&](const RejectedTarget& r) { return named.contains(r.path); });
        result.plan.rejected.insert(result.plan.rejected.begin(), refused.begin(), refused.end());
        putInOrder(result.plan.targets);
        return result;
    }
}
struct Execution {
    std::vector<DeleteResult> results;
    QString notRecorded{};                                           // nothing ran, for this Journal::reason
    std::unordered_map<fs::path::string_type, QString> kept{};       // the sidecars that stayed for a file, each with the kind of reason
};
journal::Outcome journalOutcome(DeleteOutcome outcome) {
    switch (outcome) {
    case DeleteOutcome::Trashed: return journal::Outcome::Done;
    case DeleteOutcome::Missing: return journal::Outcome::Missing;
    case DeleteOutcome::Changed: return journal::Outcome::Changed;
    case DeleteOutcome::Denied: return journal::Outcome::Denied;
    case DeleteOutcome::InUse: return journal::Outcome::InUse;
    case DeleteOutcome::TrashUnavailable: return journal::Outcome::TrashUnavailable;
    case DeleteOutcome::Cancelled: return journal::Outcome::Cancelled;
    default: return journal::Outcome::Failed;
    }
}
// A folder stays when a file in it is only online, and that file is named in the words that a photo by itself gets.
std::vector<DeleteResult> moveAll(const DeletionPlan& plan, TrashBackend& backend, std::stop_token cancel, const std::function<void(std::size_t, std::size_t)>& progress) {
    auto results = executeDeletion(plan, backend, cancel, progress);
    const QString mark = QString::fromLatin1(glancelot::detail::kOnlineInside);
    for (DeleteResult& result : results) {
        const QString message = QString::fromStdString(result.message);
        if (result.outcome == DeleteOutcome::Failed && message.startsWith(mark))
            result.message = QCoreApplication::translate("Delete","“%1” in it is only online, and the Recycle Bin takes only files that are on this computer. Download such files first, or delete the folder with the app or website that syncs it").arg(message.mid(mark.size())).toStdString();
    }
    return results;
}
// Trashes the plan, and records it when there is a journal: each batch is durable before its first item is touched.
Execution execute(const DeletionPlan& plan, TrashBackend& trash, std::stop_token cancel, bool mayRunUnrecorded, const QString& origin,
                  const QString& scope, const std::function<void(std::size_t, std::size_t)>& progress) {
    using mutation_journal::Recording;
    FilesThenSidecars backend(trash, plan, scope != assets::detail::scopeName(assets::Scope::FileOnly), cancel);
    journal::OperationHeader header;
    header.origin = origin; header.scope = scope; header.itemCount = quint32(plan.targets.size());
    for (const MutationTarget& target : plan.targets) header.totalPathBytes += mutation_journal::pathBytes(displayPath(target.path));
    Recording recording;
    if (recording.begin(header) == Recording::Begin::Failed && !mayRunUnrecorded) return {{}, recording.why()};
    Execution out;
    if (!recording.on()) {
        out.results = moveAll(plan, backend, cancel, progress);
        out.kept = backend.kept();
        return out;
    }
    const std::size_t total = plan.targets.size();
    out.results.reserve(total);
    while (out.results.size() < total) {
        const std::size_t from = out.results.size(), count = std::min(total - from, journal::kMaxIntentBatch);
        DeletionPlan batch;
        batch.targets.assign(plan.targets.begin() + std::ptrdiff_t(from), plan.targets.begin() + std::ptrdiff_t(from + count));
        std::vector<journal::ItemIntent> intents(count);
        for (std::size_t i = 0; i < count; ++i) intents[i].source = mutation_journal::snapshotOf(batch.targets[i]);
        std::vector<Recording::Item> items;
        const bool stopped = cancel.stop_requested();
        if (stopped || !recording.plan(intents, items)) {
            const std::string why = stopped ? std::string() : mutation_journal::stoppedText().toStdString();
            for (std::size_t i = from; i < total; ++i) out.results.push_back({plan.targets[i].path, DeleteOutcome::Cancelled, why});
            break;
        }
        for (DeleteResult& result : moveAll(batch, backend, cancel, [&](std::size_t done, std::size_t) { if (progress) progress(from + done, total); })) {
            journal::ItemOutcome outcome;
            outcome.outcome = journalOutcome(result.outcome);
            outcome.trashToken = QString::fromStdString(result.trashToken); // undo stays None until restoring by token exists (1.1)
            outcome.message = QString::fromStdString(result.message);
            recording.outcome(items[out.results.size() - from], std::move(outcome));
            out.results.push_back(std::move(result));
        }
    }
    out.kept = backend.kept();
    // A sidecar that stayed for a file doesn't mean that somebody stopped the operation.
    const bool cancelled = std::count_if(out.results.begin(), out.results.end(), [](const DeleteResult& r) { return r.outcome == DeleteOutcome::Cancelled; }) > std::ptrdiff_t(out.kept.size());
    recording.finish(cancelled ? journal::State::Cancelled : journal::State::Completed);
    return out;
}
QString leafName(const fs::path& path) {
    const QString leaf = displayPath(path.filename());
    return leaf.isEmpty() ? displayPath(path) : leaf;
}
}

namespace platform_trash {
std::unique_ptr<TrashBackend> make() {
#ifdef Q_OS_WIN
    return std::make_unique<ShellTrash>();
#else
    return std::make_unique<FreedesktopTrash>();
#endif
}
std::string trashName() {
#ifdef Q_OS_WIN
    return "Recycle Bin";
#else
    return "Trash";
#endif
}
#ifdef Q_OS_WIN
bool isTarget(IShellItem* item, const MutationTarget& target) {
    PWSTR name{};
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) return false;
    const fs::path found(name);
    CoTaskMemFree(name);
    if (glancelot::detail::ambiguousName(found)) return false; // the shell uses this name as it is, and could reach another item
    std::error_code error;
    const auto now = snapshotTarget(found, error);
    return now && now->identity == target.identity && now->kind == target.kind && now->link == target.link;
}
long preDeleteDecision(unsigned long transferFlags) { return (transferFlags & TSF_DELETE_RECYCLE_IF_POSSIBLE) ? S_OK : E_FAIL; }
#endif
}

struct FileOperationService::Private {
    FileOperationService* q;
    std::shared_ptr<TrashBackend> backend;
    // Heap-allocated so a worker wedged in the OS (dead share) can be abandoned at teardown; jobs own their captures.
    QThreadPool* pool = new QThreadPool;
    quint64 nextId{};
    quint64 planningId{}, readyId{}, executingId{};
    std::stop_source planStop, executeStop;
    std::optional<DeletionPlan> ready;
    QVariantMap readySummary;               // what the confirmation shows; `unrecorded` when it says that the journal can't record it
    bool busy{};

    Private(FileOperationService* owner, std::unique_ptr<TrashBackend> trash) : q(owner), backend(std::move(trash)) {
        pool->setMaxThreadCount(2); // one plan and one execution; a wedged plan never blocks an execution
    }
    ~Private() {
        planStop.request_stop(); executeStop.request_stop();
        // An item already handed to the shell completes; nothing new starts. Give it a moment, then abandon.
        if (pool->waitForDone(5000)) delete pool;
    }
    void setBusy(bool value) { if (busy != value) { busy = value; emit q->busyChanged(); } }
    QVariantMap summary(quint64 id, const QString& origin, const DeletionPlan& plan) const {
        QVariantList targets, rejected;
        int files = 0, folders = 0;
        quint64 contentFiles = 0, contentFolders = 0;
        bool complete = true;
        for (const auto& t : plan.targets) {
            const bool folder = t.kind == TargetKind::Folder;
            (folder ? folders : files) += 1;
            contentFiles += t.contentFiles; contentFolders += t.contentFolders;
            complete = complete && t.contentCountComplete;
            targets.append(QVariantMap{{"path", displayPath(t.path)}, {"name", leafName(t.path)}, {"kind", folder ? "folder" : "file"},
                                       {"link", t.link}, {"bytes", double(t.bytes)}, {"contentFiles", double(t.contentFiles)},
                                       {"contentFolders", double(t.contentFolders)}, {"contentCountComplete", t.contentCountComplete}});
        }
        for (const auto& r : plan.rejected)
            rejected.append(QVariantMap{{"path", displayPath(r.path)}, {"name", leafName(r.path)}, {"reason", reasonName(r)},
                                        {"message", QString::fromStdString(r.message)}});
        return {{"id", id}, {"origin", origin}, {"targets", targets}, {"rejected", rejected}, {"fileCount", files},
                {"folderCount", folders}, {"contentFiles", double(contentFiles)}, {"contentFolders", double(contentFolders)},
                {"contentCountComplete", complete}, {"trashName", QString::fromStdString(platform_trash::trashName())}};
    }
};

FileOperationService::FileOperationService(QObject* parent) : FileOperationService(platform_trash::make(), parent) {}
FileOperationService::FileOperationService(std::unique_ptr<TrashBackend> backend, QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this, backend ? std::move(backend) : platform_trash::make())) {}
FileOperationService::~FileOperationService() = default;
bool FileOperationService::busy() const { return d->busy; }

quint64 FileOperationService::plan(const QStringList& paths, const QString& origin) {
    return planScoped(paths, origin, QStringLiteral("file"));
}

quint64 FileOperationService::planScoped(const QStringList& paths, const QString& origin, const QString& scope, const QVariant& seen) {
    if (d->busy) return 0;
    // A newer request supersedes whatever was being planned or waiting for confirmation.
    d->planStop.request_stop(); d->planStop = std::stop_source{};
    d->ready.reset(); d->readyId = 0;
    const quint64 id = ++d->nextId;
    d->planningId = id;
    if (paths.isEmpty()) {
        d->planningId = 0;
        QTimer::singleShot(0, this, [this, id] { emit planFailed(id, QStringLiteral("Nothing is selected.")); });
        return id;
    }
    std::vector<fs::path> requested;
    requested.reserve(std::size_t(paths.size()));
    for (const auto& path : paths) requested.push_back(nativePath(path));
    auto* watcher = new QFutureWatcher<ScopedPlan>(this);
    connect(watcher, &QFutureWatcher<ScopedPlan>::finished, this, [this, watcher, id, origin] {
        auto scoped = watcher->result(); watcher->deleteLater();
        if (id != d->planningId) return; // superseded or cancelled
        d->planningId = 0;
        if (scoped.plan.cancelled) { emit planFailed(id, QStringLiteral("Checking the items was stopped.")); return; }
        d->ready = std::move(scoped.plan); d->readyId = id;
        QVariantMap summary = d->summary(id, origin, *d->ready);
        summary.insert(scoped.companions);
        scoped.left.describe(summary);
        describeKept(summary, scoped.kept);
        mutation_journal::markUnrecorded(summary, scoped.unrecorded);
        d->readySummary = summary;
        emit planReady(id, summary);
    });
    watcher->setFuture(QtConcurrent::run(d->pool, [requested = std::move(requested), scope, expected = SeenFiles::from(seen), cancel = d->planStop.get_token(), id] {
        glancelot::perf::ScopedSpan timing(glancelot::perf::Stage::Mutation,id);
        ScopedPlan result = buildPlan(requested, scope, expected, cancel);
        timing.setBytes(result.plan.targets.size());
        if (result.plan.cancelled) timing.setFlags(glancelot::perf::Cancelled);
        else result.unrecorded = mutation_journal::cannotRecord();
        return result;
    }));
    return id;
}

bool FileOperationService::confirm(quint64 id) {
    if (d->busy || id == 0 || id != d->readyId || !d->ready || d->ready->targets.empty()) return false;
    auto plan = std::make_shared<const DeletionPlan>(std::move(*d->ready));
    const QVariantMap summary = std::exchange(d->readySummary, {});
    d->ready.reset(); d->readyId = 0; // one confirmation per plan
    d->executingId = id;
    d->executeStop = std::stop_source{};
    d->setBusy(true);
    const int total = int(plan->targets.size());
    auto* watcher = new QFutureWatcher<Execution>(this);
    connect(watcher, &QFutureWatcher<Execution>::progressValueChanged, this, [this, id, total](int done) {
        if (id == d->executingId) emit progress(id, done, total);
    });
    connect(watcher, &QFutureWatcher<Execution>::finished, this, [this, watcher, id, plan, summary] {
        auto [results, notRecorded, kept] = watcher->result(); watcher->deleteLater();
        const bool newer = d->planningId || d->readyId;
        if (!notRecorded.isEmpty() && newer) { // something newer was asked for meanwhile, so this one is over
            const std::string why = mutation_journal::unrecordedText(notRecorded).toStdString();
            for (const auto& target : plan->targets) results.push_back({target.path, DeleteOutcome::Cancelled, why});
        } else if (!notRecorded.isEmpty()) {
            // Nothing was touched. Back to the confirmation once, which now says that this can't be recorded.
            d->executingId = 0;
            d->setBusy(false);
            d->ready = *plan; d->readyId = ++d->nextId;
            d->readySummary = summary;
            d->readySummary.insert(QStringLiteral("id"), d->readyId);
            d->readySummary.insert(QStringLiteral("replaces"), id);
            mutation_journal::markUnrecorded(d->readySummary, notRecorded);
            const QVariantMap again = d->readySummary; // a receiver may discard the plan while the next one still reads this
            emit planReady(d->readyId, again);
            return;
        }
        QVariantList list; QStringList removed;
        for (const auto& r : results) {
            const QString path = displayPath(r.path);
            QVariantMap row{{"path", path}, {"name", leafName(r.path)}, {"outcome", outcomeName(r.outcome)}, {"message", QString::fromStdString(r.message)}};
            if (const auto reason = kept.find(r.path.native()); reason != kept.end()) row.insert("kept", reason->second); // no failure: a file needs it
            list.append(row);
            if (r.outcome == DeleteOutcome::Trashed) removed << path;
        }
        d->executingId = 0;
        d->setBusy(false);
        emit finished(id, list);
        if (!removed.isEmpty()) emit pathsRemoved(removed);
    });
    watcher->setFuture(QtConcurrent::run(d->pool, [backend = d->backend, plan, cancel = d->executeStop.get_token(), id, mayRunUnrecorded = summary.value(QStringLiteral("unrecorded")).toBool(),
                                                   origin = summary.value(QStringLiteral("origin")).toString(), scope = summary.value(QStringLiteral("scope")).toString()](QPromise<Execution>& promise) {
        glancelot::perf::ScopedSpan timing(glancelot::perf::Stage::Mutation,id);
        promise.setProgressRange(0, int(plan->targets.size()));
        auto execution = execute(*plan, *backend, cancel, mayRunUnrecorded, origin, scope, [&promise](std::size_t done, std::size_t) { promise.setProgressValue(int(done)); });
        const auto& results = execution.results;
        timing.setBytes(results.size());
        std::uint8_t flags{};
        for (const auto& result : results) {
            if (result.outcome == DeleteOutcome::Cancelled) flags |= glancelot::perf::Cancelled;
            else if (result.outcome != DeleteOutcome::Trashed) flags |= glancelot::perf::Failed;
        }
        timing.setFlags(flags);
        promise.addResult(std::move(execution));
    }));
    return true;
}

void FileOperationService::cancel(quint64 id) {
    if (id == 0) return;
    if (id == d->planningId) { d->planStop.request_stop(); d->planningId = 0; }
    if (id == d->readyId) { d->ready.reset(); d->readyId = 0; }
    if (id == d->executingId) d->executeStop.request_stop();
}
