#include "diagnostics.hpp"
#include "file_lock.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QSysInfo>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dbghelp.h>
#include <processsnapshot.h>
#include <psapi.h>
#include <csignal>
#include <intrin.h>
#else
#include <csignal>
#include <ctime>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <unistd.h>
#endif

Q_LOGGING_CATEGORY(lcViewer, "glancelot.viewer", QtWarningMsg)
Q_LOGGING_CATEGORY(lcDecoder, "glancelot.decoder", QtWarningMsg)
Q_LOGGING_CATEGORY(lcThumbnails, "glancelot.thumbnails", QtWarningMsg)
Q_LOGGING_CATEGORY(lcFolders, "glancelot.folders", QtWarningMsg)
Q_LOGGING_CATEGORY(lcFiles, "glancelot.files", QtWarningMsg)
Q_LOGGING_CATEGORY(lcMetadata, "glancelot.metadata", QtWarningMsg)
Q_LOGGING_CATEGORY(lcSettings, "glancelot.settings", QtWarningMsg)
Q_LOGGING_CATEGORY(lcRender, "glancelot.render", QtWarningMsg)

namespace glancelot::diagnostics {
namespace {
constexpr char kFolderVariable[] = "GLANCELOT_DIAGNOSTICS_DIR", kVersionVariable[] = "GLANCELOT_DIAGNOSTICS_VERSION"; // app to decoder
constexpr char kCrashVariable[] = "GLANCELOT_TEST_CRASH";       // tests only: "<app|decoder>:<kind>"
constexpr int kMaxQueued = 1000, kMaxMessageChars = 4000, kMaxLoggedChars = 1000;
constexpr qsizetype kMaxQueuedChars = 2 * 1024 * 1024; // more than a log can hold
constexpr int kRecentLines = 50;          // the newest lines over the limit, kept for a crash or a quiet moment
constexpr int kRepeatMs = 10000;          // the same message again within this time counts as left out
constexpr int kHeldBackMs = 1000, kPollMs = 20;
constexpr int kMaxFailures = 5;           // then this process stops logging
constexpr qint64 kCrashReserve = 1024;    // room that ordinary lines leave for the crash line
constexpr int kCrashFlushMs = 250, kCrashFileMs = 5000;

// ---- Used from the crash handler as well: no heap, no locks, no Qt, only system calls that are safe there. ----

#ifdef Q_OS_WIN
using NativeChar = wchar_t;
constexpr NativeChar kSeparator = L'\\';
#else
using NativeChar = char;
constexpr NativeChar kSeparator = '/';
#endif
constexpr size_t kMaxNativePath = 2048;

template <size_t N> struct Text {
    char data[N];
    size_t size = 0;
    void add(char value) { if (size < N) data[size++] = value; }
    void add(const char* value) { while (*value) add(*value++); }
    void number(std::uint64_t value, unsigned base = 10, int width = 1) {
        char digits[24];
        int count = 0;
        do { digits[count++] = "0123456789abcdef"[value % base]; value /= base; } while (value || count < width);
        while (count) add(digits[--count]);
    }
    void hex(std::uint64_t value) { add("0x"); number(value, 16); }
};

// UTC, as 2026-12-22T15:04:05.123Z. Days to a civil date without the C library, whose version may take a lock.
template <size_t N> void addTime(Text<N>& out, std::int64_t milliseconds) {
    const std::int64_t days = milliseconds / 86400000, rest = milliseconds % 86400000;
    const std::int64_t shifted = days + 719468, era = shifted / 146097;
    const std::int64_t dayOfEra = shifted - era * 146097;
    const std::int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const std::int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const std::int64_t part = (5 * dayOfYear + 2) / 153, month = part < 10 ? part + 3 : part - 9;
    const auto field = [&out](std::int64_t value, int width, char after) { out.number(std::uint64_t(value), 10, width); out.add(after); };
    field(yearOfEra + era * 400 + (month <= 2), 4, '-');
    field(month, 2, '-');
    field(dayOfYear - (153 * part + 2) / 5 + 1, 2, 'T');
    field(rest / 3600000, 2, ':');
    field(rest / 60000 % 60, 2, ':');
    field(rest / 1000 % 60, 2, '.');
    field(rest % 1000, 3, 'Z');
}

std::int64_t nowMilliseconds() {
#ifdef Q_OS_WIN
    FILETIME time;
    GetSystemTimeAsFileTime(&time);
    return std::int64_t((std::uint64_t(time.dwHighDateTime) << 32 | time.dwLowDateTime) / 10000) - 11644473600000;
#else
    timespec time{};
    clock_gettime(CLOCK_REALTIME, &time);
    return std::int64_t(time.tv_sec) * 1000 + time.tv_nsec / 1000000;
#endif
}

// For durations.
std::int64_t steadyMilliseconds() {
#ifdef Q_OS_WIN
    return std::int64_t(GetTickCount64());
#else
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return std::int64_t(time.tv_sec) * 1000 + time.tv_nsec / 1000000;
#endif
}

std::uint64_t processId() {
#ifdef Q_OS_WIN
    return GetCurrentProcessId();
#else
    return std::uint64_t(getpid());
#endif
}

bool makeFolder(const NativeChar* path) {
#ifdef Q_OS_WIN
    return CreateDirectoryW(path, nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
#else
    return mkdir(path, 0700) == 0 || errno == EEXIST;
#endif
}

// The folder with its parents, which may be missing on the very first run.
void makeFolders(const NativeChar* path) {
    if (makeFolder(path)) return;
    NativeChar partial[kMaxNativePath];
    for (size_t i = 0; path[i] && i + 1 < kMaxNativePath; ++i) {
        partial[i] = path[i];
        if (i > 0 && path[i + 1] == kSeparator) { partial[i + 1] = 0; makeFolder(partial); }
    }
    makeFolder(path);
}

// One append at the end of the file, in one call, so lines of two processes never mix. False when it would pass `limit`.
bool appendBytes(const NativeChar* path, const char* data, size_t size, std::int64_t limit) {
#ifdef Q_OS_WIN
    const HANDLE file = CreateFileW(path, FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER length{};
    DWORD written = 0;
    const bool ok = GetFileSizeEx(file, &length) && length.QuadPart + std::int64_t(size) <= limit
        && WriteFile(file, data, DWORD(size), &written, nullptr) && written == size;
    CloseHandle(file);
    return ok;
#else
    const int file = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
    if (file < 0) return false;
    struct stat info{};
    const bool ok = fstat(file, &info) == 0 && std::int64_t(info.st_size) + std::int64_t(size) <= limit
        && ::write(file, data, size) == ssize_t(size);
    close(file);
    return ok;
#endif
}

// What the crash handler needs, prepared while the process is healthy. Never freed.
struct CrashSetup {
    NativeChar folder[kMaxNativePath]{};
    size_t folderLength{};
    char process[16]{};
    char version[64]{};
    char log[24]{};
    std::int64_t logBytes{};
    int files{};
};
CrashSetup crashSetup;
std::atomic<void (*)()> testWriter{};
std::atomic<int> pendingLines{}; // queued or being written, and one for lines that are held back
std::atomic<bool> writeNow{};    // the log thread looks at it every kPollMs while it holds lines back

// Lets the log thread write what it has, the newest lines over the limit included. A flag, because a signal handler can't
// wake a thread in a safe way.
void waitForLog() {
    writeNow = true;
    const auto end = steadyMilliseconds() + kCrashFlushMs;
    while (pendingLines.load() > 0 && steadyMilliseconds() < end) {
#ifdef Q_OS_WIN
        Sleep(5); // sleep-ok: the log thread is still running
#else
        const timespec pause{0, 5000000};
        nanosleep(&pause, nullptr); // sleep-ok: the log thread is still running
#endif
    }
}

// <folder>/<name>, for names made of ASCII only.
struct CrashPath {
    NativeChar data[kMaxNativePath + 40];
    explicit CrashPath(const char* name) {
        size_t size = crashSetup.folderLength;
        std::memcpy(data, crashSetup.folder, size * sizeof(NativeChar));
        data[size++] = kSeparator;
        while (*name) data[size++] = NativeChar(*name++);
        data[size] = 0;
    }
};
struct CrashName : Text<40> {
    explicit CrashName(int index, bool temporary = false) {
        add(crashSetup.process);
        add("-crash-");
        number(std::uint64_t(index) + 1);
#ifdef Q_OS_WIN
        add(temporary ? ".tmp" : ".dmp");
#else
        add(temporary ? ".tmp" : ".txt");
#endif
        add('\0');
    }
};

template <size_t N> void addCrashPrefix(Text<N>& line) {
    addTime(line, nowMilliseconds());
    line.add(' ');
    line.add(crashSetup.process);
    line.add(' ');
    line.number(processId());
    line.add(" F glancelot.crash: ");
}

// Written before the crash file, which may fail or take too long.
template <size_t N> void writeCrashLine(Text<N>& line) {
    if (crashSetup.version[0]) { line.add(", version "); line.add(crashSetup.version); }
    line.add('\n');
    appendBytes(CrashPath(crashSetup.log).data, line.data, line.size, crashSetup.logBytes);
}
// And after it. `file` is null when there is none.
void writeCrashFileLine(const char* file) {
    Text<256> line;
    addCrashPrefix(line);
    line.add(file ? "details in " : "no crash file");
    if (file) line.add(file);
    line.add('\n');
    appendBytes(CrashPath(crashSetup.log).data, line.data, line.size, crashSetup.logBytes);
}

#ifdef Q_OS_WIN
// ---- Windows. A second thread writes a minidump of a snapshot of the process. MiniDumpWriteDump on the live process would
// suspend every other thread, the waiting one included, and then no time limit could end a dump that got stuck. ----

constexpr DWORD kAbortCode = 0x40000015; // STATUS_FATAL_APP_EXIT
struct DumpRequest {
    EXCEPTION_POINTERS* exception{};
    DWORD thread{};
};
DumpRequest dumpRequest;
std::atomic<DWORD> crashedThread{};
std::atomic<bool> crashFinished{};
LPTOP_LEVEL_EXCEPTION_FILTER previousFilter{};

// The file under construction. Another process may be writing one as well, so there is a name for each slot.
HANDLE openTemporaryFile(CrashName& chosen) {
    for (int i = 0; i < crashSetup.files; ++i) {
        chosen = CrashName(i, true);
        const HANDLE file = CreateFileW(CrashPath(chosen.data).data, GENERIC_WRITE | DELETE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        // What a stopped process left behind. One that is still being written can't be deleted.
        for (int j = i + 1; j < crashSetup.files; ++j) DeleteFileW(CrashPath(CrashName(j, true).data).data);
        return file;
    }
    return INVALID_HANDLE_VALUE;
}

// Gives the finished file its name: a free one, or that of the oldest file, which it replaces in one step.
bool publishCrashFile(const CrashPath& temporary, CrashName& chosen) {
    for (int i = 0; i < crashSetup.files; ++i) {
        chosen = CrashName(i);
        if (MoveFileExW(temporary.data, CrashPath(chosen.data).data, 0)) return true;
    }
    unsigned tried = 0;
    for (int attempt = 0; attempt < crashSetup.files; ++attempt) {
        int oldest = -1;
        std::uint64_t oldestTime = ~std::uint64_t(0);
        for (int i = 0; i < crashSetup.files; ++i) {
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (tried >> i & 1 || !GetFileAttributesExW(CrashPath(CrashName(i).data).data, GetFileExInfoStandard, &data)) continue;
            const std::uint64_t time = std::uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32 | data.ftLastWriteTime.dwLowDateTime;
            if (time < oldestTime) { oldestTime = time; oldest = i; }
        }
        if (oldest < 0) break;
        tried |= 1u << oldest;
        chosen = CrashName(oldest);
        if (MoveFileExW(temporary.data, CrashPath(chosen.data).data, MOVEFILE_REPLACE_EXISTING)) return true;
    }
    DeleteFileW(temporary.data);
    return false;
}

const char* crashReason(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation ";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow ";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction ";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "division by zero ";
    case EXCEPTION_IN_PAGE_ERROR: return "a file could not be read back ";
    case DWORD(0xE06D7363): return "unhandled C++ exception ";
    case kAbortCode: return "abort ";
    default: return "exception ";
    }
}

// The dump goes to memory first, so that nothing private reaches the disk even for a moment.
struct DumpBuffer {
    char* data{};
    size_t size{};
    bool tooLarge{};

    template <typename T> T* at(size_t offset, size_t count = 1) const {
        return offset <= size && count <= (size - offset) / sizeof(T) ? reinterpret_cast<T*>(data + offset) : nullptr;
    }
    // The entries of a list stream, after its count.
    template <typename T> T* list(DWORD type, size_t& count) const {
        const auto* header = at<MINIDUMP_HEADER>(0);
        const auto* directory = header ? at<MINIDUMP_DIRECTORY>(header->StreamDirectoryRva, header->NumberOfStreams) : nullptr;
        count = 0;
        for (DWORD i = 0; directory && i < header->NumberOfStreams; ++i) {
            if (directory[i].StreamType != type) continue;
            const auto* entries = at<ULONG32>(directory[i].Location.Rva);
            count = entries ? *entries : 0;
            return entries ? at<T>(directory[i].Location.Rva + sizeof(ULONG32), count) : nullptr;
        }
        return nullptr;
    }
};

BOOL CALLBACK dumpCallback(PVOID parameter, PMINIDUMP_CALLBACK_INPUT input, PMINIDUMP_CALLBACK_OUTPUT output) {
    auto& buffer = *static_cast<DumpBuffer*>(parameter);
    switch (input->CallbackType) {
    case IsProcessSnapshotCallback: // S_FALSE: yes, the handle is a snapshot
    case IoStartCallback:           // S_FALSE: yes, this callback does the writing
        output->Status = S_FALSE;
        break;
    case IoWriteAllCallback: {
        const ULONG64 offset = input->Io.Offset, bytes = input->Io.BufferBytes;
        output->Status = S_OK;
        if (offset + bytes > ULONG64(kMaxCrashFileBytes)) { buffer.tooLarge = true; output->Status = E_FAIL; break; }
        std::memcpy(buffer.data + offset, input->Io.Buffer, size_t(bytes));
        if (offset + bytes > buffer.size) buffer.size = size_t(offset + bytes);
        break;
    }
    case IoFinishCallback: output->Status = S_OK; break;
    default: break;
    }
    return TRUE;
}

// Copies what a stack trace needs from `dump` to `out`, which is all zeros. On the stacks and in the registers that is only
// the addresses in a program file or on the same stack; anything else could be part of a name or a photo. dbghelp is no help
// here: MiniDumpFilterMemory has no effect on a snapshot, and the function table stream has pieces of its own heap, with
// environment variables, between the entries. False when the dump is not as expected.
bool copyWithoutPrivateValues(const DumpBuffer& dump, DumpBuffer& out) {
#ifdef _M_X64
    out.size = dump.size;
    const auto copy = [&](size_t offset, size_t size) -> char* {
        const char* from = dump.at<char>(offset, size);
        return from ? static_cast<char*>(std::memcpy(out.data + offset, from, size)) : nullptr;
    };
    const auto copyName = [&](size_t offset) {
        const auto* length = dump.at<UNALIGNED ULONG32>(offset);
        return length && copy(offset, sizeof(ULONG32) + *length);
    };
    const auto* header = dump.at<MINIDUMP_HEADER>(0);
    const auto* directory = header ? dump.at<MINIDUMP_DIRECTORY>(header->StreamDirectoryRva, header->NumberOfStreams) : nullptr;
    if (!directory || !copy(0, sizeof(MINIDUMP_HEADER)) || !copy(header->StreamDirectoryRva, sizeof(MINIDUMP_DIRECTORY) * header->NumberOfStreams)) return false;
    size_t moduleCount = 0, threadCount = 0, rangeCount = 0;
    const auto* modules = dump.list<UNALIGNED MINIDUMP_MODULE>(ModuleListStream, moduleCount);
    const auto* threads = dump.list<UNALIGNED MINIDUMP_THREAD>(ThreadListStream, threadCount);
    const auto* ranges = dump.list<UNALIGNED MINIDUMP_MEMORY_DESCRIPTOR>(MemoryListStream, rangeCount);
    if (!modules || !threads || !ranges) return false;

    const auto inModule = [&](ULONG64 value) {
        for (size_t i = 0; i < moduleCount; ++i)
            if (value >= modules[i].BaseOfImage && value - modules[i].BaseOfImage < modules[i].SizeOfImage) return true;
        return false;
    };
    const auto copyMemory = [&](const MINIDUMP_MEMORY_DESCRIPTOR& range) {
        const size_t offset = range.Memory.Rva, size = range.Memory.DataSize;
        // Program files, and the page of system constants that Windows puts at this address in every process.
        if (inModule(range.StartOfMemoryRange) || range.StartOfMemoryRange == 0x7ffe0000) return copy(offset, size) != nullptr;
        const char* from = dump.at<char>(offset, size);
        if (!from) return false;
        for (size_t at = size_t((8 - range.StartOfMemoryRange % 8) % 8); at + 8 <= size; at += 8) {
            ULONG64 value;
            std::memcpy(&value, from + at, 8);
            if (value - range.StartOfMemoryRange < size || inModule(value)) std::memcpy(out.data + offset + at, &value, 8);
        }
        return true;
    };
    // A small number is worth keeping here: it shows a null pointer.
    const auto allowed = [&](ULONG64 value) {
        if (value < 0x10000 || inModule(value)) return value;
        for (size_t i = 0; i < threadCount; ++i)
            if (value - threads[i].Stack.StartOfMemoryRange < threads[i].Stack.Memory.DataSize) return value;
        return ULONG64(0);
    };
    const auto copyContext = [&](const MINIDUMP_LOCATION_DESCRIPTOR& location) {
        const auto* from = dump.at<char>(location.Rva, location.DataSize);
        if (!from || location.DataSize < sizeof(CONTEXT)) return false;
        CONTEXT context;
        std::memcpy(&context, from, sizeof(context));
        CONTEXT kept{};
        kept.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER; // the parts that are copied
        kept.EFlags = context.EFlags;
        kept.SegCs = context.SegCs;
        kept.SegSs = context.SegSs;
        for (DWORD64 CONTEXT::* reg : {&CONTEXT::Rax, &CONTEXT::Rcx, &CONTEXT::Rdx, &CONTEXT::Rbx, &CONTEXT::Rsp, &CONTEXT::Rbp, &CONTEXT::Rsi, &CONTEXT::Rdi,
                 &CONTEXT::R8, &CONTEXT::R9, &CONTEXT::R10, &CONTEXT::R11, &CONTEXT::R12, &CONTEXT::R13, &CONTEXT::R14, &CONTEXT::R15, &CONTEXT::Rip})
            kept.*reg = allowed(context.*reg);
        std::memcpy(out.data + location.Rva, &kept, sizeof(kept));
        return true;
    };

    bool exceptionFound = false;
    auto* outDirectory = out.at<MINIDUMP_DIRECTORY>(header->StreamDirectoryRva, header->NumberOfStreams);
    for (DWORD i = 0; i < header->NumberOfStreams; ++i) {
        const auto& location = directory[i].Location;
        switch (directory[i].StreamType) {
        case ThreadListStream: case ModuleListStream: case MemoryListStream: case SystemInfoStream: case UnloadedModuleListStream: case ExceptionStream:
            if (!copy(location.Rva, location.DataSize)) return false;
            break;
        default: outDirectory[i] = {}; continue; // UnusedStream
        }
        if (directory[i].StreamType == SystemInfoStream) {
            const auto* system = dump.at<UNALIGNED MINIDUMP_SYSTEM_INFO>(location.Rva);
            if (!system || !copyName(system->CSDVersionRva)) return false;
        } else if (directory[i].StreamType == UnloadedModuleListStream) {
            const auto* list = dump.at<UNALIGNED MINIDUMP_UNLOADED_MODULE_LIST>(location.Rva);
            for (ULONG32 j = 0; list && j < list->NumberOfEntries; ++j) {
                const auto* entry = dump.at<UNALIGNED MINIDUMP_UNLOADED_MODULE>(location.Rva + list->SizeOfHeader + size_t(j) * list->SizeOfEntry);
                if (!entry || !copyName(entry->ModuleNameRva)) return false;
            }
        } else if (directory[i].StreamType == ExceptionStream) {
            auto* stream = out.at<UNALIGNED MINIDUMP_EXCEPTION_STREAM>(location.Rva);
            if (!stream || !copyContext(stream->ThreadContext)) return false;
            auto& record = stream->ExceptionRecord;
            if (!inModule(record.ExceptionAddress)) record.ExceptionAddress = 0; // a jump to a damaged address
            record.ExceptionRecord = 0;
            for (ULONG64 UNALIGNED& value : record.ExceptionInformation) value = allowed(value);
            exceptionFound = true;
        }
    }
    for (size_t i = 0; i < moduleCount; ++i)
        if (!copyName(modules[i].ModuleNameRva) || !copy(modules[i].CvRecord.Rva, modules[i].CvRecord.DataSize) || !copy(modules[i].MiscRecord.Rva, modules[i].MiscRecord.DataSize)) return false;
    for (size_t i = 0; i < rangeCount; ++i) if (!copyMemory(ranges[i])) return false;
    for (size_t i = 0; i < threadCount; ++i) if (!copyMemory(threads[i].Stack) || !copyContext(threads[i].ThreadContext)) return false;
    return exceptionFound;
#else
    Q_UNUSED(dump);
    Q_UNUSED(out);
    return false; // other processors need their own register list first
#endif
}

bool writeMinidump(HANDLE file) {
    const HMODULE library = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return false;
    const auto writeDump = reinterpret_cast<decltype(&MiniDumpWriteDump)>(reinterpret_cast<void*>(GetProcAddress(library, "MiniDumpWriteDump")));
    DumpBuffer dump, kept;
    for (auto* buffer : {&dump, &kept})
        buffer->data = static_cast<char*>(VirtualAlloc(nullptr, size_t(kMaxCrashFileBytes), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    HPSS snapshot{};
    if (!writeDump || !dump.data || !kept.data || PssCaptureSnapshot(GetCurrentProcess(), PSS_CAPTURE_VA_CLONE | PSS_CAPTURE_THREADS | PSS_CAPTURE_THREAD_CONTEXT,
                                                       CONTEXT_ALL, &snapshot) != ERROR_SUCCESS) return false;
    MINIDUMP_EXCEPTION_INFORMATION exception{dumpRequest.thread, dumpRequest.exception, FALSE};
    MINIDUMP_CALLBACK_INFORMATION callback{dumpCallback, &dump};
    const auto type = MINIDUMP_TYPE(MiniDumpNormal | MiniDumpFilterModulePaths | MiniDumpWithUnloadedModules);
    const bool ok = writeDump(snapshot, GetCurrentProcessId(), nullptr, type, &exception, nullptr, &callback);
    PssFreeSnapshot(GetCurrentProcess(), snapshot);
    DWORD written = 0;
    return ok && !dump.tooLarge && copyWithoutPrivateValues(dump, kept)
        && WriteFile(file, kept.data, DWORD(kept.size), &written, nullptr) && written == kept.size;
}

void writeCrash() {
    waitForLog();
    makeFolders(crashSetup.folder);
    CrashName name(0, true);
    const HANDLE file = openTemporaryFile(name);
    if (file != INVALID_HANDLE_VALUE) {
        // Deleted when the handle closes, until the dump is complete: a decoder that is stopped meanwhile leaves no half file.
        FILE_DISPOSITION_INFO remove{TRUE};
        SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof(remove));
    }
    const auto* record = dumpRequest.exception->ExceptionRecord;
    Text<512> line;
    addCrashPrefix(line);
    line.add(crashReason(record->ExceptionCode));
    line.hex(record->ExceptionCode);
    MEMORY_BASIC_INFORMATION memory{};
    wchar_t mapped[512];
    if (VirtualQuery(record->ExceptionAddress, &memory, sizeof(memory)) && memory.Type == MEM_IMAGE) {
        DWORD length = K32GetMappedFileNameW(GetCurrentProcess(), memory.AllocationBase, mapped, 512);
        length = length < 512 ? length : 511;
        DWORD begin = length;
        while (begin > 0 && mapped[begin - 1] != L'\\') --begin;
        line.add(" in ");
        for (; begin < length; ++begin) line.add(mapped[begin] > 32 && mapped[begin] < 127 ? char(mapped[begin]) : '?');
        line.add('+');
        line.hex(std::uint64_t(static_cast<const char*>(record->ExceptionAddress) - static_cast<const char*>(memory.AllocationBase)));
    }
    writeCrashLine(line);
    if (const auto replaced = testWriter.load()) replaced();
    bool complete = false;
    if (file != INVALID_HANDLE_VALUE) {
        FILE_DISPOSITION_INFO keep{FALSE};
        complete = writeMinidump(file) && SetFileInformationByHandle(file, FileDispositionInfo, &keep, sizeof(keep));
        CloseHandle(file);
        const CrashPath temporary(name.data);
        complete = complete && publishCrashFile(temporary, name);
    }
    writeCrashFileLine(complete ? name.data : nullptr);
}

DWORD WINAPI crashThread(void*) {
    __try { writeCrash(); } __except (EXCEPTION_EXECUTE_HANDLER) {} // a crash in here only loses the file
    crashFinished = true;
    return 0;
}

// Runs on the crashed thread, whose stack may be used up: it only starts the other thread and waits for a limited time.
void recordCrash(EXCEPTION_POINTERS* exception) {
    const DWORD self = GetCurrentThreadId();
    DWORD none = 0;
    if (crashedThread.compare_exchange_strong(none, self)) {
        dumpRequest = {exception, self};
        const HANDLE thread = CreateThread(nullptr, 512 * 1024, crashThread, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (!thread) { crashFinished = true; return; }
        WaitForSingleObject(thread, kCrashFileMs);
        crashFinished = true;
        CloseHandle(thread);
    } else if (none != self) {
        // Another thread crashed first. Returning now would end the process before its file is written.
        for (int waited = 0; !crashFinished && waited < kCrashFileMs; waited += 10) Sleep(10); // sleep-ok: bounded wait
    }
}

LONG WINAPI onUnhandledException(EXCEPTION_POINTERS* exception) {
    recordCrash(exception);
    // The runtime's own filter turns an unhandled C++ exception into std::terminate. For the rest, the search goes on to
    // Windows Error Reporting, and the exit code is the exception code, as without this handler.
    return previousFilter ? previousFilter(exception) : EXCEPTION_CONTINUE_SEARCH;
}

// abort() and qFatal() end the process without calling the filter.
void recordAbort() {
    CONTEXT context{};
    RtlCaptureContext(&context);
    EXCEPTION_RECORD record{};
    record.ExceptionCode = kAbortCode;
    record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
    record.ExceptionAddress = _ReturnAddress();
    EXCEPTION_POINTERS exception{&record, &context};
    recordCrash(&exception);
}
void onAbort(int) { recordAbort(); }

void installCrashHandler() {
    ULONG guarantee = 32 * 1024; // so the filter can run on the main thread after a stack overflow
    SetThreadStackGuarantee(&guarantee);
    previousFilter = SetUnhandledExceptionFilter(onUnhandledException);
    std::signal(SIGABRT, onAbort);
}

#elif defined(Q_OS_LINUX)
// ---- Linux. The handler runs on the crashed thread and makes async-signal-safe calls only, so no backtrace(): it lists
// the loaded code and the addresses on the stack that point into it. ----

constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
constexpr size_t kMaxModules = 1024, kMaxFrames = 200, kStackScan = 256 * 1024;
alignas(16) char alternateStack[128 * 1024];
std::atomic<bool> crashStarted{}, crashFinished{};
std::atomic<int> crashSignal{};
static_assert(std::atomic<bool>::is_always_lock_free && std::atomic<int>::is_always_lock_free && std::atomic<void (*)()>::is_always_lock_free);

struct Module {
    std::uintptr_t begin, end, offset;
    char name[56];
};
Module modules[kMaxModules];
size_t moduleCount;

// Output with a small buffer and the size limit of a crash file.
struct Report {
    int file;
    Text<1024> text{};
    std::int64_t total{};
    bool failed{};
    void flush() {
        if (total + std::int64_t(text.size) <= kMaxCrashFileBytes) {
            if (::write(file, text.data, text.size) != ssize_t(text.size)) failed = true;
            total += std::int64_t(text.size);
        }
        text.size = 0;
    }
    void endLine() {
        text.add('\n');
        if (text.size > 700) flush();
    }
};

// Reads /proc/self/maps: fills `modules` with the executable ranges, by file name only, and returns the end of the
// readable range that holds the stack pointer.
std::uintptr_t readModules(std::uintptr_t& stack) {
    const int file = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (file < 0) return 0;
    std::uintptr_t stackEnd = 0;
    char chunk[4096], line[512];
    size_t length = 0;
    bool tooLong = false;
    for (ssize_t got; (got = read(file, chunk, sizeof(chunk))) > 0;) {
        for (ssize_t i = 0; i < got; ++i) {
            if (chunk[i] != '\n') { if (length + 1 < sizeof(line)) line[length++] = chunk[i]; else tooLong = true; continue; }
            line[length] = 0;
            const char* at = line;
            const auto hex = [&at] {
                std::uintptr_t value = 0;
                for (;; ++at) {
                    if (*at >= '0' && *at <= '9') value = value * 16 + std::uintptr_t(*at - '0');
                    else if (*at >= 'a' && *at <= 'f') value = value * 16 + std::uintptr_t(*at - 'a' + 10);
                    else return value;
                }
            };
            // begin-end perms offset device inode   path
            Module entry{};
            entry.begin = hex(); if (*at) ++at;
            entry.end = hex(); if (*at) ++at;
            const char* permissions = at;
            while (*at && *at != ' ') ++at;
            if (*at) ++at;
            entry.offset = hex();
            const bool readable = permissions[0] == 'r', executable = readable && permissions[1] && permissions[2] == 'x';
            // After an overflow the stack pointer is just below the stack.
            if (!stackEnd && readable && permissions[1] == 'w' && stack < entry.end && stack + 64 * 1024 >= entry.begin) {
                if (stack < entry.begin) stack = entry.begin;
                stackEnd = entry.end;
            }
            if (executable && moduleCount < kMaxModules) {
                const char* name = at;
                for (const char* c = at; *c; ++c) if (*c == '/' || *c == ' ') name = c + 1;
                if (tooLong) name = "long-path"; // the end of the line, with the file name, is missing
                size_t size = 0;
                for (; name[size] && size + 1 < sizeof(entry.name); ++size) entry.name[size] = name[size];
                modules[moduleCount++] = entry;
            }
            length = 0;
            tooLong = false;
        }
    }
    close(file);
    return stackEnd;
}

template <size_t N> bool addAddress(Text<N>& out, std::uintptr_t address) {
    for (size_t i = 0; i < moduleCount; ++i) {
        const Module& entry = modules[i];
        if (address < entry.begin || address >= entry.end) continue;
        out.add(entry.name[0] ? entry.name : "generated-code");
        out.add('+');
        out.hex(address - entry.begin + entry.offset);
        return true;
    }
    return false;
}

// The file under construction, for the time limit's handler. Empty when there is none.
NativeChar temporaryPath[sizeof(CrashPath)];

// Another process may be writing one as well, so there is a name for each slot. One that is left over from a process
// that was stopped is removed after a minute, long after the time limit.
int openTemporaryFile() {
    for (int i = 0; i < crashSetup.files; ++i) {
        const CrashPath path(CrashName(i, true).data);
        struct stat info{};
        if (stat(path.data, &info) == 0 && info.st_mtim.tv_sec < nowMilliseconds() / 1000 - 60) unlink(path.data);
    }
    for (int i = 0; i < crashSetup.files; ++i) {
        const CrashPath path(CrashName(i, true).data);
        const int file = open(path.data, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (file < 0) continue;
        std::memcpy(temporaryPath, path.data, sizeof(path.data));
        return file;
    }
    return -1;
}

// Gives the finished file its name: a free one, or that of the oldest file, which it replaces in one step.
bool publishCrashFile(CrashName& chosen) {
    int oldest = -1;
    timespec oldestTime{};
    for (int i = 0; i < crashSetup.files; ++i) {
        struct stat info{};
        if (stat(CrashPath(CrashName(i).data).data, &info) != 0) { oldest = i; break; }
        const bool older = info.st_mtim.tv_sec < oldestTime.tv_sec
            || (info.st_mtim.tv_sec == oldestTime.tv_sec && info.st_mtim.tv_nsec < oldestTime.tv_nsec);
        if (oldest < 0 || older) { oldest = i; oldestTime = info.st_mtim; }
    }
    chosen = CrashName(oldest);
    return rename(temporaryPath, CrashPath(chosen.data).data) == 0;
}

const char* crashReason(int signal) {
    switch (signal) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGILL: return "SIGILL";
    case SIGFPE: return "SIGFPE";
    default: return "SIGABRT";
    }
}

void writeCrash(int signal, const siginfo_t* info, const ucontext_t* context) {
    waitForLog();
    std::uintptr_t instruction = 0, stack = 0;
#if defined(__x86_64__)
    instruction = std::uintptr_t(context->uc_mcontext.gregs[REG_RIP]);
    stack = std::uintptr_t(context->uc_mcontext.gregs[REG_RSP]);
#elif defined(__aarch64__)
    instruction = std::uintptr_t(context->uc_mcontext.pc);
    stack = std::uintptr_t(context->uc_mcontext.sp);
#else
    Q_UNUSED(context);
#endif
    const std::uintptr_t stackEnd = readModules(stack);
    makeFolders(crashSetup.folder);
    Report report{openTemporaryFile()};
    Text<512> line;
    addCrashPrefix(line);
    line.add(crashReason(signal));
    line.add(" in ");
    if (!addAddress(line, instruction)) line.add("unknown code");
    writeCrashLine(line);
    if (const auto replaced = testWriter.load()) replaced();
    if (report.file < 0) { writeCrashFileLine(nullptr); return; }

    auto& out = report.text;
    out.add("Glancelot crash report, see docs/DIAGNOSTICS.md");
    report.endLine();
    for (size_t i = 0; i < line.size; ++i) out.add(line.data[i]);
    if (signal != SIGABRT && info->si_code > 0) {
        // The same rule as for a dump on Windows: any other value could be part of a name or a photo that was used as an address.
        const auto address = reinterpret_cast<std::uintptr_t>(info->si_addr);
        out.add("fault address ");
        if (address < 0x10000) out.hex(address);
        else if (address >= stack - kStackScan && address < stackEnd) out.add("on the stack");
        else if (!addAddress(out, address)) out.add("elsewhere");
        report.endLine();
    }
    out.add("\nAddresses on the crashed thread's stack that point into code, newest first. Some are left over from earlier calls.");
    report.endLine();
    const auto step = sizeof(std::uintptr_t);
    stack = (stack + step - 1) / step * step;
    if (stackEnd > stack + kStackScan) report.flush();
    const std::uintptr_t scanEnd = stackEnd > stack + kStackScan ? stack + kStackScan : stackEnd;
    size_t frames = 0;
    for (std::uintptr_t at = stack; at + step <= scanEnd && frames < kMaxFrames; at += step) {
        std::uintptr_t value;
        std::memcpy(&value, reinterpret_cast<const void*>(at), step);
        if (addAddress(out, value)) { report.endLine(); ++frames; }
    }
    out.add("\nLoaded code: range, offset in the file, file name");
    report.endLine();
    for (size_t i = 0; i < moduleCount; ++i) {
        out.hex(modules[i].begin); out.add('-'); out.hex(modules[i].end); out.add(' ');
        out.hex(modules[i].offset); out.add(' '); out.add(modules[i].name[0] ? modules[i].name : "generated-code");
        report.endLine();
    }
    report.flush();
    close(report.file);
    CrashName name(0);
    const bool complete = !report.failed && publishCrashFile(name);
    if (!complete) unlink(temporaryPath);
    temporaryPath[0] = 0;
    writeCrashFileLine(complete ? name.data : nullptr);
}

void endWithSignal(int signal) {
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    sigaction(signal, &action, nullptr);
    raise(signal); // blocked in the crash handler, so it ends the process, with a core where the system keeps them, on return
}

// The file took too long, for example on a dead network drive: end the process with the signal it crashed with.
void onCrashTimeout(int) {
    if (temporaryPath[0]) unlink(temporaryPath);
    const int signal = crashSignal;
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, signal);
    sigprocmask(SIG_UNBLOCK, &set, nullptr);
    endWithSignal(signal);
}

void onCrash(int signal, siginfo_t* info, void* context) {
    const int savedError = errno;
    if (!crashStarted.exchange(true)) {
        crashSignal = signal;
        struct sigaction timeout{};
        timeout.sa_handler = onCrashTimeout;
        sigaction(SIGALRM, &timeout, nullptr);
        sigset_t set;
        sigemptyset(&set);
        sigaddset(&set, SIGALRM);
        sigprocmask(SIG_UNBLOCK, &set, nullptr);
        alarm(kCrashFileMs / 1000);
        writeCrash(signal, info, static_cast<const ucontext_t*>(context));
        alarm(0);
        crashFinished = true;
    } else {
        // Another thread crashed first. Ending now would cut its file short.
        for (int waited = 0; !crashFinished && waited < kCrashFileMs; waited += 10) {
            const timespec pause{0, 10000000};
            nanosleep(&pause, nullptr); // sleep-ok: bounded wait
        }
    }
    endWithSignal(signal);
    errno = savedError;
}

void installCrashHandler() {
    stack_t current{};
    if (sigaltstack(nullptr, &current) == 0 && (current.ss_flags & SS_DISABLE)) {
        stack_t stack{};
        stack.ss_sp = alternateStack;
        stack.ss_size = sizeof(alternateStack);
        sigaltstack(&stack, nullptr); // a stack overflow on the main thread leaves no other room
    }
    struct sigaction action{};
    action.sa_sigaction = onCrash;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    // All blocked while the handler runs: a crash inside it then ends the process at once.
    for (const int signal : kSignals) sigaddset(&action.sa_mask, signal);
    for (const int signal : kSignals) {
        struct sigaction existing{};
        // Leave a sanitizer's handler, or an inherited "ignore", in place.
        if (sigaction(signal, nullptr, &existing) == 0 && !(existing.sa_flags & SA_SIGINFO) && existing.sa_handler == SIG_DFL)
            sigaction(signal, &action, nullptr);
    }
}
#else
void installCrashHandler() {}
#endif

// ---- The privacy rule ----

bool isWordCharacter(QChar c) { return c.isLetterOrNumber() || c == u'_'; }
bool isSlash(QChar c) { return c == u'/' || c == u'\\'; }

// A path can only start here: at the start, after a space, or after a quote or bracket that itself opens there. The
// apostrophe in "Ben's" is no such place.
bool opensAt(QStringView text, qsizetype at) {
    if (at == 0 || text[at - 1].isSpace()) return true;
    return QStringView(u"\"'`([<").contains(text[at - 1]) && (at == 1 || text[at - 2].isSpace());
}

struct Place { bool found = false; qsizetype start = -1; }; // start -1: it is unclear where the name starts

// Whether a path, address or file name shows itself at `at`: by a separator, a drive, percent-encoding or an extension.
Place placeAt(QStringView text, qsizetype at, bool windowsNames) {
    const QChar c = text[at];
    if (isSlash(c)) {
        qsizetype start = at;
        bool certain = windowsNames || c == u'/';
        if (at > 0 && text[at - 1] == u'~') start = at - 1;
        if (at > 0 && text[at - 1] == u':') { // the scheme of a web or file address
            for (start = at - 1; start > 0 && isWordCharacter(text[start - 1]); --start) {}
            const auto scheme = text.mid(start, at - 1 - start);
            certain = false;
            for (const auto known : {u"file", u"http", u"https", u"image", u"qrc"}) certain = certain || scheme == QStringView(known);
        }
        return {true, certain && opensAt(text, start) ? start : -1};
    }
    // A drive. Without a separator after it, it could as well be in the middle of a name ("plan B:final").
    if (c.isLetter() && at + 2 < text.size() && text[at + 1] == u':' && !text[at + 2].isSpace() && text[at + 2] != u':'
        && (at == 0 || !isWordCharacter(text[at - 1])))
        return {true, windowsNames && isSlash(text[at + 2]) && opensAt(text, at) ? at : -1};
    const auto isHex = [&](qsizetype i) { return i < text.size() && QStringView(u"0123456789abcdefABCDEF").contains(text[i]); };
    if (c == u'%' && isHex(at + 1) && isHex(at + 2)) return {true, -1};
    // Any extension with a letter in it, so every format the app opens, now or later, and those it doesn't. Not "6.8.3".
    if (c == u'.')
        for (qsizetype i = at + 1; i < text.size() && isWordCharacter(text[i]); ++i)
            if (text[i].isLetter()) return {true, -1};
    return {};
}

// The end of "qrc:/...:12:5", when it names a file built into this program, or 0. Its text is ours, not the user's.
qsizetype builtInFileEnd(QStringView text, qsizetype at) {
    if (!text.mid(at).startsWith(u"qrc:/")) return 0;
    qsizetype end = at + 4;
    while (end < text.size() && (isWordCharacter(text[end]) || QStringView(u"/.-").contains(text[end]))) ++end;
    if (text.mid(at, end - at).contains(u"..")) return 0;
    if (!QFileInfo(u':' + text.mid(at + 4, end - at - 4).toString()).isFile()) return 0;
    for (qsizetype i = end; i < text.size() && (text[i] == u':' || text[i].isDigit()); ++i) if (text[i].isDigit()) end = i + 1;
    return end;
}

// ---- The log ----

struct Entry {
    QtMsgType type;
    QByteArray category;
    QString text;
    std::int64_t time;
    quint64 number; // the order they came in
};

// The app and the decoder have a log each, so a decoder that fails over and over can't push out the app's lines.
LogLimits logLimits(Process process) { return process == Process::App ? LogLimits{} : LogLimits{512 * 1024, 2}; }
QString logName(Process process) { return process == Process::App ? QStringLiteral("glancelot") : QStringLiteral("decoder"); }

// Never destroyed: the log thread and late messages may outlive main().
struct State {
    std::mutex mutex;
    std::condition_variable changed, idle;
    QList<Entry> queue;
    qsizetype queuedChars{};
    // Held back by the limits: the newest lines, and the number of those that are gone.
    QList<Entry> recent;
    quint64 leftOut{};
    bool holding{};              // one of the two isn't empty
    std::int64_t countTime{};    // when the line with that number is due
    std::int64_t lastHeldBack{};
    int flushing{};
    quint64 messages{};
    detail::LineLimit limit;
    std::int64_t lastTime{};     // of the last message that wasn't a repeat
    QtMsgType lastType{};
    QByteArray lastCategory;
    QString lastText;
    bool threadStarted{}, stopped{};
    Process process{};
    QString directory;
    bool verbose{};
    QtMessageHandler previous{};
};
std::atomic<State*> state{};
thread_local bool onLogThread = false;

void stopLogging(State* s) {
    s->stopped = true;
    s->holding = false;
    s->leftOut = 0;
    s->recent.clear();
    pendingLines = 0;
    s->queue.clear();
    s->idle.notify_all();
}

char levelLetter(QtMsgType type) {
    switch (type) {
    case QtDebugMsg: return 'D';
    case QtInfoMsg: return 'I';
    case QtWarningMsg: return 'W';
    case QtCriticalMsg: return 'E';
    default: return 'F';
    }
}

// `text` has no names in it any more.
QByteArray formatLine(Process process, QtMsgType type, const QByteArray& category, std::int64_t time, const QString& text) {
    Text<96> prefix;
    addTime(prefix, time);
    prefix.add(process == Process::App ? " app " : " decoder ");
    prefix.number(processId());
    prefix.add(' ');
    prefix.add(levelLetter(type));
    prefix.add(' ');
    return QByteArray(prefix.data, qsizetype(prefix.size)) + category + ": "
        + (text.size() > kMaxLoggedChars ? text.left(kMaxLoggedChars) + QStringLiteral(" [cut]") : text).toUtf8() + '\n';
}

void logThread(State* s) {
    onLogThread = true;
    LogFile file(s->directory, logLimits(s->process), logName(s->process));
    bool first = true;
    int failures = 0;
    std::unique_lock lock(s->mutex);
    for (;;) {
        const auto hurry = [s] { return s->flushing > 0 || writeNow; };
        while (s->queue.isEmpty() && !(s->holding && (hurry() || steadyMilliseconds() >= s->countTime))) {
            if (s->holding) s->changed.wait_for(lock, std::chrono::milliseconds(kPollMs)); else s->changed.wait(lock);
        }
        auto batch = std::exchange(s->queue, {});
        s->queuedChars = 0;
        int finished = int(batch.size());
        // During a flood, one line a second with the number left out. When it is over, and before a crash, the newest lines.
        quint64 leftOut = 0;
        QList<Entry> recent;
        if (const auto now = steadyMilliseconds(); s->holding && (hurry() || now >= s->countTime)) {
            leftOut = std::exchange(s->leftOut, 0);
            s->countTime = now + kHeldBackMs;
            if (hurry() || now - s->lastHeldBack >= kHeldBackMs) recent = std::exchange(s->recent, {});
            if (s->recent.isEmpty()) { s->holding = false; ++finished; }
        }
        lock.unlock();
        bool written = false;
        try {
            // In the order they came. The number goes where the lines are missing.
            qsizetype firstRecent = batch.size();
            if (!recent.isEmpty()) {
                firstRecent = std::lower_bound(batch.cbegin(), batch.cend(), recent.first(),
                    [](const Entry& a, const Entry& b) { return a.number < b.number; }) - batch.cbegin();
                batch += recent;
                std::sort(batch.begin() + firstRecent, batch.end(), [](const Entry& a, const Entry& b) { return a.number < b.number; });
            }
            QList<QByteArray> lines;
            lines.reserve(batch.size() + 2);
            const auto note = [&](const QString& text) {
                lines.append(formatLine(s->process, QtInfoMsg, "glancelot.diagnostics", batch.isEmpty() ? nowMilliseconds() : batch.first().time, text));
            };
            if (first && (leftOut || !batch.isEmpty())) note(QStringLiteral("Glancelot %1(Qt %2, %3, %4)").arg(crashSetup.version[0] ? QString::fromLatin1(crashSetup.version) + u' ' : QString(),
                QString::fromLatin1(qVersion()), QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture()));
            for (qsizetype i = 0; i <= batch.size(); ++i) {
                if (leftOut && i == firstRecent) note(QStringLiteral("%1 lines left out").arg(leftOut));
                if (i < batch.size()) lines.append(formatLine(s->process, batch[i].type, batch[i].category, batch[i].time, reducePaths(batch[i].text)));
            }
            written = file.append(lines);
        } catch (...) {} // out of memory: lose the lines, not the app
        if (written) first = false;
        failures = written ? 0 : failures + 1;
        lock.lock();
        if (failures >= kMaxFailures) { // a full disk or a read-only folder: stop trying
            stopLogging(s);
            return;
        }
        pendingLines -= finished;
        s->idle.notify_all();
    }
}

void enqueue(State* s, QtMsgType type, const char* category, const QString& text) {
    const std::lock_guard lock(s->mutex);
    if (s->stopped) return;
    const auto now = steadyMilliseconds();
    const QByteArray name = category ? category : "default";
    const bool important = type == QtCriticalMsg || type == QtFatalMsg;
    const bool repeated = !important && s->lastTime && now - s->lastTime < kRepeatMs && type == s->lastType && name == s->lastCategory && text == s->lastText;
    // Errors have no limit but memory: by then the log couldn't hold them all anyway. A fatal message always gets through.
    const bool accepted = type == QtFatalMsg || (important ? s->queuedChars < kMaxQueuedChars
        : !repeated && s->queue.size() < kMaxQueued && s->limit.take(now));
    if (!repeated) {
        // Names are removed from the whole message; a cut before that could take away what shows that it holds one.
        const bool isLong = text.size() > kMaxMessageChars;
        (accepted ? s->queue : s->recent).append({type, name, isLong ? reducePaths(text).left(kMaxMessageChars) : text, nowMilliseconds(), ++s->messages});
        s->lastTime = now;
        s->lastType = type;
        s->lastCategory = name;
        s->lastText = isLong ? QString() : text;
    }
    if (accepted) {
        s->queuedChars += s->queue.last().text.size();
        ++pendingLines;
    } else {
        if (repeated) ++s->leftOut;
        else if (s->recent.size() > kRecentLines) { s->recent.removeFirst(); ++s->leftOut; }
        s->lastHeldBack = now;
        if (s->holding) return;
        s->holding = true;
        s->countTime = now + kHeldBackMs;
        ++pendingLines;
    }
    if (type == QtFatalMsg) writeNow = true; // the process ends now: the lines held back go first, in the same step
    if (!s->threadStarted) {
        s->threadStarted = true;
        try { std::thread(logThread, s).detach(); }
        catch (...) { stopLogging(s); return; }
    }
    s->changed.notify_one();
}

void onMessage(QtMsgType type, const QMessageLogContext& context, const QString& text) {
    State* s = state;
    if (s->previous) s->previous(type, context, text);
    if (onLogThread) return;
    // Qt's own details can hold names that no rule recognises, such as a window's title.
    const bool detail = type == QtDebugMsg || type == QtInfoMsg;
    if (!detail || (s->verbose && context.category && std::strncmp(context.category, "glancelot.", 10) == 0)) {
        try { enqueue(s, type, context.category, text); } catch (...) {}
    }
#ifdef Q_OS_WIN
    if (type == QtFatalMsg) recordAbort(); // qFatal() ends the process right after this, past every handler
#endif
}

void setVariable(const char* name, const QString& value) {
#ifdef Q_OS_WIN
    // Not qputenv, which loses names outside the ANSI code page (see app/startup_environment.cpp).
    _wputenv_s(QString::fromLatin1(name).toStdWString().c_str(), value.toStdWString().c_str());
#else
    qputenv(name, QFile::encodeName(value));
#endif
}
} // namespace

QString reducePaths(const QString& text) {
#ifdef Q_OS_WIN
    return detail::reducePaths(text, true);
#else
    return detail::reducePaths(text, false);
#endif
}

QString detail::reducePaths(const QString& message, bool windowsNames) {
    const QStringView text(message);
    QString kept;        // up to `from`
    qsizetype from = 0, at = 0;
    Place place;
    while (at < text.size()) {
        if (const auto end = opensAt(text, at) ? builtInFileEnd(text, at) : 0) {
            kept += text.mid(from, end - from);
            from = at = end;
            continue;
        }
        place = placeAt(text, at, windowsNames);
        if (place.found) break;
        ++at;
    }
    // Everything from the first such place goes. Where the name may have started earlier, so does the text before it.
    if (!place.found) kept += text.mid(from);
    else if (place.start >= from) kept += text.mid(from, place.start - from);
    for (QChar& c : kept) if (c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph) c = u' ';
    while (place.found && !kept.isEmpty() && (kept.back().isSpace() || QStringView(u"\"'`([<").contains(kept.back()))) kept.chop(1);
    kept = kept.trimmed();
    if (!place.found) return kept;
    return kept.isEmpty() ? QStringLiteral("[text removed]") : kept + QStringLiteral(" [rest removed]");
}

// The same as isSupportedImage(), which a test checks. Its library would add the 2.5 MB buffer of the performance trace to
// the decoder, and about 3 ms to every start of it.
constexpr QStringView kPhotoTypes[] = {
    u"gif", u"webp", u"apng", u"jpg", u"jpeg", u"png", u"bmp", u"tga", u"ico", u"tif", u"tiff", u"dng", u"cr2", u"cr3",
    u"nef", u"nrw", u"arw", u"sr2", u"raf", u"orf", u"rw2", u"pef", u"iiq"};

QString forLog(const QString& path) {
    const QString type = path.mid(path.lastIndexOf(u'.') + 1).toLower();
    if (type.size() == path.size() || std::find(std::begin(kPhotoTypes), std::end(kPhotoTypes), type) == std::end(kPhotoTypes)) return QStringLiteral("<path>");
    return QStringLiteral("<path %1>").arg(type); // no dot, or reducePaths() takes it for a name
}

LogFile::LogFile(const QString& directory, LogLimits limits, const QString& name) : directory(directory), name(name), limits(limits) {}

QString LogFile::filePath(int index) const {
    return directory + u'/' + name + (index == 0 ? QStringLiteral(".log") : QStringLiteral(".%1.log").arg(index));
}

bool LogFile::write(const QByteArray& bytes) {
#ifdef Q_OS_WIN
    const auto path = QDir::toNativeSeparators(filePath(0)).toStdWString();
#else
    const auto path = QFile::encodeName(filePath(0));
#endif
    return appendBytes(path.data(), bytes.constData(), size_t(bytes.size()), limits.fileBytes);
}

// Under the lock. When the current file can't be moved away, it is full and stays as it is.
bool LogFile::rotate() {
    for (int index = limits.files - 1; index > 0; --index) {
#ifdef Q_OS_WIN
        const auto from = QDir::toNativeSeparators(filePath(index - 1)).toStdWString(), to = QDir::toNativeSeparators(filePath(index)).toStdWString();
        const bool moved = MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
        const bool moved = ::rename(QFile::encodeName(filePath(index - 1)).constData(), QFile::encodeName(filePath(index)).constData()) == 0;
#endif
        if (index == 1 && !moved) return false;
    }
    return true;
}

bool LogFile::append(const QList<QByteArray>& lines) {
#ifdef Q_OS_WIN
    makeFolders(QDir::toNativeSeparators(directory).toStdWString().c_str());
#else
    makeFolders(QFile::encodeName(directory).constData());
#endif
    FileLock lock(filePath(0) + QStringLiteral(".lock"));
    // Another process holds the lock for the length of one write. A folder that can't be written fails at once.
    for (int attempt = 0; !lock.acquire(0); ++attempt) {
        if (!lock.contended() || attempt >= 400) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5)); // sleep-ok: the log thread waits its turn
    }
    const qint64 limit = limits.fileBytes - kCrashReserve;
    qint64 size = QFileInfo(filePath(0)).size();
    QByteArray chunk;
    for (const auto& line : lines) {
        if (size + chunk.size() + line.size() > limit) {
            if (!chunk.isEmpty() && !write(chunk)) return false;
            chunk.clear();
            if (!rotate()) return false;
            size = 0;
        }
        chunk += line;
    }
    return chunk.isEmpty() || write(chunk);
}

Session::Session(Process process, const QString& configDirectory) {
    if (state.load()) return; // one per process
    const QString directory = process == Process::App
        ? QDir::cleanPath(QFileInfo(configDirectory).absoluteFilePath()) + QStringLiteral("/diagnostics")
        : qEnvironmentVariable(kFolderVariable);
    if (configDirectory.isEmpty() && process == Process::App) return;
    if (!QDir::isAbsolutePath(directory)) return;
    const QString version = process == Process::App ? QCoreApplication::applicationVersion() : qEnvironmentVariable(kVersionVariable);
    if (process == Process::App) { setVariable(kFolderVariable, directory); setVariable(kVersionVariable, version); }

#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(directory).toStdWString();
#else
    const auto native = QFile::encodeName(directory);
#endif
    if (size_t(native.size()) >= kMaxNativePath) return;
    std::memcpy(crashSetup.folder, native.data(), size_t(native.size()) * sizeof(NativeChar));
    crashSetup.folderLength = size_t(native.size());
    crashSetup.files = process == Process::App ? kAppCrashFiles : kDecoderCrashFiles;
    qstrncpy(crashSetup.log, (logName(process) + QStringLiteral(".log")).toLatin1().constData(), sizeof(crashSetup.log));
    crashSetup.logBytes = logLimits(process).fileBytes;
    qstrncpy(crashSetup.process, process == Process::App ? "app" : "decoder", sizeof(crashSetup.process));
    qstrncpy(crashSetup.version, version.toLatin1().constData(), sizeof(crashSetup.version));

    auto* s = new State;
    s->process = process;
    s->directory = directory;
    s->verbose = !qEnvironmentVariableIsEmpty("QT_LOGGING_RULES") || !qEnvironmentVariableIsEmpty("QT_LOGGING_CONF");
    state = s;
    s->previous = qInstallMessageHandler(onMessage);
    installCrashHandler();

    const QByteArray crash = qgetenv(kCrashVariable);
    if (!crash.isEmpty() && crash.startsWith(QByteArray(crashSetup.process) + ':')) detail::crash(crash.mid(crash.indexOf(':') + 1));
}

Session::~Session() {
    if (State* s = state) {
        detail::flush(300);
        const std::lock_guard lock(s->mutex);
        s->stopped = true; // a safe-mode session deletes its folder next; nothing may bring it back
    }
}

QString folder() {
    const State* s = state;
    return s && s->process == Process::App ? s->directory : QString();
}

namespace detail {
bool LineLimit::take(qint64 now) {
    allowance = std::min(kBurst, allowance + kPerSecond * double(now - last) / 1000);
    last = now;
    if (allowance < 1) return false;
    allowance -= 1;
    return true;
}

bool flush(int milliseconds) {
    State* s = state;
    if (!s) return true;
    std::unique_lock lock(s->mutex);
    ++s->flushing;
    s->changed.notify_one();
    const bool done = s->idle.wait_for(lock, std::chrono::milliseconds(milliseconds), [] { return pendingLines.load() <= 0; });
    --s->flushing;
    return done;
}

void setCrashWriterForTest(void (*writer)()) { testWriter = writer; }

namespace {
#ifdef Q_OS_WIN
#pragma warning(push)
#pragma warning(disable : 4702 4717) // endless on purpose
#endif
int overflow(volatile const char* previous, int depth) {
    volatile char block[4096];
    block[0] = char(previous ? previous[0] + 1 : 0);
    if (depth < 0) return 0;
    return overflow(block, depth + 1) + block[0];
}
#ifdef Q_OS_WIN
#pragma warning(pop)
#endif
}

void crash(const QByteArray& kind) {
    if (kind == "access") { int* volatile nowhere = nullptr; *static_cast<volatile int*>(nowhere) = 1; }
    if (kind == "abort") std::abort();
    if (kind == "fatal") qFatal("deliberate test crash");
    if (kind == "throw") throw std::runtime_error("deliberate test crash");
    if (kind == "overflow") overflow(nullptr, 0);
}
}
}
