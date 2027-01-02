#include "glancelot/platform_integration.hpp"
#include "name_guard.hpp"
#include "own_parts.hpp"
#include "system_programs.hpp"
#include "terminal_launch.hpp"
#include <QFileInfo>
#include <QDir>
#include <QProcess>
#include <QPromise>
#include <QUrl>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#endif

namespace glancelot {

namespace {

#ifdef Q_OS_WIN
struct Apartment {
    const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    Apartment() = default;
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
    Apartment(const Apartment&) = delete;
    Apartment& operator=(const Apartment&) = delete;
};
struct FreeIdList {
    using pointer = PIDLIST_ABSOLUTE;
    void operator()(PIDLIST_ABSOLUTE list) const { ILFree(list); }
};
using IdList = std::unique_ptr<ITEMIDLIST_ABSOLUTE, FreeIdList>;

// Whether the shell means the item at `item`. A folder on the way can stand for something else, and then it means another one.
bool isItem(PCIDLIST_ABSOLUTE list, const std::filesystem::path& item) {
    PWSTR text = nullptr;
    if (FAILED(SHGetNameFromIDList(list, SIGDN_FILESYSPATH, &text)) || !text) return false;
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owner(text, &CoTaskMemFree);
    if (item.native() == text) return true;
    std::error_code error; // another spelling of the same one, such as a short name; the drive knows whether case counts
    return std::filesystem::equivalent(detail::systemPath(std::filesystem::path(text)), detail::systemPath(item), error) && !error;
}

// A folder can carry the class of something else, in its name or in its desktop.ini, and Explorer then shows that instead.
bool hasClass(const std::filesystem::path& folder, DWORD attributes) {
    const std::wstring name = folder.filename().native();
    if (const auto dot = name.rfind(L".{"); dot != std::wstring::npos) {
        CLSID id{};
        if (const auto text = name.substr(dot + 1, 38); text.size() == 38 && SUCCEEDED(CLSIDFromString(text.c_str(), &id))) return true;
    }
    if (!(attributes & (FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_READONLY))) return false; // Windows doesn't read the file then
    const std::filesystem::path settings = detail::systemPath(folder / L"desktop.ini");
    for (const wchar_t* key : {L"CLSID", L"CLSID2", L"UICLSID"}) {
        wchar_t value[64]{};
        if (GetPrivateProfileStringW(L".ShellClassInfo", key, L"", value, DWORD(std::size(value)), settings.c_str())) return true;
    }
    return false;
}

// Opens only the item that was asked for. The shell gets the item itself (its ID list) and never a text that it or a program would
// have to take apart.
bool reveal(const QString& path) {
    std::filesystem::path item(QDir::toNativeSeparators(path).toStdWString());
    if (!item.has_filename()) item = item.parent_path(); // without a separator at the end; a drive stays as it is
    // The shell also takes names that aren't paths, such as "shell:...". It refuses the \\?\ form.
    const bool share = item.native().starts_with(L"\\\\") && !detail::isVerbatim(item.native());
    if (!detail::isDrive(item.native()) && !share) return false;
    const DWORD attributes = GetFileAttributesW(detail::systemPath(item).c_str()); // not QFileInfo, which follows .lnk files
    if (attributes == INVALID_FILE_ATTRIBUTES) return false;

    const own_parts::OpeningAProgram opening;
    const Apartment apartment;
    constexpr SFGAOF asked = SFGAO_FOLDER | SFGAO_FILESYSTEM | SFGAO_STREAM | SFGAO_LINK, plain = SFGAO_FOLDER | SFGAO_FILESYSTEM;
    PIDLIST_ABSOLUTE parsed = nullptr;
    SFGAOF kind = 0;
    if (FAILED(SHParseDisplayName(item.c_str(), nullptr, &parsed, asked, &kind)) || !parsed) return false;
    const IdList list(parsed);
    if (!isItem(list.get(), item)) return false;

    // A plain folder both on the disk and for the shell: no link, no archive, and nothing that stands for something else.
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) && (kind & asked) == plain && !hasClass(item, attributes)) {
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        // With the class, the verb is always the one for folders, whatever the item has become meanwhile. NOASYNC: this thread ends soon.
        info.fMask = SEE_MASK_IDLIST | SEE_MASK_CLASSNAME | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.lpVerb = L"open";
        info.lpClass = L"Folder";
        info.lpIDList = list.get();
        info.nShow = SW_SHOWNORMAL;
        return ShellExecuteExW(&info) != FALSE;
    }
    const IdList parent(ILCloneFull(list.get()));
    if (!parent || !ILRemoveLastID(parent.get())) return false;
    PCUITEMID_CHILD child = ILFindLastID(list.get()); // a place in `list`, not a copy
    return SUCCEEDED(SHOpenFolderAndSelectItems(parent.get(), 1, &child, 0));
}
#else
bool reveal(const QString& path) {
    const QFileInfo item(path);
    if (!item.exists()) return false;
    // The path is absolute and clean. With "//" at the start, a URL would take the first name for a computer.
    const QString folder = item.isDir() ? path : item.absolutePath();
    const QString opener = detail::findInstalledProgram(QStringLiteral("xdg-open"));
    const own_parts::OpeningAProgram opening;
    return !opener.isEmpty() && QProcess::startDetached(opener, {QUrl::fromLocalFile(folder).toString(QUrl::FullyEncoded)});
}
#endif

