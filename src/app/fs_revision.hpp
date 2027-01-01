#pragma once
// FS-WATCH-01 private worker-only identity/revision probes. Never call on the GUI thread.
#include "../core/system_path.hpp"
#include <QString>
#include <QDir>
#include <QHash>
#include <QSet>
#include "../core/same_file.hpp"
#include <filesystem>
#include <optional>
#include <utility>
#include <stop_token>
#include <cstdint>
#ifdef GLANCELOT_FS_WATCH_TESTING
#include <functional>
#endif
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#include <fcntl.h>
#endif

namespace fs_watch {
#ifdef GLANCELOT_FS_WATCH_TESTING
// Copied at model construction; measures the actual GUI publication callback.
struct ModelPublicationStats {
    qint64 totalMs{},identityMs{},mergeMs{},mergeScanMs{},resetMs{},projectionMs{},selectionMs{};
    qsizetype rows{},observedIdentities{},acceptedIdentities{};
    bool complete{},applied{},filtered{};
};
inline thread_local std::function<void(const ModelPublicationStats&)> modelPublicationTiming;
#endif
inline std::filesystem::path native(const QString& path) {
#ifdef Q_OS_WIN
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(path.toUtf8().constData());
#endif
}
inline QString display(const std::filesystem::path& path) {
#ifdef Q_OS_WIN
    return QDir::fromNativeSeparators(QString::fromStdWString(path.wstring()));
#else
    return QString::fromUtf8(path.c_str());
#endif
}
inline QString key(const QString& path) {
    auto result=QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    result=result.toCaseFolded();
#endif
    return result;
}
struct Revision {
    std::uint64_t volume{}, object{}, size{}, modified{}, changed{}, born{};
    std::uint32_t links{};
    bool known{}, directory{}, link{}, regular{};
    bool operator==(const Revision&) const = default;
    QString identity() const {
        if(!known || !object || !born || link || (!directory && links!=1))return {};
        return QString::number(volume,16)+':'+QString::number(object,16)+':'+QString::number(born,16);
    }
};
// What a command compares with the file that has the name when it runs.
inline glancelot::SeenFile seenFile(const Revision& revision) {
    return {{revision.volume,revision.object},revision.born,revision.changed,std::int64_t(revision.modified),
        revision.directory&&!revision.link?0:revision.size,revision.directory,revision.link,revision.known};
}
// Whether two looks, each at its own name, saw one item that was renamed in between. Hard links, reparse points and unknown
// identities are ambiguous. Where the creation time goes to the next file with a name (same_file.hpp), another one doesn't make it
// another item, as long as its contents are the same: some shares give out a number again.
inline bool renamedItem(const Revision& before,const Revision& after,bool bornTravels=glancelot::detail::kBornTravels) {
    if(before.identity().isEmpty()||after.identity().isEmpty()||before.directory!=after.directory||
       before.volume!=after.volume||before.object!=after.object)return false;
    return before.born==after.born||(bornTravels&&before.changed&&after.changed&&before.size==after.size&&before.modified==after.modified);
}
// Some drives make the numbers up and change them while nothing happens to the file, and everything that compares two looks would
// take that for another file. Then the number of the earlier look stays. `unsure` is asked only when it matters.
template<class Unsure> void keepNumber(Revision& now,const Revision& before,Unsure&& unsure) {
    if(now.object==before.object||!now.changed)return;
    auto same=now;same.object=before.object;
    if(same==before&&unsure())now.object=before.object;
}
// `path` goes to the system as it is: the caller knows that no name in it needs the other form, or that it has it already.
inline Revision probeAsGiven(const std::filesystem::path& path) {
    Revision result;
#ifdef Q_OS_WIN
    const HANDLE handle=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return result;
    BY_HANDLE_FILE_INFORMATION info{};
    if(GetFileInformationByHandle(handle,&info)) {
        result.known=true;result.volume=info.dwVolumeSerialNumber;
        result.object=(std::uint64_t(info.nFileIndexHigh)<<32)|info.nFileIndexLow;
        result.size=(std::uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
        result.modified=(std::uint64_t(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime;
        result.born=(std::uint64_t(info.ftCreationTime.dwHighDateTime)<<32)|info.ftCreationTime.dwLowDateTime;
        result.links=info.nNumberOfLinks;
        result.directory=(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        result.link=(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)!=0;
        result.regular=!result.directory&&!result.link&&GetFileType(handle)==FILE_TYPE_DISK;
        FILE_BASIC_INFO basic{};
        if(GetFileInformationByHandleEx(handle,FileBasicInfo,&basic,sizeof(basic)))
            result.changed=std::uint64_t(basic.ChangeTime.QuadPart);
    }
    CloseHandle(handle);
#else
    struct stat info{};
    if(::lstat(path.c_str(),&info)==0) {
        result.known=true;result.volume=std::uint64_t(info.st_dev);result.object=std::uint64_t(info.st_ino);
        result.size=std::uint64_t(info.st_size);result.links=std::uint32_t(info.st_nlink);
        result.modified=std::uint64_t(info.st_mtim.tv_sec)*1000000000ULL+std::uint64_t(info.st_mtim.tv_nsec);
        result.changed=std::uint64_t(info.st_ctim.tv_sec)*1000000000ULL+std::uint64_t(info.st_ctim.tv_nsec);
        result.directory=S_ISDIR(info.st_mode);result.link=S_ISLNK(info.st_mode);result.regular=S_ISREG(info.st_mode);
#ifdef Q_OS_LINUX
        struct statx extended{};
        if(::statx(AT_FDCWD,path.c_str(),AT_SYMLINK_NOFOLLOW,STATX_BTIME,&extended)==0&&(extended.stx_mask&STATX_BTIME))
            result.born=std::uint64_t(extended.stx_btime.tv_sec)*1000000000ULL+std::uint64_t(extended.stx_btime.tv_nsec);
#endif
    }
#endif
    return result;
}
inline Revision probe(const std::filesystem::path& path) {
    std::filesystem::path made;return probeAsGiven(glancelot::detail::systemPath(path,made));
}
// Scope membership belongs to the resolved directory, while callers retain the
// requested alias spelling. Ordinary entries still use the no-follow probe.
inline Revision directoryProbe(const std::filesystem::path& path,Revision* source=nullptr,
                               std::filesystem::path* resolved=nullptr) {
    const auto entry=probe(path);if(source)*source=entry;
    std::error_code error;const auto target=std::filesystem::canonical(glancelot::detail::systemPath(path),error);
    if(resolved)*resolved=error?std::filesystem::path{}:target;
    return error?Revision{}:probe(target);
}
struct Entry { QString path; Revision revision; bool operator==(const Entry&) const = default; };
inline constexpr std::size_t IdentityByteBudget=16*1024*1024;
inline std::size_t entryBytes(const QString& path) {
    // Both UTF-16 path/key spellings plus conservative node/string allocator cost.
    return std::size_t(path.size())*4+sizeof(Entry)+128;
}
struct Snapshot {
    QString directory;
    Revision revision,entryRevision;
    QHash<QString,Entry> entries;
    bool complete{}, missing{}, cancelled{};
};
// A partial/unreadable snapshot is never evidence that an entry was deleted.
// Limit counts all directory entries, including unsupported files and links.
inline Snapshot snapshot(const QString& directory, std::stop_token stop={}, std::size_t limit=20000,
                         std::size_t byteLimit=IdentityByteBudget
#ifdef GLANCELOT_FS_WATCH_TESTING
                         ,const std::function<void()>& afterEnumeration={}
#endif
                         ) {
    Snapshot result;result.directory=directory;
    if(stop.stop_requested()){result.cancelled=true;return result;}
    const auto path=native(directory);Revision sourceRevision;std::filesystem::path resolved;
    result.revision=directoryProbe(path,&sourceRevision,&resolved);result.entryRevision=sourceRevision;
    std::error_code error;
    std::filesystem::directory_iterator it(glancelot::detail::systemPath(resolved.empty()?path:resolved),error),end;
    if(error) {result.missing=error==std::errc::no_such_file_or_directory;return result;}
    bool readable=result.revision.known&&result.revision.directory&&!result.revision.link;
    std::size_t count=0,bytes=0;
    for(;it!=end;it.increment(error)) {
        if(error)return result;
        if(stop.stop_requested()){result.cancelled=true;return result;}
        if(count++==limit)return result;
        const auto name=QDir(directory).filePath(display(it->path().filename()));const auto cost=entryBytes(name);
        if(cost>byteLimit-bytes)return result;
        bytes+=cost;
        // The iterator's paths begin with the folder as it was opened, in the right form already. Only the entry's own name and the
        // length are new.
        const auto& entryPath=it->path();
        const auto revision=glancelot::detail::entryNeedsOtherForm(entryPath)?probe(entryPath):probeAsGiven(entryPath);
        readable=readable&&revision.known;
        result.entries.insert(key(name),Entry{name,revision});
    }
    // A membership change during enumeration makes rename/deletion inference
    // unsafe even when every individual probe succeeded.
#ifdef GLANCELOT_FS_WATCH_TESTING
    if(afterEnumeration)afterEnumeration();
#endif
    const auto finalRevision=directoryProbe(path);
    const bool stableAlias=sourceRevision==probe(path);
    result.complete=readable&&stableAlias&&finalRevision==result.revision&&!error&&!stop.stop_requested();
    result.cancelled=stop.stop_requested();
    return result;
}
// keepNumber() for everything in `now`. Worker only.
inline void keepNumbers(Snapshot& now,const Snapshot& before) {
    std::optional<bool> known; // one folder, one volume
    const auto unsure=[&]{
        if(!known)known=glancelot::detail::numbersOf(native(now.directory+QStringLiteral("/.")))==glancelot::detail::Numbers::Unsure;
        return *known;
    };
    keepNumber(now.revision,before.revision,unsure);keepNumber(now.entryRevision,before.entryRevision,unsure);
    for(auto it=now.entries.begin();it!=now.entries.end();++it) {
        const auto old=before.entries.constFind(it.key());
        if(old!=before.entries.cend())keepNumber(it->revision,old->revision,unsure);
    }
}
// Match only unique items in two complete snapshots, by renamedItem().
inline QHash<QString,QString> renames(const Snapshot& before,const Snapshot& after,bool bornTravels=glancelot::detail::kBornTravels) {
    QHash<QString,QString> result;
    if(!before.complete||!after.complete)return result;
    using Number=std::pair<std::uint64_t,std::uint64_t>;
    QHash<Number,const Entry*> oldNames,newNames;QSet<Number> ambiguous;
    auto collect=[&](const auto& entries,auto& names) {
        for(const auto& entry:entries) {
            if(entry.revision.identity().isEmpty())continue;
            const Number number{entry.revision.volume,entry.revision.object};
            if(names.contains(number))ambiguous.insert(number);else names.insert(number,&entry);
        }
    };
    collect(before.entries,oldNames);collect(after.entries,newNames);
    for(auto it=oldNames.cbegin();it!=oldNames.cend();++it) {
        const auto* to=newNames.value(it.key());
        if(!to||ambiguous.contains(it.key())||!renamedItem(it.value()->revision,to->revision,bornTravels))continue;
        if(key(it.value()->path)!=key(to->path))result.insert(key(it.value()->path),to->path);
    }
    return result;
}
}
