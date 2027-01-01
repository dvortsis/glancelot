// CLOUD-FILES: a small sync program for cloud_files_tests, Windows only. It makes a folder of the test's own a sync root, puts one
// placeholder in it for each file of a content folder and of the folder "Album" in that, and hands the content over when somebody
// reads a placeholder. Facts of the Cloud Files API: cfapi.h and learn.microsoft.com/windows/win32/cfapi.
//   cloud_files_provider <root> <content>   "ready" or the reason, then a line for each request: "fetch <name>", "cancel <name>"
//   cloud_files_provider --clean <home>     unregisters and deletes what an earlier run has left in the marked folder <home>
// On its input: "mode give" (the start), "mode hold", "mode offline", "ping". Each is answered with "done". The end of the input
// ends it, so it never outlives the test; the folder is unregistered then.
#undef NTDDI_VERSION
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#define NTDDI_VERSION 0x0A000006 // Windows 10 1809
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <cfapi.h>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

namespace {
namespace fs = std::filesystem;
enum class Mode { Give, Hold, Offline };
std::mutex lock;
std::condition_variable changed;
Mode mode = Mode::Give;
bool ending = false;
fs::path content;

void say(const std::string& text) {
    static std::mutex out;
    const std::lock_guard guard(out);
    std::fputs((text + "\n").c_str(), stdout); std::fflush(stdout);
}
std::string plain(const std::wstring& name) { std::string text; for (const wchar_t c : name) text += c < 128 ? char(c) : '?'; return text; }
std::wstring nameOf(const CF_CALLBACK_INFO* info) { return std::wstring(static_cast<const wchar_t*>(info->FileIdentity), info->FileIdentityLength / sizeof(wchar_t)); }

void CALLBACK fetchData(const CF_CALLBACK_INFO* info, const CF_CALLBACK_PARAMETERS* asked) {
    const auto name = nameOf(info);
    say("fetch " + plain(name));
    Mode now;
    {
        std::unique_lock guard(lock);
        changed.wait(guard, [] { return mode != Mode::Hold || ending; });
        now = ending ? Mode::Offline : mode;
    }
    std::ifstream file(content / name, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {});
    CF_OPERATION_INFO operation{};
    operation.StructSize = sizeof(operation); operation.Type = CF_OPERATION_TYPE_TRANSFER_DATA;
    operation.ConnectionKey = info->ConnectionKey; operation.TransferKey = info->TransferKey; operation.RequestKey = info->RequestKey;
    CF_OPERATION_PARAMETERS parameters{};
    parameters.ParamSize = ULONG(offsetof(CF_OPERATION_PARAMETERS, TransferData) + sizeof(parameters.TransferData));
    const auto& wanted = asked->FetchData;
    parameters.TransferData.Offset = wanted.RequiredFileOffset;
    if (now == Mode::Give && wanted.RequiredFileOffset.QuadPart + wanted.RequiredLength.QuadPart <= LONGLONG(bytes.size())) {
        parameters.TransferData.CompletionStatus = STATUS_SUCCESS;
        parameters.TransferData.Buffer = bytes.data() + wanted.RequiredFileOffset.QuadPart;
        parameters.TransferData.Length = wanted.RequiredLength;
    } else {
        parameters.TransferData.CompletionStatus = STATUS_CLOUD_FILE_NETWORK_UNAVAILABLE;
        parameters.TransferData.Length = wanted.RequiredLength;
    }
    const HRESULT result = CfExecute(&operation, &parameters);
    if (FAILED(result)) { char text[40]; std::snprintf(text, sizeof(text), "execute 0x%08lx", static_cast<unsigned long>(result)); say(text); }
}
void CALLBACK cancelFetch(const CF_CALLBACK_INFO* info, const CF_CALLBACK_PARAMETERS*) { say("cancel " + plain(nameOf(info))); }

int failed(const char* what, HRESULT result) {
    char text[80]; std::snprintf(text, sizeof(text), "%s: 0x%08lx", what, static_cast<unsigned long>(result));
    say(text); return 3;
}
// Only a folder that a test has made: it has the test's own file in it, and the name that the test gives it.
bool isTestHome(const fs::path& home) {
    std::error_code error;
    return home.is_absolute() && home.filename() == L"glancelot-cloud-files-test" && fs::is_regular_file(home / L"glancelot-test-folder", error);
}
// One file or folder of the content, by its path in there, which is also its identity.
HRESULT place(const fs::path& root, const fs::path& item) {
    WIN32_FILE_ATTRIBUTE_DATA facts{};
    if (!GetFileAttributesExW((content / item).c_str(), GetFileExInfoStandard, &facts)) return HRESULT_FROM_WIN32(GetLastError());
    const bool folder = (facts.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const std::wstring name = item.filename().native();
    const std::wstring& identity = item.native();
    CF_PLACEHOLDER_CREATE_INFO made{};
    made.RelativeFileName = name.c_str();
    if (!folder) { made.FsMetadata.FileSize.LowPart = facts.nFileSizeLow; made.FsMetadata.FileSize.HighPart = LONG(facts.nFileSizeHigh); }
    auto& basic = made.FsMetadata.BasicInfo;
    basic.FileAttributes = folder ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    basic.LastWriteTime.LowPart = facts.ftLastWriteTime.dwLowDateTime; basic.LastWriteTime.HighPart = LONG(facts.ftLastWriteTime.dwHighDateTime);
    basic.CreationTime = basic.LastAccessTime = basic.ChangeTime = basic.LastWriteTime;
    made.FileIdentity = identity.c_str(); made.FileIdentityLength = DWORD(identity.size() * sizeof(wchar_t));
    made.Flags = folder ? CF_PLACEHOLDER_CREATE_FLAG_MARK_IN_SYNC | CF_PLACEHOLDER_CREATE_FLAG_DISABLE_ON_DEMAND_POPULATION : CF_PLACEHOLDER_CREATE_FLAG_MARK_IN_SYNC;
    DWORD done = 0;
    const HRESULT result = CfCreatePlaceholders((root / item).parent_path().c_str(), &made, 1, CF_CREATE_FLAG_NONE, &done);
    return FAILED(result) ? result : made.Result;
}
int clean(const fs::path& home) {
    std::error_code error;
    if (!fs::exists(home, error)) return 0;
    if (!isTestHome(home)) return 2;
    std::vector<fs::path> runs;
    for (const auto& entry : fs::directory_iterator(home, error)) if (entry.is_directory(error) && entry.path().parent_path() == home) runs.push_back(entry.path());
    for (const auto& run : runs) {
        const auto root = run / L"Photos";
        CfUnregisterSyncRoot(root.c_str()); // fails if it isn't one any more
        for (const auto& folder : {root / L"Album", root}) {
            std::vector<fs::path> files;
            for (const auto& entry : fs::directory_iterator(folder, error)) if (entry.path().parent_path() == folder) files.push_back(entry.path());
            for (const auto& file : files) DeleteFileW(file.c_str());
            if (folder != root) RemoveDirectoryW(folder.c_str());
        }
        RemoveDirectoryW(root.c_str()); RemoveDirectoryW(run.c_str());
    }
    return 0;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    if (std::wstring(argv[1]) == L"--clean") return clean(argv[2]);
    const fs::path root = argv[1];
    content = argv[2];
    if (!isTestHome(root.parent_path().parent_path())) { say("not a folder of the test"); return 2; }

    CF_SYNC_REGISTRATION registration{};
    registration.StructSize = sizeof(registration);
    registration.ProviderName = L"Glancelot tests"; registration.ProviderVersion = L"1";
    registration.ProviderId = {0x6f1d6c0e, 0x2b0a, 0x4f0e, {0x9a, 0x51, 0x3d, 0x52, 0x7e, 0x11, 0xc7, 0x42}};
    CF_SYNC_POLICIES policies{};
    policies.StructSize = sizeof(policies);
    policies.Hydration.Primary = CF_HYDRATION_POLICY_FULL;
    policies.Population.Primary = CF_POPULATION_POLICY_ALWAYS_FULL;
    policies.InSync = CF_INSYNC_POLICY_TRACK_ALL;
    HRESULT result = CfRegisterSyncRoot(root.c_str(), &registration, &policies, CF_REGISTER_FLAG_DISABLE_ON_DEMAND_POPULATION_ON_ROOT);
    if (FAILED(result)) return failed("CfRegisterSyncRoot", result);
    struct Unregister { const fs::path& root; ~Unregister() { CfUnregisterSyncRoot(root.c_str()); } } unregister{root};
    const CF_CALLBACK_REGISTRATION callbacks[] = {{CF_CALLBACK_TYPE_FETCH_DATA, fetchData}, {CF_CALLBACK_TYPE_CANCEL_FETCH_DATA, cancelFetch}, CF_CALLBACK_REGISTRATION_END};
    CF_CONNECTION_KEY connection{};
    result = CfConnectSyncRoot(root.c_str(), callbacks, nullptr, CF_CONNECT_FLAG_NONE, &connection);
    if (FAILED(result)) return failed("CfConnectSyncRoot", result);

    std::error_code error;
    for (const auto& entry : fs::directory_iterator(content, error)) {
        if (!entry.is_directory(error)) result = place(root, entry.path().filename());
        if (FAILED(result)) { CfDisconnectSyncRoot(connection); return failed("CfCreatePlaceholders", result); }
    }
    // Only one test needs the folder, so the others go on without it.
    const fs::path album = L"Album";
    if (fs::is_directory(content / album, error)) result = place(root, album);
    for (const auto& entry : fs::directory_iterator(content / album, error)) if (SUCCEEDED(result)) result = place(root, album / entry.path().filename());
    say("ready");
    if (FAILED(result)) failed("Album", result);

    for (std::string line; std::getline(std::cin, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        {
            const std::lock_guard guard(lock);
            if (line == "mode give") mode = Mode::Give; else if (line == "mode hold") mode = Mode::Hold; else if (line == "mode offline") mode = Mode::Offline;
        }
        changed.notify_all();
        say("done");
    }
    { const std::lock_guard guard(lock); ending = true; }
    changed.notify_all();
    CfDisconnectSyncRoot(connection);
    return 0;
}
