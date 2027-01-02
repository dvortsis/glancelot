#pragma once
// FS-WATCH-01 private worker-only identity/revision probes. Never call on the GUI thread.
#include "../core/link_policy.hpp"
#include "../core/system_path.hpp"
#include <QString>
#include <QDir>
#include <QHash>
#include <QSet>
#include "../core/same_file.hpp"
#include <initializer_list>
#include <string_view>
#include <vector>
#include <filesystem>
#include <memory>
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
// The rule for a file between two looks, here and for compared photos (compare_follow.cpp).
namespace follow {
inline bool sameContents(const Revision& a,const Revision& b) { return a.size==b.size&&a.modified==b.modified; }
// The same file, whatever it is called. Linux uses a number again for a new file, so there the creation time has to be the same. NTFS
// doesn't, but the time can change. FAT has no time of change, and its number is only a place in the folder.
inline bool isFile(const Revision& a,const Revision& b,bool bornTravels) {
    return a.known&&b.known&&a.volume==b.volume&&a.object==b.object
        &&(a.born==b.born||(bornTravels&&a.object&&a.changed&&b.changed&&sameContents(a,b)));
}
// Only where there is a time of change: on FAT in Windows the number is often all that tells two photos of a burst apart.
inline bool sameButNumber(Revision a,const Revision& b) {
    if(!a.changed)return false;
    a.object=b.object;
    return a==b;
}
}
// Whether the numbers of this folder's files last (same_file.hpp). Worker only.
inline bool numbersLast(const QString& directory) {
    return glancelot::detail::numbersOf(native(directory+QStringLiteral("/.")))==glancelot::detail::Numbers::Lasting;
}
// Whether two looks, each at its own name, saw one item that was renamed in between. Hard links, reparse points and unknown
// identities are ambiguous. Where the creation time goes to the next file with a name (same_file.hpp), another one doesn't make it
// another item. But that, and another size or modified time, counts only if `lasting()` says that the numbers last. It is asked only then.
template<class Lasting> bool renamedItem(const Revision& before,const Revision& after,Lasting&& lasting,bool bornTravels=glancelot::detail::kBornTravels) {
    if(before.identity().isEmpty()||after.identity().isEmpty()||before.directory!=after.directory)return false;
    return follow::isFile(before,after,bornTravels)&&glancelot::detail::numberProves(before.born==after.born&&follow::sameContents(before,after),lasting);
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
        result.link=glancelot::detail::leadsElsewhere(handle,info.dwFileAttributes);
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
// By which a version of a file's content is known again (opened_online.hpp): its size and its time, and on Windows also the room that it
// takes on the drive, because a sync program that frees it up changes nothing else. Empty for anything but a file. It fetches nothing.
inline QString contentVersion(const std::filesystem::path& path) {
    const auto file=probe(path);
    if(!file.known||!file.regular)return {};
    auto version=QString::number(file.size)+QLatin1Char(':')+QString::number(file.modified);
#ifdef Q_OS_WIN
    std::filesystem::path made;
    const HANDLE handle=CreateFileW(glancelot::detail::systemPath(path,made).c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return {};
    FILE_STANDARD_INFO facts{};
    const bool told=GetFileInformationByHandleEx(handle,FileStandardInfo,&facts,sizeof(facts))!=0;
    CloseHandle(handle);
    if(!told)return {};
    version+=QLatin1Char(':')+QString::number(facts.AllocationSize.QuadPart);
#endif
    return version;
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
    // How far the look got. Broken: the folder couldn't be opened, or its listing broke off. Limit: it has more than a look takes in. Whole:
    // to its last entry, and if it isn't `complete`, something changed meanwhile, an entry couldn't be read, or the folder went away after
    // its last name.
    enum class End { Broken, Limit, Whole } end{};
    bool numbersLast{}; // what numbersLast() says of the folder, for whoever can't ask. False until the monitor has asked
    std::shared_ptr<const Snapshot> really{}; // the look as it was, where this one is what was told of it (withNumbersTold()). Else null
};
// Only the real numbers tell whether two files have changed places.
inline std::shared_ptr<const Snapshot> asItWas(const std::shared_ptr<const Snapshot>& told) { return told&&told->really?told->really:told; }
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
        if(count++==limit){result.end=Snapshot::End::Limit;return result;}
        const auto name=QDir(directory).filePath(display(it->path().filename()));const auto cost=entryBytes(name);
        if(cost>byteLimit-bytes){result.end=Snapshot::End::Limit;return result;}
        bytes+=cost;
        // The iterator's paths begin with the folder as it was opened, in the right form already. Only the entry's own name and the
        // length are new.
        const auto& entryPath=it->path();
        const auto revision=glancelot::detail::entryNeedsOtherForm(entryPath)?probe(entryPath):probeAsGiven(entryPath);
        readable=readable&&revision.known;
        result.entries.insert(key(name),Entry{name,revision});
    }
    if(!error)result.end=Snapshot::End::Whole;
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
// What everything in a folder comes to, in one number, for a folder with more files than a look takes in. It has what two complete looks
// compare: name, kind, size, times and, if `numbers` say anything here (numbersLast()), the file's own number. It is a sum over the files, so
// the order in which the drive lists them doesn't matter. Only the count of hard links is left out on Windows, where all of it comes with the
// names and no file is opened. What is written there through an open file shows when that is closed, and through a hard link in another
// folder not at all. Empty if something couldn't be read, or if `stop` ended it: then nothing is known. Worker only.
inline std::optional<std::uint64_t> checksum(const QString& directory,bool numbers,std::stop_token stop={}) {
    std::uint64_t sum=0;
    const auto add=[&sum](std::uint64_t one,std::initializer_list<std::uint64_t> facts) {
        for(const auto fact:facts) { // splitmix64
            one+=fact+0x9e3779b97f4a7c15ULL;one=(one^(one>>30))*0xbf58476d1ce4e5b9ULL;one=(one^(one>>27))*0x94d049bb133111ebULL;one^=one>>31;
        }
        sum+=one;
    };
    std::filesystem::path resolved;
    if(!directoryProbe(native(directory),nullptr,&resolved).known||resolved.empty())return {};
#ifdef Q_OS_WIN
    const HANDLE folder=CreateFileW(glancelot::detail::systemPath(resolved).c_str(),FILE_LIST_DIRECTORY,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(folder==INVALID_HANDLE_VALUE)return {};
    std::vector<std::uint64_t> buffer(8192); // 64 KB, and aligned as the entries have to be
    bool any=false,stopped=false;
    while(!(stopped=stop.stop_requested())&&GetFileInformationByHandleEx(folder,any?FileIdBothDirectoryInfo:FileIdBothDirectoryRestartInfo,
                                                                       buffer.data(),DWORD(buffer.size()*sizeof(buffer[0])))) {
        any=true;
        const auto* at=reinterpret_cast<const unsigned char*>(buffer.data());
        for(;;) {
            const auto& one=*reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(at);
            const std::wstring_view name(one.FileName,one.FileNameLength/sizeof(wchar_t));
            if(name!=L"."&&name!=L"..")
                add(std::hash<std::wstring_view>{}(name),{one.FileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT),
                    std::uint64_t(one.EndOfFile.QuadPart),std::uint64_t(one.LastWriteTime.QuadPart),std::uint64_t(one.ChangeTime.QuadPart),
                    std::uint64_t(one.CreationTime.QuadPart),numbers?std::uint64_t(one.FileId.QuadPart):0});
            if(one.NextEntryOffset==0)break;
            at+=one.NextEntryOffset;
        }
    }
    const DWORD why=GetLastError();
    CloseHandle(folder);
    if(stopped)return {};
    if(any)return why==ERROR_NO_MORE_FILES?std::optional(sum):std::nullopt;
    // This drive can't tell it with the names, so each file is asked, as below.
#endif
    std::error_code error;
    std::filesystem::directory_iterator it(glancelot::detail::systemPath(resolved),error),end;
    for(;!error&&it!=end;it.increment(error)) {
        if(stop.stop_requested())return {};
        const auto& path=it->path();
        const auto one=glancelot::detail::entryNeedsOtherForm(path)?probe(path):probeAsGiven(path);
        if(!one.known)return {};
        add(std::filesystem::hash_value(path.filename()),{std::uint64_t(one.directory)|std::uint64_t(one.link)<<1|std::uint64_t(one.regular)<<2,
            one.size,one.modified,one.changed,one.born,one.volume,one.links,numbers?one.object:0});
    }
    return error?std::nullopt:std::optional(sum);
}
namespace follow {
// Some drives give their files other numbers at each look. Then everything that has stayed as it was has a number that no file had
// before. One that kept its number, or has the one of another file, and the numbers count.
inline bool numbersChange(const Snapshot* before,const Snapshot& after) {
    if(!before)return false;
    QSet<quint64> old;
    for(const auto& entry:before->entries)old.insert(entry.revision.object);
    bool any=false;
    for(auto entry=after.entries.cbegin();entry!=after.entries.cend();++entry) {
        const auto was=before->entries.constFind(entry.key());
        if(was==before->entries.cend()||!was->revision.known||!sameButNumber(was->revision,entry->revision))continue;
        if(old.contains(entry->revision.object))return false;
        any=true;
    }
    return any;
}
}
// What everything that compares two looks is told about a folder on such a drive, or it would take each file for another one: what
// has stayed as it was keeps the number that it was told with. `before` and `now` are two looks as they were, `told` is what was said
// of the first one. The looks themselves stay, because only real numbers tell an exchange. Nothing if `now` can be told as it is.
// Worker only.
inline std::shared_ptr<Snapshot> withNumbersTold(const Snapshot& before,const Snapshot& told,const Snapshot& now) {
    if(before.directory!=now.directory||!follow::numbersChange(&before,now)||numbersLast(now.directory))return {};
    auto result=std::make_shared<Snapshot>(now);
    const auto keep=[](Revision& revision,const Revision& was,const Revision& as){if(follow::sameButNumber(revision,was))revision.object=as.object;};
    keep(result->revision,before.revision,told.revision);keep(result->entryRevision,before.entryRevision,told.entryRevision);
    for(auto it=result->entries.begin();it!=result->entries.end();++it) {
        const auto was=before.entries.constFind(it.key()),as=told.entries.constFind(it.key());
        if(was!=before.entries.cend()&&as!=told.entries.cend())keep(it->revision,was->revision,as->revision);
    }
    return result;
}
// The same for a photo that is looked at by itself. It is compared with its entry in the folder's last look, and where that is missing
// with `own`, what was told of it last (unknown if nothing was). A number that belongs to another file of the folder counts. `worth`
// returns Numbers, and is asked only when it matters.
template<class Ask> void tellNumber(Revision& photo,const QString& name,const Snapshot& was,const Snapshot& told,const Revision& own,Ask&& worth) {
    using glancelot::detail::Numbers;
    const auto entry=was.entries.constFind(name);
    const bool listed=entry!=was.entries.cend();
    const Revision last=listed?entry->revision:own;
    const auto as=listed?told.entries.value(name).revision.object:own.object;
    if(!photo.known||!last.known||photo.object==as||!follow::sameButNumber(photo,last))return;
    if(photo.object!=last.object) {
        const Numbers means=worth();
        if(means==Numbers::Lasting||(means==Numbers::Places&&!listed))return;
        for(const auto& other:was.entries)if(other.revision.object==photo.object)return;
    }
    photo.object=as;
}
// Match only unique items in two complete snapshots, by renamedItem(). Worker only.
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
    std::optional<bool> known; // one folder, one volume
    const auto lasting=[&]{if(!known)known=numbersLast(after.directory);return *known;};
    for(auto it=oldNames.cbegin();it!=oldNames.cend();++it) {
        const auto* to=newNames.value(it.key());
        if(!to||ambiguous.contains(it.key())||!renamedItem(it.value()->revision,to->revision,lasting,bornTravels))continue;
        if(key(it.value()->path)!=key(to->path))result.insert(key(it.value()->path),to->path);
    }
    return result;
}
}
