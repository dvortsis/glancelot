#include "diagnostics.hpp"
#include "file_lock.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QSysInfo>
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
    int files{};
};
CrashSetup crashSetup;
std::atomic<void (*)()> testWriter{};
std::atomic<int> pendingLines{}; // queued or being written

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
    explicit CrashName(int index) {
        add(crashSetup.process);
        add("-crash-");
        number(std::uint64_t(index) + 1);
#ifdef Q_OS_WIN
        add(".dmp");
#else
        add(".txt");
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

// `file` is null when no crash file could be opened.
template <size_t N> void finishCrashLine(Text<N>& line, const char* file) {
    if (crashSetup.version[0]) { line.add(", version "); line.add(crashSetup.version); }
    line.add(file ? "; details in " : "; no crash file");
    if (file) line.add(file);
    line.add('\n');
    appendBytes(CrashPath("glancelot.log").data, line.data, line.size, LogLimits{}.fileBytes);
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

HANDLE openCrashFile(Text<40>& chosen) {
    constexpr DWORD access = GENERIC_WRITE | DELETE;
    for (int i = 0; i < crashSetup.files; ++i) {
        const CrashName name(i);
        const HANDLE file = CreateFileW(CrashPath(name.data).data, access, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) { chosen = name; return file; }
    }
    // All are taken: replace the oldest, or the next oldest if another process is writing that one.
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
        const CrashName name(oldest);
        const HANDLE file = CreateFileW(CrashPath(name.data).data, access, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) { chosen = name; return file; }
    }
    return INVALID_HANDLE_VALUE;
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
            for (ULONG64 UNALIGNED& value : stream->ExceptionRecord.ExceptionInformation) value = allowed(value);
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
    for (int waited = 0; pendingLines.load() > 0 && waited < kCrashFlushMs; waited += 5) Sleep(5); // sleep-ok: the log thread is still running
    makeFolders(crashSetup.folder);
    Text<40> name;
    const HANDLE file = openCrashFile(name);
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
    finishCrashLine(line, file == INVALID_HANDLE_VALUE ? nullptr : name.data);
    if (const auto replaced = testWriter.load()) replaced();
    if (file == INVALID_HANDLE_VALUE) return;
    if (writeMinidump(file)) {
        FILE_DISPOSITION_INFO keep{FALSE};
        SetFileInformationByHandle(file, FileDispositionInfo, &keep, sizeof(keep));
    }
    CloseHandle(file);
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
    void flush() {
        if (file >= 0 && text.size && total + std::int64_t(text.size) <= kMaxCrashFileBytes && ::write(file, text.data, text.size) > 0)
            total += std::int64_t(text.size);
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
    for (ssize_t got; (got = read(file, chunk, sizeof(chunk))) > 0;) {
        for (ssize_t i = 0; i < got; ++i) {
            if (chunk[i] != '\n') { if (length + 1 < sizeof(line)) line[length++] = chunk[i]; continue; }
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
                size_t size = 0;
                for (; name[size] && size + 1 < sizeof(entry.name); ++size) entry.name[size] = name[size];
                modules[moduleCount++] = entry;
            }
            length = 0;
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

int openCrashFile(Text<40>& chosen) {
    constexpr int flags = O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC;
    int oldest = -1;
    timespec oldestTime{};
    for (int i = 0; i < crashSetup.files; ++i) {
        const CrashName name(i);
        const CrashPath path(name.data);
        const int file = open(path.data, flags, 0600);
        if (file >= 0) { chosen = name; return file; }
        struct stat info{};
        if (stat(path.data, &info) != 0) continue;
        const bool older = info.st_mtim.tv_sec < oldestTime.tv_sec
            || (info.st_mtim.tv_sec == oldestTime.tv_sec && info.st_mtim.tv_nsec < oldestTime.tv_nsec);
        if (oldest < 0 || older) { oldest = i; oldestTime = info.st_mtim; }
    }
    if (oldest < 0) return -1;
    const CrashName name(oldest);
    const CrashPath path(name.data);
    unlink(path.data);
    chosen = name;
    return open(path.data, flags, 0600);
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
    for (int waited = 0; pendingLines.load() > 0 && waited < kCrashFlushMs; waited += 5) {
        const timespec pause{0, 5000000};
        nanosleep(&pause, nullptr); // sleep-ok: the log thread is still running
    }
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
    Text<40> name;
    Report report{openCrashFile(name)};
    Text<512> line;
    addCrashPrefix(line);
    line.add(crashReason(signal));
    line.add(" in ");
    if (!addAddress(line, instruction)) line.add("unknown code");
    finishCrashLine(line, report.file < 0 ? nullptr : name.data);
    if (const auto replaced = testWriter.load()) replaced();
    if (report.file < 0) return;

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
}

void endWithSignal(int signal) {
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    sigaction(signal, &action, nullptr);
    raise(signal); // blocked in the crash handler, so it ends the process, with a core where the system keeps them, on return
}

// The file took too long, for example on a dead network drive: end the process with the signal it crashed with.
void onCrashTimeout(int) {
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

// The photo extension whose dot is at `dot`, or nothing. ".jpg" counts, ".jpgs" and ".log" do not.
QStringView photoExtension(QStringView text, qsizetype dot) {
    static constexpr const char* known[] = {"jpg", "jpeg", "jpe", "jfif", "png", "gif", "webp", "tif", "tiff", "bmp", "tga", "ico", "wbmp",
        "heic", "heif", "hif", "avif", "jxl", "jp2", "psd", "svg", "xmp", "dng", "cr2", "cr3", "crw", "nef", "nrw", "arw", "srf", "sr2",
        "raf", "orf", "rw2", "pef", "ptx", "srw", "x3f", "raw", "rwl", "3fr", "iiq", "mrw", "erf", "kdc", "dcr", "mos", "mov", "mp4", "csv"};
    if (dot < 0 || dot >= text.size() || text[dot] != u'.') return {};
    qsizetype end = dot + 1;
    while (end < text.size() && isWordCharacter(text[end])) ++end;
    const auto extension = text.mid(dot + 1, end - dot - 1);
    for (const char* candidate : known)
        if (extension.compare(QLatin1String(candidate), Qt::CaseInsensitive) == 0) return text.mid(dot, end - dot);
    return {};
}

struct LastExtension { QString text; qsizetype end = -1; };
LastExtension lastPhotoExtension(QStringView text) {
    for (qsizetype dot = text.lastIndexOf(u'.'); dot >= 0; dot = dot > 0 ? text.lastIndexOf(u'.', dot - 1) : -1) {
        const auto extension = photoExtension(text, dot);
        if (!extension.isEmpty()) return {extension.toString().toLower(), dot + extension.size()};
    }
    return {};
}

QString placeholder(const QString& extension) {
    return extension.isEmpty() ? QStringLiteral("<path>") : QStringLiteral("<path ") + extension + u'>';
}

// Text without a path in it can still hold a bare photo name, spaces included ("My cat.jpg"). Where such a name starts is
// unknown, so everything back to the last ": " or quote goes with it.
QString reduceNames(QStringView text) {
    const auto last = lastPhotoExtension(text);
    if (last.end < 0) return text.toString();
    const qsizetype dot = last.end - last.text.size();
    if (dot == 0 || text[dot - 1].isSpace()) return reduceNames(text.first(dot)) + text.mid(dot).toString(); // ".jpg" on its own
    qsizetype begin = dot;
    while (begin > 0 && !QStringView(u"\"'`").contains(text[begin - 1]) && !(begin > 1 && text[begin - 1] == u' ' && text[begin - 2] == u':')) --begin;
    return reduceNames(text.first(begin)) + placeholder(last.text) + text.mid(last.end).toString();
}

bool startsPath(QStringView text, qsizetype at) {
    const auto rest = text.mid(at);
    const QChar before = at > 0 ? text[at - 1] : QChar(u' ');
    if (rest.startsWith(u"file:", Qt::CaseInsensitive) || rest.startsWith(u"image:/", Qt::CaseInsensitive)) return !isWordCharacter(before);
    if (rest.size() >= 3 && rest[0].isLetter() && rest[1] == u':' && isSlash(rest[2])) return !isWordCharacter(before);
    if (rest.size() < 2) return false;
    if (rest[0] == u'~' && isSlash(rest[1])) return true;
    if (rest[0] == u'\\' && rest[1] == u'\\') return true;
    if (rest[0] == u'/') return !rest[1].isSpace() && !isWordCharacter(before);
    return false;
}

// The end of a file of the app itself at the start of `text`, or 0.
qsizetype ownFileEnd(QStringView text, const QString& appDirectory) {
    if (appDirectory.isEmpty() || text.size() <= appDirectory.size()) return 0;
    for (qsizetype i = 0; i < appDirectory.size(); ++i) {
        if (isSlash(text[i]) && isSlash(appDirectory[i])) continue;
#ifdef Q_OS_WIN
        if (text[i].toCaseFolded() != appDirectory[i].toCaseFolded()) return 0;
#else
        if (text[i] != appDirectory[i]) return 0;
#endif
    }
    if (!isSlash(text[appDirectory.size()])) return 0;
    qsizetype end = appDirectory.size();
    while (end < text.size() && (isWordCharacter(text[end]) || QStringView(u"/\\.-+").contains(text[end]))) ++end;
    const auto name = text.first(end);
    if (name.contains(u"..")) return 0;
    for (const auto extension : {u".dll", u".exe", u".qml", u".js", u".mjs", u".so"})
        if (name.endsWith(QStringView(extension), Qt::CaseInsensitive)) return end;
    return 0;
}

QString reduceLine(QStringView line, const QString& appDirectory) {
    QString out;
    qsizetype kept = 0;
    for (qsizetype at = 0; at < line.size();) {
        if (line.mid(at).startsWith(u"qrc:")) { // the app's own interface files
            at += 4;
            while (at < line.size() && (isWordCharacter(line[at]) || QStringView(u"/.-").contains(line[at]))) ++at;
            continue;
        }
        if (!startsPath(line, at)) { ++at; continue; }
        out += reduceNames(line.mid(kept, at - kept));
        qsizetype prefix = 0;
        if (line.mid(at).startsWith(u"file://", Qt::CaseInsensitive)) {
            prefix = 7;
            // file:///C:/... has a slash that is not part of the path.
            if (line.size() > at + 9 && line[at + 7] == u'/' && line[at + 9] == u':') prefix = 8;
        }
        if (const auto own = ownFileEnd(line.mid(at + prefix), appDirectory)) {
            out += QStringLiteral("<app>") + line.mid(at + prefix + appDirectory.size(), own - appDirectory.size()).toString();
            at = kept = at + prefix + own;
            continue;
        }
        // Someone's file. A quoted path ends at the last such quote on the line, since a name may hold a quote. Otherwise
        // it ends after the last photo extension, if an explanation follows, or else at the end of the line.
        const auto rest = line.mid(at);
        const auto extension = lastPhotoExtension(rest);
        const QChar quote = at > 0 ? line[at - 1] : QChar(u' ');
        qsizetype end = rest.size();
        if (QStringView(u"\"'`").contains(quote) && rest.lastIndexOf(quote) > 0) end = rest.lastIndexOf(quote);
        else if (extension.end > 0 && rest.mid(extension.end).startsWith(u": ")) end = extension.end;
        out += placeholder(extension.text);
        at = kept = at + end;
    }
    return out + reduceNames(line.mid(kept));
}

// ---- The log ----

struct Entry {
    QtMsgType type;
    QByteArray category;
    QString text;
    std::int64_t time;
};

// Never destroyed: the log thread and late messages may outlive main().
struct State {
    std::mutex mutex;
    std::condition_variable changed, idle;
    QList<Entry> queue;
    quint64 dropped{};
    bool threadStarted{}, stopped{};
    Process process{};
    QString directory;
    bool verbose{};
    QtMessageHandler previous{};
};
std::atomic<State*> state{};
thread_local bool onLogThread = false;

char levelLetter(QtMsgType type) {
    switch (type) {
    case QtDebugMsg: return 'D';
    case QtInfoMsg: return 'I';
    case QtWarningMsg: return 'W';
    case QtCriticalMsg: return 'E';
    default: return 'F';
    }
}

QByteArray formatLine(Process process, const Entry& entry, const QString& appDirectory) {
    Text<96> prefix;
    addTime(prefix, entry.time);
    prefix.add(process == Process::App ? " app " : " decoder ");
    prefix.number(processId());
    prefix.add(' ');
    prefix.add(levelLetter(entry.type));
    prefix.add(' ');
    QString text = reducePaths(entry.text, appDirectory);
    if (text.size() > kMaxLoggedChars) text = text.left(kMaxLoggedChars) + QStringLiteral(" [cut]");
    return QByteArray(prefix.data, qsizetype(prefix.size)) + entry.category + ": " + text.toUtf8() + '\n';
}

// Without QCoreApplication, which may not exist yet or any more.
QString ownDirectory() {
#ifdef Q_OS_WIN
    wchar_t path[kMaxNativePath];
    const DWORD size = GetModuleFileNameW(nullptr, path, DWORD(kMaxNativePath));
    return size && size < kMaxNativePath ? QFileInfo(QString::fromWCharArray(path, int(size))).path() : QString();
#else
    return QFileInfo(QFile::symLinkTarget(QStringLiteral("/proc/self/exe"))).path();
#endif
}

void logThread(State* s) {
    onLogThread = true;
    LogFile file(s->directory);
    const QString appDirectory = ownDirectory();
    bool first = true;
    int failures = 0;
    std::unique_lock lock(s->mutex);
    for (;;) {
        s->changed.wait(lock, [s] { return !s->queue.isEmpty(); });
        const auto batch = std::exchange(s->queue, {});
        const auto dropped = std::exchange(s->dropped, 0);
        lock.unlock();
        bool written = false;
        try {
            QList<QByteArray> lines;
            lines.reserve(batch.size() + 2);
            const auto note = [&](const QString& text) {
                lines.append(formatLine(s->process, {QtInfoMsg, "glancelot.diagnostics", text, batch.first().time}, appDirectory));
            };
            if (first) note(QStringLiteral("Glancelot %1(Qt %2, %3, %4)").arg(crashSetup.version[0] ? QString::fromLatin1(crashSetup.version) + u' ' : QString(),
                QString::fromLatin1(qVersion()), QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture()));
            for (const auto& entry : batch) lines.append(formatLine(s->process, entry, appDirectory));
            if (dropped) note(QStringLiteral("%1 more messages came too fast and were left out").arg(dropped));
            written = file.append(lines);
        } catch (...) {} // out of memory: lose the lines, not the app
        if (written) first = false;
        failures = written ? 0 : failures + 1;
        lock.lock();
        if (failures >= kMaxFailures) { // a full disk or a read-only folder: stop trying
            s->stopped = true;
            pendingLines = 0;
            s->queue.clear();
            s->idle.notify_all();
            return;
        }
        pendingLines -= int(batch.size());
        s->idle.notify_all();
    }
}

void enqueue(State* s, QtMsgType type, const char* category, const QString& text) {
    const std::lock_guard lock(s->mutex);
    if (s->stopped) return;
    if (s->queue.size() >= kMaxQueued) { ++s->dropped; return; }
    s->queue.append({type, category ? category : "default", text.size() > kMaxMessageChars ? text.left(kMaxMessageChars) : text, nowMilliseconds()});
    ++pendingLines;
    if (!s->threadStarted) {
        s->threadStarted = true;
        try { std::thread(logThread, s).detach(); }
        catch (...) { s->stopped = true; pendingLines = 0; s->queue.clear(); return; }
    }
    s->changed.notify_one();
}

void onMessage(QtMsgType type, const QMessageLogContext& context, const QString& text) {
    State* s = state;
    if (s->previous) s->previous(type, context, text);
    if (onLogThread) return;
    if (s->verbose || (type != QtDebugMsg && type != QtInfoMsg)) {
        try { enqueue(s, type, context.category, text); } catch (...) {}
    }
    if (type == QtFatalMsg) {
        detail::flush(kCrashFlushMs);
#ifdef Q_OS_WIN
        recordAbort(); // qFatal() ends the process right after this, past every handler
#endif
    }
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

QString reducePaths(const QString& text, const QString& appDirectory) {
    QStringList lines;
    for (const auto line : QStringView(text).split(u'\n')) {
        QString reduced = reduceLine(line, appDirectory);
        for (QChar& c : reduced) if (c.category() == QChar::Other_Control) c = u' ';
        reduced = reduced.trimmed();
        if (!reduced.isEmpty()) lines.append(reduced);
    }
    return lines.join(QStringLiteral(" | "));
}

QString forLog(const QString& path) {
    const qsizetype dot = path.lastIndexOf(u'.');
    const auto extension = photoExtension(path, dot);
    return placeholder(dot + extension.size() == path.size() ? extension.toString().toLower() : QString());
}

LogFile::LogFile(const QString& directory, LogLimits limits) : directory(directory), limits(limits) {}

QString LogFile::filePath(int index) const {
    return directory + (index == 0 ? QStringLiteral("/glancelot.log") : QStringLiteral("/glancelot.%1.log").arg(index));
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

namespace detail {
bool flush(int milliseconds) {
    State* s = state;
    if (!s) return true;
    std::unique_lock lock(s->mutex);
    return s->idle.wait_for(lock, std::chrono::milliseconds(milliseconds), [] { return pendingLines.load() <= 0; });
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
