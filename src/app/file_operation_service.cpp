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
// The photos in these folders that don't go keep the sidecars that they share with one that does. In a folder that can't be read, all stay.
void keepForOthers(assets::Expansion& expansion, assets::detail::LeftInPlace& left, const std::stop_token& cancel) {
    std::set<fs::path> folders, unread;
    std::unordered_set<fs::path::string_type> going;
    for (const auto& one : expansion.included) {
        going.insert(one.member.path.native());
        if (assets::detail::goesByName(one)) folders.insert(one.member.path.parent_path());
    }
    for (const fs::path& folder : folders) {
        const bool read = assets::detail::activeLookupBackend().readDirectory(folder, [&](const assets::ListingInput& entry) {
            if (isPhoto(entry.path) && !going.contains(entry.path.native())) left.photo(entry.path, true);
            return !cancel.stop_requested();
        });
        if (!read) unread.insert(folder);
    }
    if (unread.empty()) return;
    expansion.companionsIncomplete = true;
    std::erase_if(expansion.included, [&unread](const assets::Planned& one) { return assets::detail::goesByName(one) && unread.contains(one.member.path.parent_path()); });
}
// Each sidecar right after the last of its photos. Stopped in between, at most one sidecar is left without its photo.
void putInOrder(std::vector<MutationTarget>& targets) {
    std::unordered_map<std::string, std::size_t> last;
    for (std::size_t i = 0; i < targets.size(); ++i) if (isPhoto(targets[i].path)) for (std::string& key : assets::detail::sidecarKeysOf(targets[i].path)) last[std::move(key)] = i;
    std::vector<std::pair<std::size_t, std::size_t>> places; // after which one, and where it was
    places.reserve(targets.size());
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto photo = assets::detail::namedAsSidecar(targets[i].path) ? last.find(assets::detail::sidecarKeyOf(targets[i].path)) : last.end();
        places.emplace_back(photo == last.end() ? i : photo->second, i);
    }
    std::sort(places.begin(), places.end());                 // the photo was in front of its companions
    std::vector<MutationTarget> ordered;
    ordered.reserve(targets.size());
    for (const auto& place : places) ordered.push_back(std::move(targets[place.second]));
    targets = std::move(ordered);
}
// Takes a sidecar only when none of its photos is left in place, whatever the reason.
class AfterItsPhotos final : public TrashBackend {
public:
    AfterItsPhotos(TrashBackend& real, const std::vector<MutationTarget>& targets) : real_(real) {
        for (const auto& target : targets) if (isPhoto(target.path)) for (std::string& key : assets::detail::sidecarKeysOf(target.path)) ++there_[std::move(key)];
    }
    DeleteResult moveToTrash(const MutationTarget& target) override {
        if (assets::detail::namedAsSidecar(target.path)) {
            const auto photos = there_.find(assets::detail::sidecarKeyOf(target.path));
            if (photos != there_.end() && photos->second > 0) {
                ++heldBack_;
                return {target.path, DeleteOutcome::Cancelled, QCoreApplication::translate("Delete", "It stays in place, because its photo does.").toStdString()};
            }
            return real_.moveToTrash(target);
        }
        DeleteResult result = real_.moveToTrash(target);
        if (result.outcome == DeleteOutcome::Trashed && isPhoto(target.path)) for (const std::string& key : assets::detail::sidecarKeysOf(target.path)) --there_[key];
        return result;
    }
    std::ptrdiff_t heldBack() const { return heldBack_; }
private:
    TrashBackend& real_;
    std::ptrdiff_t heldBack_{};
    std::unordered_map<std::string, int> there_;             // how many photos of the plan are still there, by what their sidecars are called
};
struct ScopedPlan { DeletionPlan plan; QVariantMap companions; QString unrecorded{}; assets::detail::LeftInPlace left{}; };
// Worker: what the confirmation shows. A requested file that isn't the one that was seen takes its companions with it: they belong to
// the photo that was meant. The rest is then planned anew, because a companion may belong to another requested file as well. A sidecar
// doesn't come back that way: it stays when any photo that it may belong to stays, also if it was asked for itself.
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
        if (ordered) keepForOthers(expansion, left, cancel);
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
        for (std::size_t i = before; i < refused.size(); ++i) left.photo(refused[i].path, ordered);
        if (refused.size() == before) { // the last pass: also the companions that stay, and what can't be moved for another reason
            for (const auto& rejected : result.plan.rejected)
                if (rejected.reason != PlanRejection::Missing && rejected.reason != PlanRejection::Duplicate) left.photo(rejected.path, ordered);
        }
        std::erase_if(result.plan.targets, [&](const MutationTarget& target) {
            return !cancel.stop_requested() && target.kind == TargetKind::File && assets::detail::namedAsSidecar(target.path) && left.sidecar(target.path);
        });
        if (cancel.stop_requested()) { result.plan = DeletionPlan{}; result.plan.cancelled = true; return result; }
        if (refused.size() > before) continue;
        // One that is a companion of what is left is in this plan's list already.
        std::set<fs::path> named;
        for (const auto& rejected : result.plan.rejected) named.insert(rejected.path);
        std::erase_if(refused, [&](const RejectedTarget& r) { return named.contains(r.path); });
        result.plan.rejected.insert(result.plan.rejected.begin(), refused.begin(), refused.end());
        if (ordered) putInOrder(result.plan.targets);
        result.left = std::move(left);
        return result;
    }
}
struct Execution { std::vector<DeleteResult> results; QString notRecorded{}; }; // notRecorded: nothing ran, for this Journal::reason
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
// Trashes the plan, and records it when there is a journal: each batch is durable before its first item is touched.
Execution execute(const DeletionPlan& plan, TrashBackend& trash, std::stop_token cancel, bool mayRunUnrecorded, const QString& origin,
                  const QString& scope, const std::function<void(std::size_t, std::size_t)>& progress) {
    using mutation_journal::Recording;
    std::optional<AfterItsPhotos> ordered;
    if (inOrder(scope)) ordered.emplace(trash, plan.targets);
    TrashBackend& backend = ordered ? static_cast<TrashBackend&>(*ordered) : trash;
    journal::OperationHeader header;
    header.origin = origin; header.scope = scope; header.itemCount = quint32(plan.targets.size());
    for (const MutationTarget& target : plan.targets) header.totalPathBytes += mutation_journal::pathBytes(displayPath(target.path));
    Recording recording;
    if (recording.begin(header) == Recording::Begin::Failed && !mayRunUnrecorded) return {{}, recording.why()};
    if (!recording.on()) return {executeDeletion(plan, backend, cancel, progress), {}};
    Execution out;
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
        for (DeleteResult& result : executeDeletion(batch, backend, cancel, [&](std::size_t done, std::size_t) { if (progress) progress(from + done, total); })) {
            journal::ItemOutcome outcome;
            outcome.outcome = journalOutcome(result.outcome);
            outcome.trashToken = QString::fromStdString(result.trashToken); // undo stays None until restoring by token exists (1.1)
            outcome.message = QString::fromStdString(result.message);
            recording.outcome(items[out.results.size() - from], std::move(outcome));
            out.results.push_back(std::move(result));
        }
    }
    // A sidecar that stayed with its photo doesn't mean that somebody stopped the operation.
    const bool cancelled = std::count_if(out.results.begin(), out.results.end(), [](const DeleteResult& r) { return r.outcome == DeleteOutcome::Cancelled; }) > (ordered ? ordered->heldBack() : 0);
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
        auto [results, notRecorded] = watcher->result(); watcher->deleteLater();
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
            list.append(QVariantMap{{"path", path}, {"name", leafName(r.path)}, {"outcome", outcomeName(r.outcome)}, {"message", QString::fromStdString(r.message)}});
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
