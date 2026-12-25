#pragma once
// LONG-PATHS: disposable files at paths that Qt and most tools can't make or remove. Everything here gives Windows the
// \\?\ form itself, so the tests don't lean on the helper they check.
#include <QByteArray>
#include <QDir>
#include <QString>
#include <QTemporaryDir>
#include <optional>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>

namespace pathtest {
inline std::wstring raw(const QString& path) { return (QStringLiteral("\\\\?\\") + QDir::toNativeSeparators(path)).toStdWString(); }
inline bool makeFolder(const QString& path) { return CreateDirectoryW(raw(path).c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS; }
inline bool exists(const QString& path) { return GetFileAttributesW(raw(path).c_str()) != INVALID_FILE_ATTRIBUTES; }
inline bool write(const QString& path, const QByteArray& data) {
    const HANDLE file = CreateFileW(raw(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, data.constData(), DWORD(data.size()), &written, nullptr) && written == DWORD(data.size());
    CloseHandle(file);
    return ok;
}
// Nothing when there is no such file.
inline std::optional<QByteArray> read(const QString& path) {
    const HANDLE file = CreateFileW(raw(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;
    QByteArray data(GetFileSize(file, nullptr), Qt::Uninitialized);
    DWORD got = 0;
    const bool ok = ReadFile(file, data.data(), DWORD(data.size()), &got, nullptr) && got == DWORD(data.size());
    CloseHandle(file);
    return ok ? std::optional(data) : std::nullopt;
}
inline void removeTree(const QString& folder) {
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileW((raw(folder) + L"\\*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            const QString name = QString::fromWCharArray(data.cFileName);
            if (name == QLatin1String(".") || name == QLatin1String("..")) continue;
            const QString path = folder + QLatin1Char('/') + name;
            if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW(raw(path).c_str());
            else if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) RemoveDirectoryW(raw(path).c_str());
            else removeTree(path);
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    RemoveDirectoryW(raw(folder).c_str());
}
// A folder of the test's own; whatever its names and depth, it is gone afterwards.
class Folder {
public:
    ~Folder() { if (dir_.isValid()) removeTree(dir_.path()); }
    bool valid() const { return dir_.isValid(); }
    QString path(const QString& name = {}) const { return name.isEmpty() ? dir_.path() : dir_.path() + QLatin1Char('/') + name; }
private:
    QTemporaryDir dir_;
};
// A folder nobody may open or list, until this is gone.
class Closed {
public:
    explicit Closed(const QString& folder) : path_(raw(folder)) {
        ACL none{};
        SECURITY_DESCRIPTOR rule{};
        valid_ = InitializeAcl(&none, sizeof(none), ACL_REVISION) && InitializeSecurityDescriptor(&rule, SECURITY_DESCRIPTOR_REVISION)
            && SetSecurityDescriptorDacl(&rule, TRUE, &none, FALSE) && SetFileSecurityW(path_.c_str(), DACL_SECURITY_INFORMATION, &rule);
    }
    ~Closed() {
        SECURITY_DESCRIPTOR open{};
        if (InitializeSecurityDescriptor(&open, SECURITY_DESCRIPTOR_REVISION) && SetSecurityDescriptorDacl(&open, TRUE, nullptr, FALSE))
            SetFileSecurityW(path_.c_str(), DACL_SECURITY_INFORMATION, &open);
    }
    Closed(const Closed&) = delete;
    Closed& operator=(const Closed&) = delete;
    // Whether it really can't be listed; an account may be allowed everything.
    bool valid() const {
        WIN32_FIND_DATAW data{};
        const HANDLE find = FindFirstFileW((path_ + L"\\*").c_str(), &data);
        if (find != INVALID_HANDLE_VALUE) FindClose(find);
        return valid_ && find == INVALID_HANDLE_VALUE;
    }
private:
    std::wstring path_;
    bool valid_{};
};
// Marks an empty folder with a tag that no driver here knows, until this is gone. Nobody can list it meanwhile.
class Tagged {
public:
    Tagged(const QString& folder, DWORD tag) : path_(raw(folder)) { valid_ = send(FSCTL_SET_REPARSE_POINT, tag); tag_ = tag; }
    ~Tagged() { if (valid_) send(FSCTL_DELETE_REPARSE_POINT, tag_); }
    Tagged(const Tagged&) = delete;
    Tagged& operator=(const Tagged&) = delete;
    bool valid() const { return valid_; }
private:
    bool send(DWORD code, DWORD tag) const {
        const HANDLE folder = CreateFileW(path_.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (folder == INVALID_HANDLE_VALUE) return false;
        struct { DWORD tag; WORD size, reserved; GUID owner; } mark{tag, 0, 0, {0x6f1d2a34, 0x51c7, 0x4e0b, {0x9a, 0x12, 0x3c, 0x4d, 0x5e, 0x6f, 0x70, 0x81}}};
        DWORD done = 0;
        const bool ok = DeviceIoControl(folder, code, &mark, sizeof(mark), nullptr, 0, &done, nullptr);
        CloseHandle(folder);
        return ok;
    }
    std::wstring path_;
    DWORD tag_{};
    bool valid_{};
};
// The time a file was last changed; `set` gives it back after a change.
inline std::optional<FILETIME> changedAt(const QString& path, const FILETIME* set = nullptr) {
    const HANDLE file = CreateFileW(raw(path).c_str(), set ? FILE_WRITE_ATTRIBUTES : FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;
    FILETIME time = set ? *set : FILETIME{};
    const bool ok = set ? SetFileTime(file, nullptr, nullptr, set) : GetFileTime(file, nullptr, nullptr, &time);
    CloseHandle(file);
    return ok ? std::optional(time) : std::nullopt;
}
// `path` with short 8.3 names. Empty where the drive makes none.
inline QString shortName(const QString& path) {
    std::wstring found(32768, L'\0');
    found.resize(GetShortPathNameW(QDir::toNativeSeparators(path).toStdWString().c_str(), found.data(), DWORD(found.size())));
    const QString made = QDir::fromNativeSeparators(QString::fromStdWString(found));
    return made.size() < path.size() ? made : QString();
}
// A drive letter for `folder`, for this session only and without telling Explorer.
class Letter {
public:
    explicit Letter(const QString& folder) : target_(QDir::toNativeSeparators(folder).toStdWString()) {
        const DWORD used = GetLogicalDrives();
        for (wchar_t c = L'Z'; c >= L'M' && letter_.empty(); --c) if (!(used & (1u << (c - L'A')))) letter_ = std::wstring(1, c) + L":";
        if (!letter_.empty() && !DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM, letter_.c_str(), target_.c_str())) letter_.clear();
    }
    ~Letter() {
        if (!letter_.empty()) DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, letter_.c_str(), target_.c_str());
    }
    Letter(const Letter&) = delete;
    Letter& operator=(const Letter&) = delete;
    bool valid() const { return !letter_.empty(); }
    QString path(const QString& name = {}) const { return QString::fromStdWString(letter_) + QLatin1Char('/') + name; }
private:
    std::wstring letter_, target_;
};
}
#endif
