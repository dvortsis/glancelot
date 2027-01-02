#pragma once
// The app starts with its own parts only. Variables that name other ones are left out, and programs that are opened from the app get them
// as they were. Only variables that are set are ever changed.
#include <QByteArray>
#include <QString>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#ifdef Q_OS_WIN
#include <cstdlib>
extern "C" __declspec(dllimport) int __stdcall SetDllDirectoryW(const wchar_t*);
#endif

namespace glancelot::own_parts {
class LeftOut {
#ifdef Q_OS_WIN
    using Value = std::wstring; // qputenv() would lose characters here
    static Value read(const char* name) { return qEnvironmentVariable(name).toStdWString(); }
    static void write(const QByteArray& name, const Value& value) { _wputenv_s(QString::fromLatin1(name).toStdWString().c_str(), value.c_str()); }
#else
    using Value = QByteArray;
    static Value read(const char* name) { return qgetenv(name); }
    static void write(const QByteArray& name, const Value& value) { qputenv(name.constData(), value); }
#endif
    std::vector<std::pair<QByteArray, Value>> were_;
public:
    explicit LeftOut(std::initializer_list<const char*> names) {
        for (const char* name : names) if (qEnvironmentVariableIsSet(name)) were_.emplace_back(name, read(name));
        takeOut();
    }
    void takeOut() const { for (const auto& one : were_) qunsetenv(one.first.constData()); }
    void putBack() const { for (const auto& one : were_) write(one.first, one.second); }
};

// For as long as the app runs: Qt reads these when it first needs them, which can be late.
inline std::optional<LeftOut>& forTheRun() { static std::optional<LeftOut> out; return out; }

// Around each place that opens another program.
class OpeningAProgram {
    static inline std::mutex lock_;
    static inline int open_ = 0;
public:
    OpeningAProgram() { const std::lock_guard guard(lock_); if (open_++ == 0 && forTheRun()) forTheRun()->putBack(); }
    ~OpeningAProgram() { const std::lock_guard guard(lock_); if (--open_ == 0 && forTheRun()) forTheRun()->takeOut(); }
    OpeningAProgram(const OpeningAProgram&) = delete;
    OpeningAProgram& operator=(const OpeningAProgram&) = delete;
};

// Libraries come from the app and from Windows. A program that is started directly would take this setting over, so it is off meanwhile.
// It stays on while the shell opens something, because the shell loads libraries into this process.
#ifdef Q_OS_WIN
inline void ownLibrariesOnly() { SetDllDirectoryW(L""); }
struct StartingDirectly {
    StartingDirectly() { SetDllDirectoryW(nullptr); }
    ~StartingDirectly() { ownLibrariesOnly(); }
    StartingDirectly(const StartingDirectly&) = delete;
    StartingDirectly& operator=(const StartingDirectly&) = delete;
};
#else
inline void ownLibrariesOnly() {}
#endif
}