// One request runs and one waits. Each has a thread that ends with it, so no idle thread keeps a COM apartment. Nobody waits for
// these threads and the queue is never destroyed, so the program can end while a drive doesn't answer.
class RevealQueue {
public:
    static RevealQueue& instance() {
        static auto* const queue = new RevealQueue;
        return *queue;
    }
    QFuture<bool> add(const QString& path) {
        QPromise<bool> answer;
        answer.start();
        QFuture<bool> future = answer.future();
        std::optional<Request> replaced(Request{path, std::move(answer)});
        bool start = false;
        {
            const std::lock_guard guard(lock_);
            std::swap(waiting_, replaced);
            start = !std::exchange(standby_, true);
        }
        replaced.reset(); // cancels its future, and that runs other code: not under the lock
        if (start) {
            try {
                std::thread([this] { serve(); }).detach();
            } catch (const std::system_error&) { // the system has no more threads
                std::unique_lock guard(lock_);
                standby_ = false;
                auto request = std::exchange(waiting_, std::nullopt);
                guard.unlock();
                if (request) finish(*request, false);
            }
        }
        return future;
    }
    void set(PlatformIntegration::Revealer revealer, std::chrono::milliseconds patience) {
        const std::lock_guard guard(lock_);
        revealer_ = revealer ? std::move(revealer) : PlatformIntegration::Revealer(reveal);
        patience_ = patience;
    }

private:
    struct Request {
        QString path;
        QPromise<bool> answer;
    };
    static constexpr int kMostHanging = 3; // threads left behind; with as many, a request is answered with "no"

    static void finish(Request& request, bool opened) {
        request.answer.addResult(opened);
        request.answer.finish();
    }
    void serve() {
        std::unique_lock guard(lock_);
        while (running_ && changed_.wait_until(guard, since_ + patience_) != std::cv_status::timeout) {}
        standby_ = false;
        auto request = std::exchange(waiting_, std::nullopt);
        if (!request) return;
        if (running_ && hanging_ >= kMostHanging) {
            guard.unlock();
            finish(*request, false);
            return;
        }
        if (running_) ++hanging_; // its thread will find another request in `running_`, and count itself out
        const auto id = running_ = ++last_;
        since_ = std::chrono::steady_clock::now();
        const auto revealer = revealer_;
        guard.unlock();
        finish(*request, revealer(request->path)); // before the next one starts, so the answers come in order
        guard.lock();
        if (running_ == id) running_ = 0;
        else --hanging_;
        guard.unlock();
        changed_.notify_all();
    }

    std::mutex lock_;
    std::condition_variable changed_;
    std::optional<Request> waiting_;
    bool standby_ = false;       // a thread is there for `waiting_`
    std::uint64_t running_ = 0;  // the request at work, or 0
    std::uint64_t last_ = 0;
    int hanging_ = 0;
    std::chrono::steady_clock::time_point since_; // when `running_` began
    std::chrono::milliseconds patience_ = PlatformIntegration::kPatience;
    PlatformIntegration::Revealer revealer_ = reveal;
};

bool refused(const QString& path) { return path.isEmpty() || name_guard::ambiguous({path}); } // the shell would show the neighbour

} // namespace

QFuture<bool> PlatformIntegration::revealInFileManager(const QString& path) {
    if (refused(path)) return QtFuture::makeReadyValueFuture(false);
    return RevealQueue::instance().add(QFileInfo(path).absoluteFilePath()); // now, while the current folder is the caller's
}

bool PlatformIntegration::revealInFileManagerAndWait(const QString& path) {
    return !refused(path) && reveal(QFileInfo(path).absoluteFilePath());
}

void PlatformIntegration::setRevealer(Revealer revealer, std::chrono::milliseconds patience) {
    RevealQueue::instance().set(std::move(revealer), patience);
}

bool PlatformIntegration::openTerminal(const QString& directoryPath) {
    if (directoryPath.isEmpty() || name_guard::ambiguous({directoryPath})) return false;
    const QFileInfo fi(directoryPath);
    if (!fi.exists()) return false;
    const QString targetDir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    if (!QDir(targetDir).exists()) return false;

#ifdef Q_OS_WIN
    const auto launches = detail::windowsTerminalLaunches(QDir::toNativeSeparators(targetDir),
                                                          detail::findInstalledProgram(QStringLiteral("wt.exe")),
                                                          detail::powershellProgram());
#else
    QStringList found;
    for (const QString& candidate : {"x-terminal-emulator", "gnome-terminal", "konsole", "xfce4-terminal", "xterm"}) {
        const QString exec = detail::findInstalledProgram(candidate);
        if (!exec.isEmpty()) found.append(exec);
    }
    const auto launches = detail::unixTerminalLaunches(targetDir, detail::findInstalledProgram(qEnvironmentVariable("TERMINAL")), found);
#endif
    const own_parts::OpeningAProgram opening;
#ifdef Q_OS_WIN
    const own_parts::StartingDirectly directly;
#endif
    for (const auto& launch : launches) {
        if (QProcess::startDetached(launch.program, launch.arguments, launch.workingDirectory)) return true;
    }
    return false;
}

} // namespace glancelot
