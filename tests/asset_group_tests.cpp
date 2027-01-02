#include "asset_group_internal.hpp"
#include "numbered_name.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "glancelot/asset_group.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/mutation_service.hpp"
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>

Q_DECLARE_METATYPE(glancelot::assets::Operation)

// ASSET-GROUP acceptance tests (docs/contracts/ASSET-GROUP.md). Generated names and media only: pure grouping runs on
// name lists, the lookup tests on a fake volume with a virtual clock, and the services on files under a QTemporaryDir.
namespace fs = std::filesystem;
using namespace glancelot;
using namespace glancelot::assets;
namespace {
constexpr int kWait = 10000;
fs::path root() { return fs::path("/fixture"); }
QString name(const fs::path& path) { return assets::detail::displayPath(path.filename()); }
std::vector<ListingInput> listing(const QStringList& names, const fs::path& directory = root()) {
    std::vector<ListingInput> entries;
    for (const auto& n : names) entries.push_back({directory / assets::detail::nativePath(n), true});
    return entries;
}
GroupingSnapshot groups(const QStringList& names, bool caseSensitive = false, bool truncated = false) {
    return groupListing(root(), listing(names), caseSensitive, 7, truncated);
}
QStringList members(const Group& group) {
    QStringList out;
    for (const auto& member : group.members) out << name(member.path);
    return out;
}
bool has(const Group& group, GroupFlag flag) { return group.flags & std::uint32_t(flag); }
QStringList included(const Expansion& e) {
    QStringList out;
    for (const auto& item : e.included) out << name(item.member.path);
    return out;
}
std::map<QString, Exclusion> excluded(const Expansion& e) {
    std::map<QString, Exclusion> out;
    for (const auto& item : e.excluded) out[name(item.path)] = item.reason;
    return out;
}

// A volume that exists only as name lists, so bounds and budgets don't need 100,000 real files or real seconds.
struct FakeVolume final : assets::detail::LookupBackend {
    std::map<fs::path, QStringList> directories;
    std::map<fs::path, std::vector<std::pair<fs::path, bool>>> extra; // non-regular entries
    std::set<fs::path> gone;
    bool sensitive{};
    int reads{}, stats{}, caseProbes{};
    std::chrono::steady_clock::time_point clock{};
    std::chrono::milliseconds costPerEntry{0}, costPerRead{0};
    std::function<void()> duringRead;
    bool unreadable{};
    std::set<fs::path> unreadableDirectories;
    bool readDirectory(const fs::path& directory, const std::function<bool(const ListingInput&)>& visit) override {
        ++reads;
        if (duringRead) duringRead();
        if (unreadable || unreadableDirectories.contains(directory)) return false;
        clock += costPerRead;
        for (const auto& n : directories[directory]) {
            clock += costPerEntry;
            if (!visit({directory / assets::detail::nativePath(n), true})) return true;
        }
        return true;
    }
    std::optional<MutationTarget> snapshot(const fs::path& path) override {
        ++stats;
        if (gone.contains(path)) return std::nullopt;
        MutationTarget target;
        target.path = path;
        return target;
    }
    bool caseSensitive(const fs::path&, const fs::path&) override { ++caseProbes; return sensitive; }
    std::chrono::steady_clock::time_point now() override { return clock; }
};
struct InstallVolume {
    explicit InstallVolume(assets::detail::LookupBackend& backend) { assets::detail::setLookupBackendForTests(&backend); }
    ~InstallVolume() { assets::detail::setLookupBackendForTests(nullptr); }
};
// Holds a lookup open until the test lets it go, so cancellation and supersession are deterministic.
struct GatedVolume final : assets::detail::LookupBackend {
    std::mutex mutex;
    std::condition_variable wake;
    bool open{false};
    std::atomic_int entered{0};
    void release() { { std::lock_guard lock(mutex); open = true; } wake.notify_all(); }
    bool readDirectory(const fs::path&, const std::function<bool(const ListingInput&)>&) override {
        ++entered;
        std::unique_lock lock(mutex);
        wake.wait(lock, [this] { return open; });
        return true;
    }
    std::optional<MutationTarget> snapshot(const fs::path&) override { return std::nullopt; }
    bool caseSensitive(const fs::path&, const fs::path&) override { return false; }
    std::chrono::steady_clock::time_point now() override { return std::chrono::steady_clock::now(); }
};
fs::path nativeOf(const QString& path) { return assets::detail::nativePath(path); }
QString touch(const QTemporaryDir& dir, const QString& fileName, const QByteArray& bytes = "generated") {
    QFile file(dir.filePath(fileName));
    if (file.open(QIODevice::WriteOnly)) file.write(bytes);
    return dir.filePath(fileName);
}
struct FakeTrash final : TrashBackend {
    fs::path bin;
    QStringList failNames;
    QStringList asked;
    explicit FakeTrash(fs::path folder) : bin(std::move(folder)) {}
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const QString leaf = name(target.path);
        asked << leaf;
        if (failNames.contains(leaf)) return {target.path, DeleteOutcome::InUse, "generated failure"};
        std::error_code error;
        fs::rename(target.path, bin / target.path.filename(), error);
        return {target.path, error ? DeleteOutcome::Failed : DeleteOutcome::Trashed, error ? error.message() : std::string{}};
    }
};
QStringList namesIn(const QVariantList& rows, const char* key = "name") {
    QStringList out;
    for (const auto& row : rows) out << row.toMap().value(key).toString();
    out.sort();
    return out;
}
// The real filesystem, with the reads counted per folder and the case rule optionally forced, so a test can see how often a
// plan reads its destination and what an insensitive volume does on a sensitive test machine.
struct CountingRealVolume final : assets::detail::LookupBackend {
    assets::detail::LookupBackend& real = assets::detail::activeLookupBackend();
    std::map<QString, int> reads;
    std::optional<bool> forceCaseSensitive;
    bool readDirectory(const fs::path& directory, const std::function<bool(const ListingInput&)>& visit) override {
        ++reads[QDir::cleanPath(assets::detail::displayPath(directory))];
        return real.readDirectory(directory, visit);
    }
    std::optional<MutationTarget> snapshot(const fs::path& path) override { return real.snapshot(path); }
    bool caseSensitive(const fs::path& directory, const fs::path& sample) override {
        return forceCaseSensitive ? *forceCaseSensitive : real.caseSensitive(directory, sample);
    }
    std::chrono::steady_clock::time_point now() override { return real.now(); }
};
QByteArray contents(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<unreadable>");
}
struct FaultHookScope { // clears the copy worker's hook when a test ends, passed or not
    explicit FaultHookScope(copy_safety::FaultHook hook) { copy_safety::setFaultHookForTesting(std::move(hook)); }
    ~FaultHookScope() { copy_safety::setFaultHookForTesting({}); }
};
struct NumberLimitScope {
    explicit NumberLimitScope(int limit) { assets::detail::setNumberLimitForTests(limit); }
    ~NumberLimitScope() { assets::detail::setNumberLimitForTests(0); }
};
QStringList warningsOf(const QSignalSpy& finished) { // successes that aren't clean
    QStringList out;
    for (const auto& args : finished) if (args[2].toBool() && !args[3].toString().isEmpty()) out << QFileInfo(args[0].toString()).fileName() + ": " + args[3].toString();
    return out;
}
void age(const QString& path) { // an old modified time, so an edit made now always shows, whatever the clock's step
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime(QDate(2019, 5, 4), QTime(3, 2, 2), QTimeZone::UTC), QFileDevice::FileModificationTime));
}
QStringList failuresOf(const QSignalSpy& finished) {
    QStringList out;
    for (const auto& args : finished) if (!args[2].toBool()) out << QFileInfo(args[0].toString()).fileName() + ": " + args[3].toString();
    return out;
}
qint64 changeTime(const QString& path) { // when anything about the file last changed, which no program sets
#ifdef Q_OS_WIN
    const HANDLE handle = CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(), FILE_READ_ATTRIBUTES, 7, nullptr, OPEN_EXISTING, 0, nullptr);
    FILE_BASIC_INFO info{};
    GetFileInformationByHandleEx(handle, FileBasicInfo, &info, sizeof(info));
    CloseHandle(handle);
    return info.ChangeTime.QuadPart;
#else
    struct stat info {};
    ::stat(QFile::encodeName(path).constData(), &info);
    return qint64(info.st_ctim.tv_sec) * 1000000000 + info.st_ctim.tv_nsec;
#endif
}
const QString kChangedCopyLeft = "a.xmp: ChangedCopyLeft: it changed while it was being moved, so it was left in place. An older copy may be in the destination.";
const QString kUnconfirmed = "CopyUnconfirmed: the copy could not be confirmed. Source and copy were not removed.";
const QString kSourceUnknown = "SourceUnknown: copied successfully, but the original source could not be checked.";
const QString kUnreadable = "Unreadable: it couldn't be checked.";
const QString kDiffers = "CopyDiffers: what has the source's name now isn't what was copied. The copy stays.";
const QString kCannotWrite = "Cannot open destination file for writing.";
struct Ran { QStringList failures, warnings; int succeeded{-1}; };
// One transfer that copies file by file, with `hook` called at every point.
// The unfinished copy in `folder`, which has a temporary name until it is whole.
QString partialIn(const QTemporaryDir& folder) {
    const QStringList names = QDir(folder.path()).entryList({QStringLiteral(".~gl*.tmp")}, QDir::Files | QDir::Hidden | QDir::System);
    return names.size() == 1 ? folder.filePath(names[0]) : QString();
}
// As a program that lets others delete the file it writes; one that doesn't can't open an unfinished copy on Windows.
bool fillUp(const QString& path, qint64 size) {
#ifdef Q_OS_WIN
    const HANDLE file = CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER end{};
    end.QuadPart = size;
    const bool filled = SetFilePointerEx(file, end, nullptr, FILE_BEGIN) && SetEndOfFile(file);
    CloseHandle(file);
    return filled;
#else
    return QFile::resize(path, size);
#endif
}
// How a message names it.
QString whereIs(const QString& partial) { return " It is " + QDir::toNativeSeparators(partial) + "."; }
Ran runWith(const QStringList& sources, const QString& destination, CopyMoveService::TransferMode mode, copy_safety::FaultHook hook,
            CopyMoveService::CollisionPolicy policy = CopyMoveService::CollisionPolicy::RenameBoth) {
    FaultHookScope scope([hook = std::move(hook)](copy_safety::FaultPoint point, const QString& path, qint64 bytes) {
        const bool asked = hook(point, path, bytes);
        return asked || point == copy_safety::FaultPoint::BeforeRename;
    });
    CopyMoveService service;
    QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
    service.enqueueTransfer(sources, destination, mode, policy);
    if (!QTest::qWaitFor([&] { return batch.count() == 1; }, kWait)) return {};
    return {failuresOf(finished), warningsOf(finished), batch[0][1].toInt()};
}
struct LookupScope { // restores the real filesystem when a test ends, passed or not
    explicit LookupScope(assets::detail::LookupBackend* backend) { assets::detail::setLookupBackendForTests(backend); }
    ~LookupScope() { assets::detail::setLookupBackendForTests(nullptr); }
};
QVariantMap planOf(CopyMoveService& service, const QStringList& paths, const QString& destination, const QString& scope,
                   CopyMoveService::TransferMode mode = CopyMoveService::TransferMode::Copy) {
    QSignalSpy ready(&service, &CopyMoveService::transferPlanReady);
    const quint64 id = service.planTransfer(paths, destination, mode, scope);
    if (!QTest::qWaitFor([&] { return ready.count() == 1; }, kWait)) return {};
    QVariantMap summary = ready[0][1].toMap();
    summary.insert("id", id);
    return summary;
}
}

class AssetGroupTests final : public QObject {
    Q_OBJECT
private slots:
    // --- Grouping
    void rawAndRenderedPair_data() {
        QTest::addColumn<QStringList>("files");
        QTest::addColumn<QStringList>("expected");
        QTest::newRow("raw+jpeg") << QStringList{"IMG.JPG", "IMG.CR2"} << QStringList{"IMG.CR2", "IMG.JPG"};
        QTest::newRow("raw+heic") << QStringList{"IMG.HEIC", "IMG.CR2"} << QStringList{"IMG.CR2", "IMG.HEIC"};
        QTest::newRow("jpeg+xmp stem") << QStringList{"IMG.xmp", "IMG.jpg"} << QStringList{"IMG.jpg", "IMG.xmp"};
        QTest::newRow("cr2+full name") << QStringList{"IMG.CR2.xmp", "IMG.CR2"} << QStringList{"IMG.CR2", "IMG.CR2.xmp"};
        QTest::newRow("both sidecars") << QStringList{"IMG.CR2.xmp", "IMG.xmp", "IMG.CR2"} << QStringList{"IMG.CR2", "IMG.CR2.xmp", "IMG.xmp"};
        QTest::newRow("live photo") << QStringList{"IMG.MOV", "IMG.HEIC"} << QStringList{"IMG.HEIC", "IMG.MOV"};
        QTest::newRow("png+xmp") << QStringList{"IMG.xmp", "IMG.png"} << QStringList{"IMG.png", "IMG.xmp"};
        QTest::newRow("several dots") << QStringList{"a.b.c.xmp", "a.b.c.jpg", "a.b.jpg"} << QStringList{"a.b.c.jpg", "a.b.c.xmp"};
    }
    void rawAndRenderedPair() {
        QFETCH(QStringList, files);
        QFETCH(QStringList, expected);
        const auto snapshot = groups(files);
        QCOMPARE(snapshot.groups.size(), std::size_t(1));
        const auto& group = snapshot.groups[0];
        QCOMPARE(members(group), expected);
        QCOMPARE(group.primary, std::size_t(0));
        QCOMPARE(group.flags, 0u);
        QCOMPARE(snapshot.listingGeneration, std::uint64_t(7));
    }
    void sidecarStylesAreTold() {
        const auto group = groups({"IMG.CR2.xmp", "IMG.xmp", "IMG.CR2"}).groups.at(0);
        QCOMPARE(group.members[0].role, Role::Raw);
        QCOMPARE(group.members[1].sidecar, SidecarStyle::FullName);
        QCOMPARE(group.members[2].sidecar, SidecarStyle::Stem);
    }
    void neverGrouped() {
        QVERIFY(groups({"IMG.MOV"}).groups.empty());                   // video alone
        QVERIFY(groups({"IMG.MOV", "IMG.xmp"}).groups.empty());        // video with a sidecar is still no asset
        QVERIFY(groups({"IMG.png", "IMG.MOV"}).groups.empty());        // video only pairs with Raw or Rendered
        QVERIFY(groups({"IMG.jpg", "IMG.txt"}).groups.empty());        // Other
        QVERIFY(groups({"IMG.xmp"}).groups.empty());
        QVERIFY(groups({".xmp", ".jpg", "noextension"}).groups.empty());
        std::vector<ListingInput> folder = listing({"IMG.CR2"});
        folder.push_back({root() / "IMG.jpg", false}); // a folder or link of that name
        QVERIFY(groupListing(root(), folder, false, 1).groups.empty());
        std::vector<ListingInput> elsewhere = listing({"IMG.CR2"});
        elsewhere.push_back({root() / "sub" / "IMG.jpg", true}); // same directory only
        QVERIFY(groupListing(root(), elsewhere, false, 1).groups.empty());
    }
    void embeddedMotionIsAFlagNeverAMember() {
        const auto snapshot = groups({"PXL_1.MP.jpg", "PXL_1.MP.xmp", "plain.jpg", "plain.xmp"});
        QCOMPARE(snapshot.groups.size(), std::size_t(2));
        const Group& motion = name(snapshot.groups[0].members[0].path).startsWith("PXL") ? snapshot.groups[0] : snapshot.groups[1];
        const Group& plain = &motion == &snapshot.groups[0] ? snapshot.groups[1] : snapshot.groups[0];
        QVERIFY(has(motion, GroupFlag::EmbeddedMotion));
        QCOMPARE(motion.members.size(), std::size_t(2));
        QVERIFY(!has(plain, GroupFlag::EmbeddedMotion));
    }
    void derivedStaysOutBesideRawOrRendered() {
        const auto group = groups({"IMG.CR2", "IMG.JPG", "IMG.TIF"}).groups.at(0);
        QCOMPARE(members(group), (QStringList{"IMG.CR2", "IMG.JPG"}));
        QCOMPARE(group.flags, 0u);
    }
    // --- Same-stem collisions
    void rawCollisionMakesTheSidecarAmbiguous() {
        const auto group = groups({"IMG.CR2", "IMG.NEF", "IMG.xmp"}).groups.at(0);
        QVERIFY(has(group, GroupFlag::Collision));
        QVERIFY(has(group, GroupFlag::AmbiguousSidecar));
        QCOMPARE(group.members.size(), std::size_t(3));
    }
    void fullNameSidecarIsNeverAmbiguous() {
        const auto group = groups({"IMG.CR2", "IMG.NEF", "IMG.CR2.xmp"}).groups.at(0);
        QVERIFY(has(group, GroupFlag::Collision));
        QVERIFY(!has(group, GroupFlag::AmbiguousSidecar));
    }
    void caseVariants() {
        const auto sensitive = groups({"a.JPG", "a.jpg"}, true);
        QCOMPARE(sensitive.groups.size(), std::size_t(1));
        QVERIFY(has(sensitive.groups[0], GroupFlag::Collision));
        QCOMPARE(sensitive.groups[0].members.size(), std::size_t(2));
        const auto sidecars = groups({"a.CR2", "a.xmp", "a.XMP"}, true);
        QVERIFY(has(sidecars.groups.at(0), GroupFlag::Collision));
        QVERIFY(has(sidecars.groups.at(0), GroupFlag::AmbiguousSidecar));
        // Different stems on a case-sensitive volume are different assets; on NTFS the same names would be one.
        QVERIFY(groups({"A.CR2", "a.jpg"}, true).groups.empty());
        QCOMPARE(groups({"A.CR2", "a.jpg"}, false).groups.size(), std::size_t(1));
    }
    void caseVariantsOnThisVolume() {
        // The real volume decides: NTFS and APFS hold one file, ext4 and tmpfs two.
        QTemporaryDir dir;
        touch(dir, "a.JPG");
        touch(dir, "a.jpg");
        touch(dir, "A.XMP");
        const bool separate = QDir(dir.path()).entryList(QDir::Files).size() == 3;
        const auto e = expand({nativeOf(dir.filePath("a.jpg"))}, Scope::Asset, Operation::Trash, nullptr);
        if (separate) {
            QCOMPARE(included(e), QStringList{"a.jpg"});
            QCOMPARE(excluded(e).at("a.JPG"), Exclusion::Collision);
            QCOMPARE(excluded(e).size(), std::size_t(1)); // A.XMP has another stem here
        } else {
            QCOMPARE(included(e), (QStringList{"a.jpg", "A.XMP"})); // one file, however the selection spells it
            QVERIFY(e.excluded.empty());
        }
    }
    void repeatedFamilies() {
        QVERIFY(has(groups({"IMG.jpg", "IMG.jpeg"}).groups.at(0), GroupFlag::Collision));
        QVERIFY(has(groups({"IMG.heic", "IMG.heif"}).groups.at(0), GroupFlag::Collision));
        QVERIFY(has(groups({"IMG.jpg", "IMG.heic"}).groups.at(0), GroupFlag::Collision));
        const auto two = groups({"IMG.png", "IMG.tif", "IMG.xmp"}).groups.at(0);
        QVERIFY(has(two, GroupFlag::Collision));
        QVERIFY(has(two, GroupFlag::AmbiguousSidecar));
    }
    void seventeenCandidates() {
        QStringList files{"IMG.CR2.xmp"};
        const QStringList exts{"cr2", "nef", "arw", "dng", "orf", "rw2", "pef", "raf", "sr2", "jpg", "heic", "avif", "jxl", "mov", "mp4", "xmp"};
        for (const auto& ext : exts) files << "IMG." + ext;
        QCOMPARE(files.size(), 17);
        const auto group = groups(files).groups.at(0);
        QVERIFY(has(group, GroupFlag::Collision));
        QCOMPARE(group.members.size(), kMaxMembers);
    }
    void seventeenthIsLimitReachedNeverDropped() {
        FakeVolume volume;
        InstallVolume install(volume);
        QStringList files;
        for (int i = 0; i < 16; ++i) files << QString("IMG.%1").arg(QString("cr2 nef arw dng orf rw2 pef raf sr2 jpg heic avif jxl mov mp4 xmp").split(' ')[i]);
        files << "IMG.CR2.xmp"; // a seventeenth candidate
        QCOMPARE(files.size(), 17);
        volume.directories[root()] = files;
        const auto e = expand({root() / "IMG.cr2"}, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(e.included.size(), std::size_t(2)); // the request and its exact sidecar
        int limited = 0;
        for (const auto& item : e.excluded) limited += item.reason == Exclusion::LimitReached;
        QCOMPARE(limited, 1);
        QCOMPARE(e.excluded.size(), std::size_t(15));
    }
    void unicodeStemsMatchAfterCaseFolding() {
        // Final sigma: the three spellings differ under toLower and only meet under case folding.
        const QStringList files{QString::fromUtf8("\xCE\xA3\xCE\x91\xCE\xA3.CR2"), QString::fromUtf8("\xCF\x83\xCE\xB1\xCF\x82.jpg")};
        QCOMPARE(groups(files, false).groups.size(), std::size_t(1));
        QVERIFY(groups(files, true).groups.empty());
    }
    void groupIdsAndOrderAreStable() {
        const QStringList files{"b.jpg", "b.xmp", "a.mp4", "a.CR2", "a.mov", "a.jpg", "a.xmp"};
        const auto snapshot = groups(files);
        QCOMPARE(snapshot.groups.size(), std::size_t(2));
        QCOMPARE(QString::fromStdString(snapshot.groups[0].stemKey), QString("a"));
        QCOMPARE(members(snapshot.groups[0]), (QStringList{"a.CR2", "a.jpg", "a.mov", "a.mp4", "a.xmp"}));
        QVERIFY(snapshot.groups[0].id != snapshot.groups[1].id);
    }
    void truncatedListingSetsIncomplete() {
        const auto snapshot = groups({"a.CR2", "a.jpg"}, false, true);
        QVERIFY(has(snapshot.groups.at(0), GroupFlag::Incomplete));
        QVERIFY(!has(groups({"a.CR2", "a.jpg"}).groups.at(0), GroupFlag::Incomplete));
    }
    void hintsAreFencedByGeneration() {
        const auto snapshot = groups({"a.CR2", "a.jpg"});
        QCOMPARE(assets::detail::hintIfCurrent(&snapshot, 7), &snapshot);
        QVERIFY(!assets::detail::hintIfCurrent(&snapshot, 8));
        QVERIFY(!assets::detail::hintIfCurrent(nullptr, 7));
    }

    // --- File-only versus asset
    void fileOnlyReturnsExactlyTheRequest_data() {
        QTest::addColumn<Operation>("operation");
        QTest::newRow("trash") << Operation::Trash;
        QTest::newRow("copy") << Operation::Copy;
        QTest::newRow("move") << Operation::Move;
        QTest::newRow("rename") << Operation::Rename;
        QTest::newRow("lossless") << Operation::LosslessTransform;
    }
    void fileOnlyReturnsExactlyTheRequest() {
        QFETCH(Operation, operation);
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.JPG", "IMG.xmp", "IMG.TIF", "other.jpg"};
        const auto e = expand({root() / "IMG.CR2"}, Scope::FileOnly, operation, nullptr);
        QCOMPARE(included(e), QStringList{"IMG.CR2"});
        const auto left = excluded(e);
        QCOMPARE(left.size(), std::size_t(3));
        QCOMPARE(left.at("IMG.JPG"), Exclusion::NotApplicable);
        QCOMPARE(left.at("IMG.xmp"), Exclusion::NotApplicable);
        QCOMPARE(left.at("IMG.TIF"), Exclusion::NotApplicable);
        QVERIFY(!e.included[0].companion);
    }
    void assetAddsExactlyTheTablesMembers_data() {
        QTest::addColumn<Operation>("operation");
        QTest::newRow("trash") << Operation::Trash;
        QTest::newRow("copy") << Operation::Copy;
        QTest::newRow("move") << Operation::Move;
        QTest::newRow("rename") << Operation::Rename;
    }
    void assetAddsExactlyTheTablesMembers() {
        QFETCH(Operation, operation);
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.xmp", "IMG.MOV", "IMG.TIF", "IMG.JPG", "IMG.CR2", "IMG.CR2.xmp", "other.jpg"};
        const auto e = expand({root() / "IMG.JPG"}, Scope::Asset, operation, nullptr);
        // Requested first, then companions in role order.
        QCOMPARE(included(e), (QStringList{"IMG.JPG", "IMG.CR2", "IMG.MOV", "IMG.CR2.xmp", "IMG.xmp"}));
        QVERIFY(!e.included[0].companion);
        for (std::size_t i = 1; i < e.included.size(); ++i) {
            QVERIFY(e.included[i].companion);
            QCOMPARE(name(e.included[i].requestedBy), QString("IMG.JPG"));
        }
        QCOMPARE(excluded(e).size(), std::size_t(1)); // the export stays, and the confirmation says so
        QCOMPARE(excluded(e).at("IMG.TIF"), Exclusion::NotApplicable);
    }
    void losslessIgnoresAsset() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.JPG"};
        const auto e = expand({root() / "IMG.CR2"}, Scope::Asset, Operation::LosslessTransform, nullptr);
        QCOMPARE(included(e), QStringList{"IMG.CR2"});
        QCOMPARE(excluded(e).at("IMG.JPG"), Exclusion::NotApplicable);
    }
    void sidecarWriteIsNotAnExpansion() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.xmp"};
        const auto e = expand({root() / "IMG.CR2"}, Scope::Asset, Operation::SidecarWrite, nullptr);
        QCOMPARE(included(e), QStringList{"IMG.CR2"});
        QVERIFY(e.excluded.empty());
        QCOMPARE(volume.reads, 0);
    }
    void collisionMembersAreExcludedWithReasons() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.NEF", "IMG.xmp", "IMG.CR2.xmp", "IMG.NEF.xmp"};
        const auto e = expand({root() / "IMG.CR2"}, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(included(e), (QStringList{"IMG.CR2", "IMG.CR2.xmp"})); // its exact sidecar stays with it
        const auto left = excluded(e);
        QCOMPARE(left.at("IMG.NEF"), Exclusion::Collision);
        QCOMPARE(left.at("IMG.NEF.xmp"), Exclusion::Collision);
        QCOMPARE(left.at("IMG.xmp"), Exclusion::Ambiguous);
    }
    void collisionMemberCanStillBeRequestedExplicitly() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.NEF", "IMG.xmp"};
        const auto both = expand({root() / "IMG.CR2", root() / "IMG.NEF"}, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(included(both), (QStringList{"IMG.CR2", "IMG.NEF"}));
        QCOMPARE(excluded(both).at("IMG.xmp"), Exclusion::Ambiguous);
        const auto sidecar = expand({root() / "IMG.xmp"}, Scope::FileOnly, Operation::Trash, nullptr);
        QCOMPARE(included(sidecar), QStringList{"IMG.xmp"});
    }
    void renameFallsBackToFileOnlyInACollisionGroup() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.NEF", "IMG.CR2.xmp"};
        const auto e = expand({root() / "IMG.CR2"}, Scope::Asset, Operation::Rename, nullptr);
        QCOMPARE(included(e), QStringList{"IMG.CR2"}); // not even the exact sidecar: a rename would then split the group
        QCOMPARE(excluded(e).at("IMG.CR2.xmp"), Exclusion::Collision);
    }
    void requestedCompanionExpandsTheSameWay() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.JPG", "IMG.xmp"};
        const auto e = expand({root() / "IMG.xmp"}, Scope::Asset, Operation::Copy, nullptr);
        QCOMPARE(included(e), (QStringList{"IMG.xmp", "IMG.CR2", "IMG.JPG"}));
    }
    void twoRequestedMembersOfOneGroupAreDeduplicated() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.JPG", "IMG.xmp"};
        const auto e = expand({root() / "IMG.xmp", root() / "IMG.CR2", root() / "IMG.CR2"}, Scope::Asset, Operation::Copy, nullptr);
        QCOMPARE(included(e), (QStringList{"IMG.xmp", "IMG.CR2", "IMG.JPG"}));
        QVERIFY(e.excluded.empty());
        QVERIFY(!e.included[1].companion);
    }
    void requestedLeftOutExportIsNotListedAsLeftOut() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.JPG", "IMG.TIF"};
        const auto e = expand({root() / "IMG.CR2", root() / "IMG.TIF"}, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(included(e), (QStringList{"IMG.CR2", "IMG.TIF", "IMG.JPG"}));
        QVERIFY(e.excluded.empty());
    }
    void folderAndLinkRequestsNeverGainCompanions() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("album.jpg"));
        touch(dir, "album.xmp");
        const auto e = expand({nativeOf(dir.filePath("album.jpg"))}, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(included(e), QStringList{"album.jpg"});
        QVERIFY(e.excluded.empty());
        // A link to a file is in no group, and holds its .xmp file back. So that one goes with it.
        std::error_code error;
        touch(dir, "photo.jpg");
        touch(dir, "link.xmp");
        fs::create_symlink(nativeOf(dir.filePath("photo.jpg")), nativeOf(dir.filePath("link.jpg")), error);
        if (error) return; // this machine makes no links
        QCOMPARE(included(expand({nativeOf(dir.filePath("link.jpg"))}, Scope::Asset, Operation::Trash, nullptr)), (QStringList{"link.jpg", "link.xmp"}));
    }

    // --- Files in no group (SIDECARS): a video alone, a .psd. What holds a sidecar back takes it along
    void aFileInNoGroupFindsItsSidecars_data() {
        QTest::addColumn<QStringList>("files");
        QTest::addColumn<QStringList>("asked");
        QTest::addColumn<bool>("sensitive");
        QTest::addColumn<QStringList>("found");    // in this order, after what was asked for
        QTest::addColumn<QString>("together");     // which files have one key: the same letter for each, in the order of all that is included
        const auto row = [](const char* what, const QStringList& files, const QStringList& asked, const QStringList& found, const QString& together, bool sensitive = false) {
            QTest::newRow(what) << files << asked << sensitive << found << together;
        };
        row("a video alone", {"a.mov", "a.xmp", "b.xmp"}, {"a.mov"}, {"a.xmp"}, "aa");
        row("both names", {"a.psd", "a.psd.xmp", "a.xmp"}, {"a.psd"}, {"a.psd.xmp", "a.xmp"}, "aaa");
        row("in other letters", {"IMG.psd", "img.XMP"}, {"IMG.psd"}, {"img.XMP"}, "aa");
        row("in other letters, on a drive that tells them apart", {"IMG.psd", "img.xmp"}, {"IMG.psd"}, {"img.xmp"}, "aa", true);
        row("the one in the same letters first", {"IMG.psd", "IMG.xmp", "img.xmp"}, {"IMG.psd"}, {"IMG.xmp"}, "aa", true);
        row("each its own", {"a.psd", "a.psd.xmp", "a.mov", "a.mov.xmp"}, {"a.psd", "a.mov"}, {"a.psd.xmp", "a.mov.xmp"}, "abab");
        row("two share one", {"a.psd", "a.txt", "a.xmp"}, {"a.psd", "a.txt"}, {"a.xmp"}, "aaa");
        row("asked for too", {"a.psd", "a.psd.xmp"}, {"a.psd.xmp", "a.psd"}, {}, "aa");
        row("a name without an ending", {"notes", "notes.xmp", "notes.txt"}, {"notes"}, {"notes.xmp"}, "aa");
        row("the sidecar of a photo that stays", {"a.psd", "a.CR2", "a.xmp"}, {"a.psd"}, {"a.xmp"}, "aa");
        row("a set that was asked for has it", {"a.psd", "a.CR2", "a.xmp"}, {"a.psd", "a.CR2"}, {"a.xmp"}, "abb");
        row("nobody knows whose it is", {"a.psd", "a.CR2", "a.NEF", "a.xmp"}, {"a.psd", "a.CR2"}, {}, "ab");
        row("an export beside its photo", {"a.tif", "a.CR2", "a.xmp"}, {"a.tif"}, {"a.xmp"}, "aa");
        row("a file that never has one", {"a.aae", "a.xmp"}, {"a.aae"}, {}, "a");
        row("the sidecar alone", {"a.psd", "a.xmp"}, {"a.xmp"}, {}, "a");
        row("a file that is gone", {"b.psd", "a.xmp"}, {"a.psd"}, {}, "a");
    }
    void aFileInNoGroupFindsItsSidecars() {
        QFETCH(QStringList, files);
        QFETCH(QStringList, asked);
        QFETCH(bool, sensitive);
        QFETCH(QStringList, found);
        QFETCH(QString, together);
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = files;
        volume.sensitive = sensitive;
        std::vector<fs::path> requested;
        for (const QString& file : asked) requested.push_back(root() / assets::detail::nativePath(file));
        for (const Operation operation : {Operation::Trash, Operation::Copy, Operation::Move}) {
            volume.reads = volume.stats = 0;
            const auto keyed = assets::detail::expandWithAssetKeys(requested, Scope::Asset, operation, nullptr);
            QStringList all = included(keyed.expansion), sidecars;
            for (const auto& item : keyed.expansion.included) if (item.member.role == Role::Sidecar) sidecars << name(item.member.path);
            QCOMPARE(all.mid(0, asked.size()), asked);
            for (const QString& file : asked) sidecars.removeAll(file);
            QCOMPARE(sidecars, found);
            QCOMPARE(volume.reads, 1);              // the one that the groups need anyway
            QCOMPARE(volume.stats, 0);
            if (QStringList rest = all.mid(asked.size()); rest != found) { // the set's own photos
                for (const QString& file : found) rest.removeAll(file);
                for (const QString& file : rest) QVERIFY2(file == "a.CR2", qPrintable(file));
            }
            std::map<std::string, QChar> letters;
            QString keys;
            for (const std::string& key : keyed.assetKeys) keys += letters.try_emplace(key, QChar('a' + int(letters.size()))).first->second;
            QCOMPARE(keys, together);
        }
        // With only the files themselves, what was found is listed as staying.
        const auto only = expand(requested, Scope::FileOnly, Operation::Move, nullptr);
        QCOMPARE(included(only), asked);
        const auto left = excluded(only);
        for (const QString& file : found) {
            QVERIFY(left.contains(file));
            QCOMPARE(left.at(file), Exclusion::NotApplicable);
        }
    }
    void sidecarsOfFilesInNoGroupStopAtTheCap() {
        FakeVolume volume;
        InstallVolume install(volume);
        std::vector<fs::path> requested;
        QStringList files{"a.psd", "a.xmp"};
        for (std::size_t i = 0; i < kMaxExpandedItems; ++i) files << QString("f%1.psd").arg(i);
        for (const QString& file : files) if (file != "a.xmp") requested.push_back(root() / assets::detail::nativePath(file));
        requested.pop_back();
        volume.directories[root()] = files;
        const auto e = expand(requested, Scope::Asset, Operation::Copy, nullptr);
        QCOMPARE(e.included.size(), kMaxExpandedItems);
        const auto left = excluded(e);
        QVERIFY(left.contains("a.xmp"));
        QCOMPARE(left.at("a.xmp"), Exclusion::LimitReached);
    }

    // --- Bounds
    void requestsStopAtTheCapWithTheRestLimitReached() {
        FakeVolume volume;
        InstallVolume install(volume);
        const std::size_t requests = kMaxExpandedItems + 5;
        QStringList files;
        files.reserve(qsizetype(requests));
        std::vector<fs::path> requested;
        requested.reserve(requests);
        for (std::size_t i = 0; i < requests; ++i) {
            const QString file = QString("IMG_%1.CR2").arg(i);
            files << file;
            requested.push_back(root() / assets::detail::nativePath(file));
        }
        volume.directories[root()] = files;
        const auto e = expand(requested, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(e.included.size(), kMaxExpandedItems);
        QCOMPARE(e.excluded.size() + e.excludedNotListed, std::size_t(5));
        QCOMPARE(e.excluded[0].reason, Exclusion::LimitReached);
    }
    void companionsStopAtTheCapAndExcludedAreCounted() {
        FakeVolume volume;
        InstallVolume install(volume);
        const std::size_t requests = 60000; // 120,000 members in all: 100,000 fit, 20,000 don't
        QStringList files;
        files.reserve(qsizetype(requests * 2));
        std::vector<fs::path> requested;
        requested.reserve(requests);
        for (std::size_t i = 0; i < requests; ++i) {
            const QString stem = QString("IMG_%1").arg(i);
            files << stem + ".CR2" << stem + ".JPG";
            requested.push_back(root() / assets::detail::nativePath(stem + ".CR2"));
        }
        volume.directories[root()] = files;
        const auto e = expand(requested, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(e.included.size(), kMaxExpandedItems);
        QCOMPARE(e.excluded.size(), kMaxExcludedListed);
        QCOMPARE(e.excludedNotListed, std::size_t(20000) - kMaxExcludedListed);
        for (const auto& item : e.excluded) QCOMPARE(item.reason, Exclusion::LimitReached);
        QCOMPARE(volume.reads, 1);
    }
    void fileOnlyCompanionsAreCountedPastTheListedLimit() {
        FakeVolume volume;
        InstallVolume install(volume);
        QStringList files;
        std::vector<fs::path> requested;
        for (int i = 0; i < 1000; ++i) {
            files << QString("IMG_%1.CR2").arg(i) << QString("IMG_%1.JPG").arg(i);
            requested.push_back(root() / assets::detail::nativePath(QString("IMG_%1.CR2").arg(i)));
        }
        volume.directories[root()] = files;
        const auto e = expand(requested, Scope::FileOnly, Operation::Trash, nullptr);
        QCOMPARE(e.included.size(), std::size_t(1000));
        QCOMPARE(e.excluded.size(), kMaxExcludedListed);
        QCOMPARE(e.excludedNotListed, std::size_t(1000) - kMaxExcludedListed);
    }

    // --- Lookup cost
    void withAHintOnlyItsMembersAreProbed() {
        FakeVolume volume;
        InstallVolume install(volume);
        const auto hint = groupListing(root(), listing({"a.CR2", "a.jpg", "a.xmp", "b.CR2", "b.jpg"}), false, 3);
        const auto e = expand({root() / "a.CR2"}, Scope::Asset, Operation::Trash, &hint);
        QCOMPARE(included(e), (QStringList{"a.CR2", "a.jpg", "a.xmp"}));
        QCOMPARE(volume.reads, 0);
        QCOMPARE(volume.stats, 3); // not b's members, and no guessed names
        QCOMPARE(volume.caseProbes, 0);
    }
    void aHintForAnotherDirectoryIsIgnored() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"a.CR2", "a.jpg"};
        const auto hint = groupListing(root() / "elsewhere", listing({"a.CR2", "a.xmp"}, root() / "elsewhere"), false, 3);
        const auto e = expand({root() / "a.CR2"}, Scope::Asset, Operation::Trash, &hint);
        QCOMPARE(included(e), (QStringList{"a.CR2", "a.jpg"}));
        QCOMPARE(volume.reads, 1);
    }
    void withoutAHintOneReadPerParentFindsMixedCase() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.sensitive = true;
        const fs::path other = root() / "other";
        volume.directories[root()] = {"IMG_1.CR2", "IMG_1.jPg", "IMG_2.CR2", "IMG_2.Xmp"};
        volume.directories[other] = {"x.ARW", "x.JPEG"};
        const auto e = expand({root() / "IMG_1.CR2", root() / "IMG_2.CR2", other / "x.ARW"}, Scope::Asset, Operation::Copy, nullptr);
        QCOMPARE(volume.reads, 2);
        QCOMPARE(volume.caseProbes, 2);
        QCOMPARE(volume.stats, 0);
        QCOMPARE(included(e), (QStringList{"IMG_1.CR2", "IMG_2.CR2", "x.ARW", "IMG_1.jPg", "x.JPEG", "IMG_2.Xmp"}));
    }
    void aSlowVolumeEndsAtTheBudget() {
        FakeVolume volume;
        InstallVolume install(volume);
        const fs::path second = root() / "second";
        volume.directories[root()] = {"a.CR2", "a.jpg"};
        volume.directories[second] = {"b.CR2", "b.jpg"};
        volume.costPerRead = std::chrono::milliseconds(kExpandBudgetMs); // the first read spends everything
        const auto e = expand({root() / "a.CR2", second / "b.CR2"}, Scope::Asset, Operation::Trash, nullptr);
        QVERIFY(e.companionsIncomplete);
        QCOMPARE(volume.reads, 1);
        QCOMPARE(included(e), (QStringList{"a.CR2", "b.CR2"})); // unchecked companions stay out, and a partial read can't group
        QVERIFY(e.excluded.empty());
        QVERIFY(!e.cancelled);
    }
    void aReadThatEndsInTime() {
        FakeVolume volume;
        InstallVolume install(volume);
        const fs::path second = root() / "second";
        volume.directories[root()] = {"a.CR2", "a.jpg"};
        volume.directories[second] = {"b.CR2", "b.jpg"};
        volume.costPerEntry = std::chrono::milliseconds(kExpandBudgetMs / 2 - 1); // the first read fits, then the budget is gone
        volume.costPerRead = std::chrono::milliseconds(0);
        const auto e = expand({root() / "a.CR2", second / "b.CR2"}, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(volume.reads, 2);
        QVERIFY(e.companionsIncomplete);
        QCOMPARE(included(e), (QStringList{"a.CR2", "b.CR2", "a.jpg"}));
    }
    // I-1: a read the budget stops partway is thrown away, not grouped: a.NEF, never read, would make the group a Collision.
    void aReadStoppedPartwayIsNotGrouped() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"a.CR2", "a.jpg", "a.NEF"};
        volume.costPerRead = std::chrono::milliseconds(0);
        volume.costPerEntry = std::chrono::milliseconds(kExpandBudgetMs / 2 - 1); // a.CR2 and a.jpg in time, a.NEF past it
        const auto e = expand({root() / "a.CR2"}, Scope::Asset, Operation::Copy, nullptr);
        QCOMPARE(volume.reads, 1);
        QVERIFY(e.companionsIncomplete);
        QCOMPARE(included(e), QStringList{"a.CR2"});
        QVERIFY(e.excluded.empty());
        QVERIFY(!e.cancelled);
    }
    // P-3: one unreadable folder doesn't stop the lookups in the folders after it while budget is left.
    void anUnreadableFolderDoesNotStopTheNext() {
        FakeVolume volume;
        InstallVolume install(volume);
        const fs::path second = root() / "second";
        volume.directories[root()] = {"a.CR2", "a.jpg"};
        volume.directories[second] = {"b.CR2", "b.jpg"};
        volume.unreadableDirectories = {root()};
        const auto e = expand({root() / "a.CR2", second / "b.CR2"}, Scope::Asset, Operation::Trash, nullptr);
        QCOMPARE(volume.reads, 2);
        QVERIFY(e.companionsIncomplete);
        QCOMPARE(included(e), (QStringList{"a.CR2", "b.CR2", "b.jpg"}));
    }
    void anUnreadableParentIsReportedNotGuessed() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.unreadable = true;
        const auto e = expand({root() / "a.CR2"}, Scope::Asset, Operation::Trash, nullptr);
        QVERIFY(e.companionsIncomplete);
        QCOMPARE(included(e), QStringList{"a.CR2"});
        // Duplicates still collapse when no listing ever arrives.
        QCOMPARE(included(expand({root() / "a.CR2", root() / "a.CR2"}, Scope::Asset, Operation::Trash, nullptr)), QStringList{"a.CR2"});
    }

    // --- Expansion robustness
    void aTruncatedHintStillFindsCompanionsInTheParent() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"a.CR2", "a.jpg", "a.xmp"};
        // The listing stopped before a.xmp, and in the second case before any group formed at all.
        const auto flagged = groupListing(root(), listing({"a.CR2", "a.jpg"}), false, 3, true);
        const auto first = expand({root() / "a.CR2"}, Scope::Asset, Operation::Trash, &flagged);
        QCOMPARE(included(first), (QStringList{"a.CR2", "a.jpg", "a.xmp"}));
        const auto empty = groupListing(root(), listing({"a.CR2"}), false, 3, true);
        const auto second = expand({root() / "a.CR2"}, Scope::Asset, Operation::Trash, &empty);
        QCOMPARE(included(second), (QStringList{"a.CR2", "a.jpg", "a.xmp"}));
        QCOMPARE(volume.reads, 2);
    }
    void aStaleHintGivesMissingNotIncluded() {
        FakeVolume volume;
        InstallVolume install(volume);
        const auto hint = groupListing(root(), listing({"a.CR2", "a.jpg", "a.xmp"}), false, 3);
        volume.gone.insert(root() / "a.xmp");
        const auto e = expand({root() / "a.CR2"}, Scope::Asset, Operation::Trash, &hint);
        QCOMPARE(included(e), (QStringList{"a.CR2", "a.jpg"}));
        QCOMPARE(excluded(e).at("a.xmp"), Exclusion::Missing);
    }
    void cancellationDuringLookupsLeavesNothing() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"a.CR2", "a.jpg"};
        std::stop_source stop;
        volume.duringRead = [&] { stop.request_stop(); };
        const auto e = expand({root() / "a.CR2"}, Scope::Asset, Operation::Trash, nullptr, stop.get_token());
        QVERIFY(e.cancelled);
        QVERIFY(e.included.empty());
        QVERIFY(e.excluded.empty());
    }

    // --- Rename
    void renameAssetPreservesExtensions() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.JPG", "IMG.CR2.xmp", "IMG.xmp"};
        const auto e = expand({root() / "IMG.CR2"}, Scope::Asset, Operation::Rename, nullptr);
        const auto renames = renameAsset(e, "Holiday");
        QCOMPARE(renames.size(), std::size_t(4));
        QStringList to;
        for (const auto& [from, target] : renames) { QCOMPARE(target.parent_path(), root()); to << name(target); }
        QCOMPARE(to, (QStringList{"Holiday.CR2", "Holiday.JPG", "Holiday.CR2.xmp", "Holiday.xmp"}));
    }
    void renameAssetWithSeveralDots() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"my.shot.CR2", "my.shot.CR2.xmp"};
        const auto e = expand({root() / "my.shot.CR2"}, Scope::Asset, Operation::Rename, nullptr);
        QStringList to;
        for (const auto& [from, target] : renameAsset(e, "Holiday.v2")) to << name(target);
        QCOMPARE(to, (QStringList{"Holiday.v2.CR2", "Holiday.v2.CR2.xmp"}));
    }
    void renameAssetRefusesAnInvalidStem() {
        FakeVolume volume;
        InstallVolume install(volume);
        volume.directories[root()] = {"IMG.CR2", "IMG.xmp"};
        const auto e = expand({root() / "IMG.CR2"}, Scope::Asset, Operation::Rename, nullptr);
        QVERIFY(renameAsset(e, "").empty());
        QVERIFY(renameAsset(e, "a/b").empty());
        QVERIFY(renameAsset(e, "CON").empty());
        QVERIFY(renameAsset(e, std::string(252, 'x')).empty()); // the stem alone fits; with its extension a member wouldn't
    }
    void planRenamePreviewsEveryMemberAndAssetIsRefused() {
        QTemporaryDir dir;
        const QString cr2 = touch(dir, "IMG.CR2");
        touch(dir, "IMG.jpg");
        touch(dir, "IMG.CR2.xmp");
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady);
        const quint64 id = service.planRename(cr2, "Holiday.CR2", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(ready[0][0].toULongLong(), id);
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(summary["scope"].toString(), QString("asset"));
        QVERIFY(summary["refused"].toBool());
        QVERIFY(!summary["refusal"].toString().isEmpty());
        QCOMPARE(namesIn(summary["renames"].toList(), "to").size(), 3);
        QVERIFY(namesIn(summary["renames"].toList(), "to").join('|').contains("Holiday.CR2.xmp"));
        QVERIFY(summary["collisions"].toList().isEmpty());
        QVERIFY(!service.confirmRename(id)); // refused until the journal lands
        QVERIFY(QFile::exists(cr2) && QFile::exists(dir.filePath("IMG.jpg")) && QFile::exists(dir.filePath("IMG.CR2.xmp")));
        QVERIFY(!QFile::exists(dir.filePath("Holiday.CR2")));
    }
    void planRenameFindsTargetCollisionsInAssetScope() {
        QTemporaryDir dir;
        const QString cr2 = touch(dir, "IMG.CR2");
        touch(dir, "IMG.xmp");
        touch(dir, "HOLIDAY.XMP"); // a case variant of a target
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady);
        service.planRename(cr2, "Holiday.CR2", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantList collisions = ready[0][1].toMap()["collisions"].toList();
#ifdef Q_OS_WIN
        QCOMPARE(collisions.size(), 1);
        QVERIFY(collisions[0].toMap()["target"].toString().endsWith("Holiday.xmp"));
#else
        QVERIFY(collisions.isEmpty()); // case-sensitive: Holiday.xmp is free. Real-volume check only.
#endif
    }
    void fileScopeRenameRunsThroughThePlan() {
        QTemporaryDir dir;
        const QString cr2 = touch(dir, "IMG.CR2");
        touch(dir, "IMG.xmp");
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), finished(&service, &MutationService::renameFinished), renamed(&service, &MutationService::pathRenamed);
        const quint64 id = service.planRename(cr2, "Holiday.CR2", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QVERIFY(!summary["refused"].toBool());
        QCOMPARE(summary["renames"].toList().size(), 1);
        QCOMPARE(namesIn(summary["excluded"].toList()), QStringList{"IMG.xmp"}); // shown: it keeps its name
        QVERIFY(service.confirmRename(id));
        QVERIFY(!service.confirmRename(id)); // one confirmation per plan
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QVERIFY(!service.confirmRename(id)); // and not once it has finished either
        QVERIFY(finished[0][1].toList()[0].toMap()["success"].toBool());
        QCOMPARE(renamed.count(), 1);
        QVERIFY(QFile::exists(dir.filePath("Holiday.CR2")) && QFile::exists(dir.filePath("IMG.xmp")));
    }
    void aChangedSourceIsNotRenamed() {
        QTemporaryDir dir;
        const QString cr2 = touch(dir, "IMG.CR2");
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), finished(&service, &MutationService::renameFinished);
        const quint64 id = service.planRename(cr2, "Holiday.CR2", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(QFile::remove(cr2));
        touch(dir, "IMG.CR2", "a different file with different bytes");
        QVERIFY(service.confirmRename(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        const QVariantMap result = finished[0][1].toList()[0].toMap();
        QVERIFY(!result["success"].toBool());
        QVERIFY(result["error"].toString().startsWith("Changed"));
        QVERIFY(QFile::exists(cr2) && !QFile::exists(dir.filePath("Holiday.CR2")));
    }
    void anOlderRenamePreviewCannotReplaceANewerOne() {
        QTemporaryDir dir;
        const QString cr2 = touch(dir, "IMG.CR2");
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady);
        const quint64 first = service.planRename(cr2, "One.CR2", "file");
        const quint64 second = service.planRename(cr2, "Two.CR2", "file");
        QTRY_VERIFY_WITH_TIMEOUT(!ready.isEmpty(), kWait);
        const quint64 third = service.planRename(cr2, "Three.CR2", "file"); // third barrier: its result proves the first is gone
        QTRY_VERIFY_WITH_TIMEOUT(ready.last()[0].toULongLong() == third, kWait);
        for (const auto& call : ready) QVERIFY(call[0].toULongLong() != first);
        QVERIFY(!service.confirmRename(first));
        QVERIFY(!service.confirmRename(second));
    }

    // --- Transfer plan
    void transferPlanListsCompanionsAndExecutesTheSnapshot() {
        QTemporaryDir source, target;
        const QString cr2 = touch(source, "IMG.CR2");
        touch(source, "IMG.jpg");
        touch(source, "IMG.xmp");
        touch(source, "other.jpg");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), batch(&service, &CopyMoveService::batchFinished);
        const quint64 id = service.planTransfer({cr2}, target.path(), CopyMoveService::TransferMode::Copy, "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(batch.isEmpty());
        QVERIFY(QDir(target.path()).isEmpty()); // nothing ran
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(summary["id"].toULongLong(), id);
        QCOMPARE(summary["scope"].toString(), QString("asset"));
        QCOMPARE(namesIn(summary["targets"].toList()), (QStringList{"IMG.CR2", "IMG.jpg", "IMG.xmp"}));
        QCOMPARE(namesIn(summary["companions"].toList()), (QStringList{"IMG.jpg", "IMG.xmp"}));
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QVERIFY(!service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth)); // once
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(batch[0][1].toInt(), 3);
        QCOMPARE(QDir(target.path()).entryList(QDir::Files).size(), 3);
        QVERIFY(QFile::exists(cr2)); // copy
        QVERIFY(!service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth)); // and not once it has finished either
    }
    void transferFileScopeMovesOnlyTheFile() {
        QTemporaryDir source, target;
        const QString cr2 = touch(source, "IMG.CR2");
        const QString xmp = touch(source, "IMG.xmp");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), batch(&service, &CopyMoveService::batchFinished);
        const quint64 id = service.planTransfer({cr2}, target.path(), CopyMoveService::TransferMode::Move, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(namesIn(summary["targets"].toList()), QStringList{"IMG.CR2"});
        QCOMPARE(summary["companions"].toList().size(), 1);
        const QVariantMap companion = summary["companions"].toList().at(0).toMap();
        QCOMPARE(companion["name"].toString(), QString("IMG.xmp"));
        QVERIFY(!companion["included"].toBool());
        QCOMPARE(companion["exclusion"].toString(), QString("notApplicable"));
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(!QFile::exists(cr2) && QFile::exists(xmp));
        QVERIFY(QFile::exists(QDir(target.path()).filePath("IMG.CR2")));
    }
    void overwriteIsRefusedUntilB2() {
        QTemporaryDir source, target;
        const QString file = touch(source, "IMG.jpg", "new");
        touch(target, "IMG.jpg", "old");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), batch(&service, &CopyMoveService::batchFinished), started(&service, &CopyMoveService::itemStarted);
        const quint64 id = service.planTransfer({file}, target.path(), CopyMoveService::TransferMode::Copy, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(!service.confirmTransfer(id, CopyMoveService::CollisionPolicy::Overwrite));
        QVERIFY(!service.confirmTransfer(id, CopyMoveService::CollisionPolicy::Overwrite, true)); // consent has no effect yet
        QVERIFY(!service.active());
        QVERIFY(started.isEmpty());
        QFile existing(QDir(target.path()).filePath("IMG.jpg"));
        QVERIFY(existing.open(QIODevice::ReadOnly));
        QCOMPARE(existing.readAll(), QByteArray("old"));
        // The refusal left the plan confirmable with an allowed policy.
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::Skip));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
    }
    void keepBothKeepsAnAssetTogether() {
        QTemporaryDir source, target;
        const QString cr2 = touch(source, "IMG.CR2");
        touch(source, "IMG.CR2.xmp");
        touch(source, "IMG.xmp");
        touch(target, "IMG.xmp", "another photo's sidecar");
        touch(target, "IMG (2).CR2", "another photo");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), batch(&service, &CopyMoveService::batchFinished);
        const quint64 id = service.planTransfer({cr2}, target.path(), CopyMoveService::TransferMode::Copy, "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        const QVariantList collisions = summary["collisions"].toList();
        QCOMPARE(collisions.size(), 1);
        QCOMPARE(collisions[0].toMap()["name"].toString(), QString("IMG.xmp"));
        QCOMPARE(collisions[0].toMap()["requestedBy"].toString(), cr2);
        QCOMPARE(namesIn(summary["targets"].toList(), "renamedTo"), (QStringList{"IMG (3).CR2", "IMG (3).CR2.xmp", "IMG (3).xmp"}));
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        const QDir out(target.path());
        QVERIFY(out.exists("IMG (3).CR2") && out.exists("IMG (3).CR2.xmp") && out.exists("IMG (3).xmp"));
        QCOMPARE(out.entryList(QDir::Files).size(), 5);
    }
    void skipLeavesACollidingAssetWhole() {
        QTemporaryDir source, target;
        const QString cr2 = touch(source, "IMG.CR2");
        touch(source, "IMG.xmp");
        const QString free = touch(source, "free.jpg");
        touch(target, "IMG.xmp", "another photo's sidecar");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), batch(&service, &CopyMoveService::batchFinished);
        const quint64 id = service.planTransfer({cr2, free}, target.path(), CopyMoveService::TransferMode::Copy, "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::Skip));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        const QDir out(target.path());
        QVERIFY(out.exists("free.jpg") && !out.exists("IMG.CR2"));
        QCOMPARE(out.entryList(QDir::Files).size(), 2); // free.jpg and the sidecar that was there, nothing under another name
        QFile kept(out.filePath("IMG.xmp"));
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), QByteArray("another photo's sidecar"));
    }
    void aReplacedCompanionIsReportedAndTheOthersProceed() {
        QTemporaryDir source, target;
        const QString cr2 = touch(source, "IMG.CR2");
        const QString jpg = touch(source, "IMG.jpg");
        const QString xmp = touch(source, "IMG.xmp");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), batch(&service, &CopyMoveService::batchFinished), item(&service, &CopyMoveService::itemFinished);
        const quint64 id = service.planTransfer({cr2}, target.path(), CopyMoveService::TransferMode::Copy, "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(QFile::remove(xmp));
        touch(source, "IMG.xmp", "replaced after the confirmation showed it");
        QVERIFY(QFile::remove(jpg));
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(batch[0][1].toInt(), 1);
        QCOMPARE(batch[0][2].toInt(), 2);
        QStringList errors;
        for (const auto& call : item) if (!call[2].toBool()) errors << call[3].toString();
        errors.sort();
        QCOMPARE(errors.size(), 2);
        QVERIFY(errors[0].startsWith("Changed"));
        QVERIFY(errors[1].startsWith("Missing"));
        QVERIFY(!QDir(target.path()).exists("IMG.xmp"));
        QVERIFY(QDir(target.path()).exists("IMG.CR2"));
    }
    void aSupersededTransferPlanCannotBeConfirmed() {
        QTemporaryDir source, target;
        const QString file = touch(source, "IMG.jpg");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady);
        const quint64 first = service.planTransfer({file}, target.path(), CopyMoveService::TransferMode::Copy, "file");
        const quint64 second = service.planTransfer({file}, target.path(), CopyMoveService::TransferMode::Copy, "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(ready[0][0].toULongLong(), second);
        QVERIFY(!service.confirmTransfer(first, CopyMoveService::CollisionPolicy::RenameBoth));
        QCOMPARE(service.planTransfer({}, target.path(), CopyMoveService::TransferMode::Copy, "file"), quint64(0)); // withdraws
        QVERIFY(!service.confirmTransfer(second, CopyMoveService::CollisionPolicy::RenameBoth));
        QVERIFY(QDir(target.path()).isEmpty());
    }
    void transferToAMissingDestinationCannotRun() {
        QTemporaryDir source, target;
        const QString file = touch(source, "IMG.jpg");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady);
        const quint64 id = service.planTransfer({file}, target.filePath("gone"), CopyMoveService::TransferMode::Copy, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(ready[0][1].toMap()["error"].toString(), QString("destinationMissing"));
        QVERIFY(!service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
    }
    void movingIntoTheSameFolderIsRejected() {
        QTemporaryDir source;
        const QString file = touch(source, "IMG.jpg");
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady);
        const quint64 id = service.planTransfer({file}, source.path(), CopyMoveService::TransferMode::Move, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(summary["rejected"].toList().size(), 1);
        QCOMPARE(summary["rejected"].toList().at(0).toMap()["reason"].toString(), QString("sameFolder"));
        QVERIFY(summary["targets"].toList().isEmpty());
        QVERIFY(!service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
    }

    // --- FileOperationService
    void planScopedAssetListsAndTrashesTheIncludedList() {
        QTemporaryDir media, bin;
        const QString cr2 = touch(media, "IMG.CR2");
        const QString jpg = touch(media, "IMG.jpg");
        const QString xmp = touch(media, "IMG.xmp");
        const QString tif = touch(media, "IMG.tif");
        const QString other = touch(media, "other.jpg");
        auto backend = std::make_unique<FakeTrash>(nativeOf(bin.path()));
        FakeTrash* trash = backend.get();
        FileOperationService service(std::move(backend));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped({cr2}, "grid", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(summary["scope"].toString(), QString("asset"));
        QCOMPARE(namesIn(summary["targets"].toList()), (QStringList{"IMG.CR2", "IMG.jpg"}));
        QCOMPARE(namesIn(summary["companions"].toList()), (QStringList{"IMG.jpg", "IMG.tif", "IMG.xmp"}));
        for (const auto& row : summary["companions"].toList()) { // IMG.tif stays, and it may need IMG.xmp
            const QVariantMap companion = row.toMap();
            const QString file = companion["name"].toString();
            QCOMPARE(companion["included"].toBool(), file == "IMG.jpg");
            QCOMPARE(companion["exclusion"].toString(), QString(file == "IMG.tif" ? "notApplicable" : file == "IMG.xmp" ? "needed" : ""));
            QCOMPARE(companion["neededBy"].toString(), QString(file == "IMG.xmp" ? "IMG.tif" : ""));
            QCOMPARE(companion["requestedBy"].toString(), cr2);
        }
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QStringList asked = trash->asked;
        asked.sort();
        QCOMPARE(asked, (QStringList{"IMG.CR2", "IMG.jpg"}));
        QVERIFY(!QFile::exists(cr2) && !QFile::exists(jpg));
        QVERIFY(QFile::exists(xmp) && QFile::exists(tif) && QFile::exists(other));
    }
    void partialFailureIsReportedPerMember() {
        QTemporaryDir media, bin;
        const QString cr2 = touch(media, "IMG.CR2");
        const QString jpg = touch(media, "IMG.jpg");
        auto backend = std::make_unique<FakeTrash>(nativeOf(bin.path()));
        backend->failNames = {"IMG.jpg"};
        FileOperationService service(std::move(backend));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished), removed(&service, &FileOperationService::pathsRemoved);
        const quint64 id = service.planScoped({cr2}, "grid", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        const QVariantList results = finished[0][1].toList();
        QCOMPARE(results.size(), 2);
        QCOMPARE(results[0].toMap()["outcome"].toString(), QString("trashed"));
        QCOMPARE(results[1].toMap()["outcome"].toString(), QString("inUse"));
        QCOMPARE(removed.count(), 1);
        QCOMPARE(removed[0][0].toStringList().size(), 1);
        QVERIFY(!QFile::exists(cr2) && QFile::exists(jpg));
    }
    void aCompanionReplacedBeforeConfirmIsChangedAtExecution() {
        QTemporaryDir media, bin;
        const QString cr2 = touch(media, "IMG.CR2");
        const QString xmp = touch(media, "IMG.xmp");
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped({cr2}, "grid", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(QFile::remove(xmp));
        touch(media, "IMG.xmp", "someone else wrote this sidecar");
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QCOMPARE(finished[0][1].toList().size(), 2);
        QCOMPARE(finished[0][1].toList()[1].toMap()["outcome"].toString(), QString("changed"));
        QVERIFY(QFile::exists(xmp) && !QFile::exists(cr2));
    }
    // C2B: rejected photos go with their sidecars. One that another photo may need stays, and so does one whose photo stays.
    void sidecarsGoAfterTheirPhotos_data() { QTest::addColumn<QString>("scope"); for (const char* scope : {"sidecars", "asset"}) QTest::newRow(scope) << scope; }
    void sidecarsGoAfterTheirPhotos() {
        QFETCH(QString, scope);
        QTemporaryDir media, bin;
        QStringList photos;
        for (const char* file : {"a.jpg", "b.jpg", "d.jpg", "e.jpg", "p.CR2", "p.jpg"}) photos << touch(media, file);
        for (const char* file : {"a.xmp", "b.jpg.xmp", "b.xmp", "d.xmp", "d.gif", "e.xmp", "p.xmp", "p.CR2.xmp", "other.jpg", "other.xmp"}) touch(media, file); // d.gif isn't in the plan
        auto backend = std::make_unique<FakeTrash>(nativeOf(bin.path()));
        backend->failNames = {"e.jpg", "p.jpg"};
        FakeTrash* trash = backend.get();
        FileOperationService service(std::move(backend));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped(photos, "grid", scope);
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(summary["scope"].toString(), scope);
        QVERIFY(!summary["companionsIncomplete"].toBool());
        QCOMPARE(namesIn(summary["targets"].toList()), (QStringList{"a.jpg", "a.xmp", "b.jpg", "b.jpg.xmp", "b.xmp", "d.jpg", "e.jpg", "e.xmp", "p.CR2", "p.CR2.xmp", "p.jpg", "p.xmp"}));
        QStringList staying;
        for (const auto& row : summary["companions"].toList())
            if (const QString file = row.toMap()["name"].toString(); file.endsWith(".xmp") && !row.toMap()["included"].toBool()) staying << file;
        QCOMPARE(staying, QStringList{"d.xmp"});                // and the question can say so
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QStringList left;
        for (const auto& row : finished[0][1].toList()) {
            const QVariantMap result = row.toMap();
            if (result["outcome"].toString() == "trashed") continue;
            left << result["name"].toString();
            if (left.back().endsWith(".xmp")) { QCOMPARE(result["outcome"].toString(), QString("cancelled")); QVERIFY(result["message"].toString().contains(left.back().left(1) + ".jpg")); QCOMPARE(result["kept"].toString(), QString("needed")); }
        }
        left.sort();
        QCOMPARE(left, (QStringList{"e.jpg", "e.xmp", "p.jpg", "p.xmp"}));
        for (const char* file : {"d.gif", "d.xmp", "e.jpg", "e.xmp", "p.jpg", "p.xmp", "other.jpg", "other.xmp"}) QVERIFY2(QFile::exists(media.filePath(file)), file);
        // No sidecar goes before the photos of the folder: what is left there is looked at in between, once.
        const auto isSidecar = [](const QString& file) { return file.endsWith(".xmp"); };
        QVERIFY(std::is_partitioned(trash->asked.begin(), trash->asked.end(), std::not_fn(isSidecar)));
        QCOMPARE(int(std::count_if(trash->asked.begin(), trash->asked.end(), isSidecar)), 4);
        QVERIFY(!trash->asked.contains("e.xmp") && !trash->asked.contains("p.xmp"));
    }
    // A pair of which one file isn't asked for, and a Live Photo's video.
    void onlySidecarsGoWithThePhotos() {
        QTemporaryDir media, bin;
        const QString jpg = touch(media, "c.jpg"), live = touch(media, "live.heic");
        for (const char* file : {"c.CR2", "c.xmp", "c.jpg.xmp", "c.CR2.xmp", "live.mov", "live.xmp"}) touch(media, file);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        service.planScoped({jpg, live}, "grid", "sidecars");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(namesIn(summary["targets"].toList()), (QStringList{"c.jpg", "c.jpg.xmp", "live.heic", "live.xmp"}));
        QStringList staying;
        for (const auto& row : summary["companions"].toList()) if (!row.toMap()["included"].toBool()) staying << row.toMap()["name"].toString();
        staying.sort();
        QCOMPARE(staying, (QStringList{"c.CR2", "c.CR2.xmp", "c.xmp", "live.mov"}));
    }
    // Nobody can say whose sidecars they are once the folder can't be read, so they stay, and the plan says that it doesn't know.
    void sidecarsStayWhenTheirFolderCantBeRead_data() {
        QTest::addColumn<int>("good");                          // so many looks at the folder are answered: for the set, for the plan, and for the run
        QTest::addColumn<QString>("then");                      // a folder that may not be read can look empty, and a drive can go away partway
        for (const int good : {1, 2}) for (const char* then : {"an error", "it looks empty", "it breaks off"}) QTest::addRow("%s, %s", good == 1 ? "for the plan" : "for the run", then) << good << QString(then);
    }
    void sidecarsStayWhenTheirFolderCantBeRead() {
        QFETCH(int, good);
        QFETCH(QString, then);
        struct Once final : assets::detail::LookupBackend {
            assets::detail::LookupBackend& real = assets::detail::activeLookupBackend();
            int good{};
            QString then;
            std::atomic_int reads{};
            bool readDirectory(const fs::path& directory, const std::function<bool(const ListingInput&)>& visit) override {
                if (++reads <= good) return real.readDirectory(directory, visit);
                if (then == "it breaks off") real.readDirectory(directory, visit); // whatever came until then, the sidecar too, isn't all of it
                return then == "it looks empty";
            }
            std::optional<MutationTarget> snapshot(const fs::path& path) override { return real.snapshot(path); }
            bool caseSensitive(const fs::path& directory, const fs::path& sample) override { return real.caseSensitive(directory, sample); }
            std::chrono::steady_clock::time_point now() override { return real.now(); }
        } volume;
        volume.good = good;
        volume.then = then;
        QTemporaryDir media, bin;
        const QString jpg = touch(media, "a.jpg"), xmp = touch(media, "a.xmp");
        assets::detail::setLookupBackendForTests(&volume);
        const auto real = qScopeGuard([] { assets::detail::setLookupBackendForTests(nullptr); });
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped({jpg}, "grid", "sidecars");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(volume.reads.load(), 2);
        QCOMPARE(namesIn(ready[0][1].toMap()["targets"].toList()), good == 1 ? QStringList{"a.jpg"} : QStringList({"a.jpg", "a.xmp"}));
        QCOMPARE(ready[0][1].toMap()["companionsIncomplete"].toBool(), good == 1);
        QCOMPARE(ready[0][1].toMap()["companions"].toList().value(0).toMap()["exclusion"].toString(), QString(good == 1 ? "folderUnread" : ""));
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QVERIFY(!QFile::exists(jpg) && QFile::exists(xmp));
        if (good == 2) QCOMPARE(finished[0][1].toList().value(1).toMap()["kept"].toString(), QString("unread"));
    }
    // A sidecar goes only when no file is left that it may belong to, whatever that file is. It is there before the question, or it comes
    // while the question is open.
    void aSidecarStaysWithEveryFileThatNeedsIt_data() {
        QTest::addColumn<QString>("scope");
        QTest::addColumn<QString>("other");
        QTest::addColumn<bool>("late");
        QStringList others{"IMG.srw", "IMG.crw", "IMG.x3f", "IMG.rwl", "IMG.3fr", "IMG.gpr", "IMG.hif", "IMG.psd", "IMG.tif", "IMG.txt", "IMG"};
        for (const char* scope : {"sidecars", "asset"}) for (const bool late : {false, true}) for (const QString& other : std::as_const(others))
            QTest::addRow("%s, %s %s", scope, qPrintable(other), late ? "comes" : "is there") << scope << other << late;
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
        for (const bool late : {false, true}) QTest::addRow("sidecars, IMG.JPG %s", late ? "comes" : "is there") << "sidecars" << "IMG.JPG" << late; // another file here
#endif
    }
    void aSidecarStaysWithEveryFileThatNeedsIt() {
        QFETCH(QString, scope);
        QFETCH(QString, other);
        QFETCH(bool, late);
        QTemporaryDir media, bin;
        const QStringList photos{touch(media, "IMG.jpg"), touch(media, "plain.jpg")};
        const QString xmp = touch(media, "IMG.xmp"), own = touch(media, "IMG.jpg.xmp"), plain = touch(media, "plain.xmp");
        if (!late) touch(media, other);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped(photos, "grid", scope);
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        // IMG.jpg.xmp is for IMG.jpg alone. Where the two names differ only in case, nobody can tell, so it stays as well.
        const bool sameName = other == "IMG.JPG";
        QStringList planned{"IMG.jpg", "plain.jpg", "plain.xmp"};
        if (late || !sameName) planned << "IMG.jpg.xmp";
        if (late) planned << "IMG.xmp";
        planned.sort();
        QCOMPARE(namesIn(summary["targets"].toList()), planned);
        for (const auto& row : summary["companions"].toList()) if (const QVariantMap one = row.toMap(); one["name"].toString() == "IMG.xmp") {
            QCOMPARE(one["included"].toBool(), late);
            if (sameName) continue;                             // the set itself can't tell whose it is
            QCOMPARE(one["exclusion"].toString(), QString(late ? "" : "needed"));
            QCOMPARE(one["neededBy"].toString(), late ? QString() : other);
        }
        if (late) touch(media, other);
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        for (const auto& row : finished[0][1].toList()) if (const QVariantMap one = row.toMap(); one["name"].toString() == "IMG.xmp") {
            QCOMPARE(one["outcome"].toString(), QString("cancelled"));
            QCOMPARE(one["kept"].toString(), QString("needed"));
            QVERIFY2(one["message"].toString().contains(QStringLiteral("because “%1” may need it").arg(other)), qPrintable(one["message"].toString()));
        }
        QVERIFY(QFile::exists(xmp) && QFile::exists(media.filePath(other)));
        QCOMPARE(QFile::exists(own), sameName);
        for (const QString& gone : photos + QStringList{plain}) QVERIFY2(!QFile::exists(gone), qPrintable(gone));
    }
    // A Live Photo of which only the picture was asked for: IMG.xmp goes with it, and the video keeps the one that has its whole name. When
    // the video was asked for too and can't be moved, it keeps both.
    void aVideoKeepsItsSidecar() {
        for (const bool both : {false, true}) {
            QTemporaryDir media, bin;
            QStringList asked{touch(media, "live.heic")};
            const QString video = touch(media, "live.mov");
            for (const char* file : {"live.xmp", "live.mov.xmp"}) touch(media, file);
            if (both) asked << video;
            auto backend = std::make_unique<FakeTrash>(nativeOf(bin.path()));
            backend->failNames = {"live.mov"};
            FileOperationService service(std::move(backend));
            QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
            const quint64 id = service.planScoped(asked, "grid", both ? "asset" : "sidecars");
            QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
            QCOMPARE(namesIn(ready[0][1].toMap()["targets"].toList()), both ? QStringList({"live.heic", "live.mov", "live.mov.xmp", "live.xmp"}) : QStringList({"live.heic", "live.xmp"}));
            QVERIFY(service.confirm(id));
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
            QVERIFY(!QFile::exists(asked[0]) && QFile::exists(video));
            QVERIFY(QFile::exists(media.filePath("live.mov.xmp")));
            QCOMPARE(QFile::exists(media.filePath("live.xmp")), both);
        }
    }
    // The same where the plan itself takes one file less than was asked for.
    void aSidecarStaysWithWhatIsLeft_data() { QTest::addColumn<QString>("scope"); for (const char* scope : {"sidecars", "asset"}) QTest::newRow(scope) << scope; }
    void aSidecarStaysWithWhatIsLeft() {
        QFETCH(QString, scope);
        QTemporaryDir media, bin;
        const QString a = touch(media, "a.jpg"), b = media.filePath("b.jpg");
        std::error_code error;
        fs::create_hard_link(nativeOf(a), nativeOf(b), error);
        if (error) QSKIP("this volume has no hard links");
        for (const char* file : {"a.xmp", "b.xmp"}) touch(media, file);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped({a, b}, "grid", scope);
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QStringList planned = namesIn(ready[0][1].toMap()["targets"].toList());
        QCOMPARE(planned.size(), 2);
        QCOMPARE(QFileInfo(planned[0]).completeBaseName(), QFileInfo(planned[1]).completeBaseName());
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QVERIFY(QFile::exists(a) != QFile::exists(b));
        QCOMPARE(QFile::exists(media.filePath("a.xmp")), QFile::exists(a));
        QCOMPARE(QFile::exists(media.filePath("b.xmp")), QFile::exists(b));
    }
    // And where nobody can say whether the file is gone.
    void aSidecarStaysInDoubt_data() {
        QTest::addColumn<QString>("scope");
        QTest::addColumn<bool>("late");
        for (const char* scope : {"sidecars", "asset"}) for (const bool late : {false, true}) QTest::addRow("%s, %s", scope, late ? "while the question is open" : "before the plan") << scope << late;
    }
    void aSidecarStaysInDoubt() {
        QFETCH(QString, scope);
        QFETCH(bool, late);
        struct TakesItAway final : assets::detail::LookupBackend {
            assets::detail::LookupBackend& real = assets::detail::activeLookupBackend();
            std::function<void()> then;                         // once, after the first look at the folder
            bool readDirectory(const fs::path& directory, const std::function<bool(const ListingInput&)>& visit) override {
                const bool read = real.readDirectory(directory, visit);
                if (const auto now = std::exchange(then, {})) now();
                return read;
            }
            std::optional<MutationTarget> snapshot(const fs::path& path) override { return real.snapshot(path); }
            bool caseSensitive(const fs::path& directory, const fs::path& sample) override { return real.caseSensitive(directory, sample); }
            std::chrono::steady_clock::time_point now() override { return real.now(); }
        } volume;
        QTemporaryDir media, bin, elsewhere;
        const QString a = touch(media, "a.jpg"), b = touch(media, "b.jpg"), bXmp = touch(media, "b.xmp"), aXmp = touch(media, "a.xmp"), away = elsewhere.filePath("b.jpg");
        if (!late) volume.then = [&] { QFile::rename(b, away); };
        LookupScope lookups(&volume);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped({a, b}, "grid", scope);
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(namesIn(ready[0][1].toMap()["targets"].toList()), late ? QStringList({"a.jpg", "a.xmp", "b.jpg", "b.xmp"}) : QStringList({"a.jpg", "a.xmp"}));
        if (late) QVERIFY(QFile::rename(b, away));
        else {
            const QVariantMap summary = ready[0][1].toMap();
            QCOMPARE(summary["rejected"].toList().value(0).toMap()["sidecars"].toString(), QString("b.xmp"));
            QVERIFY(!summary.contains("sidecarsStaying"));      // no file that is there needs it
            for (const auto& row : summary["companions"].toList()) if (const QVariantMap one = row.toMap(); one["name"].toString() == "b.xmp") QCOMPARE(one["exclusion"].toString(), QString("neededGone"));
            QVERIFY(namesIn(summary["companions"].toList()).contains("b.xmp"));
        }
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QVERIFY(QFile::exists(away) && QFile::exists(bXmp));
        QVERIFY(!QFile::exists(a) && !QFile::exists(aXmp));
        if (!late) return;
        const QVariantMap kept = finished[0][1].toList().value(3).toMap();
        QCOMPARE(kept["name"].toString(), QString("b.xmp"));
        QCOMPARE(kept["kept"].toString(), QString("gone"));
        QVERIFY2(kept["message"].toString().contains(QStringLiteral("“b.jpg” was gone")), qPrintable(kept["message"].toString()));
    }
    // What another program keeps beside a photo never has an .xmp file, so it holds none back. It stays itself, because nobody asked for it.
    void whatNeverHasASidecar_data() {
        QTest::addColumn<QString>("other");
        QTest::addColumn<bool>("named"); // it was asked for with the photo
        for (const char* other : {"IMG.aae", "IMG.THM", "IMG.CR2.pp3", "IMG.pp3", "IMG.CR2.dop"}) for (const bool named : {false, true})
            QTest::addRow("%s%s", other, named ? ", asked for" : "") << QString(other) << named;
    }
    void whatNeverHasASidecar() {
        QFETCH(QString, other);
        QFETCH(bool, named);
        QTemporaryDir media, bin;
        QStringList asked{touch(media, "IMG.CR2")};
        for (const char* file : {"IMG.xmp", "IMG.CR2.xmp"}) touch(media, file);
        const QString beside = touch(media, other);
        if (named) asked << beside;
        auto backend = std::make_unique<FakeTrash>(nativeOf(bin.path()));
        backend->failNames = {other};                           // and when it can't go
        FileOperationService service(std::move(backend));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped(asked, "grid", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(!ready[0][1].toMap().contains("sidecarsStaying"));
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QCOMPARE(QDir(media.path()).entryList(QDir::Files, QDir::Name), QStringList{other});
    }
    // Two folders in one command: each has its own files, and only one keeps its sidecar. A folder is no file that needs one.
    void eachFolderHasItsOwnSidecars_data() { QTest::addColumn<bool>("late"); QTest::newRow("before the plan") << false; QTest::newRow("while the question is open") << true; }
    void eachFolderHasItsOwnSidecars() {
        QFETCH(bool, late);
        QTemporaryDir media, bin;
        QStringList asked;
        for (const char* folder : {"one", "two"}) {
            QVERIFY(QDir(media.path()).mkpath(QString("%1/IMG").arg(folder)) && QDir(media.path()).mkpath(QString("%1/IMG.tif").arg(folder)));
            asked << touch(media, QString("%1/IMG.jpg").arg(folder));
            touch(media, QString("%1/IMG.xmp").arg(folder));
        }
        if (!late) touch(media, "two/IMG.txt");
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped(asked, "grid", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(ready[0][1].toMap()["targets"].toList().size(), late ? 4 : 3);
        QCOMPARE(ready[0][1].toMap()["sidecarsStaying"].toInt(), late ? 0 : 1);
        if (late) touch(media, "two/IMG.txt");
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QCOMPARE(QDir(media.filePath("one")).entryList(QDir::Files, QDir::Name), QStringList());
        QCOMPARE(QDir(media.filePath("two")).entryList(QDir::Files, QDir::Name), (QStringList{"IMG.txt", "IMG.xmp"}));
        for (const char* folder : {"one/IMG", "one/IMG.tif", "two/IMG", "two/IMG.tif"}) QVERIFY2(QDir(media.filePath(folder)).exists(), folder);
    }
    // What is in the list twice says how. Only another name of a file is something that stays behind.
    void whyAnItemIsLeftOut() {
        QTemporaryDir media, bin;
        QVERIFY(QDir(media.path()).mkpath("trip"));
        const QString a = touch(media, "a.jpg"), b = media.filePath("b.jpg"), inside = touch(media, "trip/c.jpg");
        std::error_code error;
        fs::create_hard_link(nativeOf(a), nativeOf(b), error);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        QStringList asked{a, a, media.filePath("trip"), media.filePath("trip"), inside};
        if (!error) asked << b;
        service.planScoped(asked, "grid", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(namesIn(summary["targets"].toList()), (QStringList{"a.jpg", "trip"}));
        QStringList said;
        for (const auto& row : summary["rejected"].toList()) said << row.toMap()["name"].toString() + ' ' + row.toMap()["reason"].toString();
        said.sort();
        QStringList expected{"a.jpg listedTwice", "c.jpg duplicate", "trip listedTwice"};
        if (!error) expected.insert(1, "b.jpg anotherName");
        QCOMPARE(said, expected);
        if (error) QSKIP("this volume has no hard links, so that part wasn't checked");
    }
    // 20,000 sidecars that stay. It says how long the interface thread was held at once, and has no limit for it.
    void manyThatStay() {
#ifdef Q_OS_WIN
        constexpr int kMany = 4000;                             // files take much longer to make there
#else
        constexpr int kMany = 20000;
#endif
        QTemporaryDir media, bin;
        QStringList photos;
        for (int i = 0; i < kMany; ++i) {
            const QString stem = QString("p%1").arg(i, 5, 10, QLatin1Char('0'));
            photos << touch(media, stem + ".jpg", "x");
            touch(media, stem + ".xmp", "x");
            touch(media, stem + ".txt", "x");
        }
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QVariantMap summary;
        QObject receiver;
        QObject::connect(&service, &FileOperationService::planReady, &receiver, [&](quint64, const QVariantMap& plan) { summary = plan; });
        QElapsedTimer all, turn;
        all.start();
        service.planScoped(photos, "grid", "asset");
        const qint64 command = all.elapsed();
        qint64 longest = 0;
        QDeadlineTimer limit(8 * kWait);
        while (summary.isEmpty() && !limit.hasExpired()) {
            turn.start();
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            longest = std::max(longest, turn.nsecsElapsed());
        }
        qInfo("%d photos of which each leaves its sidecar: the plan after %lld ms, the command %lld ms, the longest wait meanwhile %lld us", kMany,
              static_cast<long long>(all.elapsed()), static_cast<long long>(command), static_cast<long long>(longest / 1000));
        QCOMPARE(summary["targets"].toList().size(), kMany);
        QCOMPARE(summary["sidecarsStaying"].toInt(), kMany);
        int named = 0;
        for (const auto& row : summary["companions"].toList()) named += row.toMap()["exclusion"].toString() == "needed";
        QVERIFY(named > 0 && named <= 2 * int(kMaxExcludedListed));
        QCOMPARE(named + summary["companionsNotListed"].toInt(), kMany);
    }
    // The person named each file. A sidecar stays with a photo that they named too, and goes when they named only the sidecar.
    void sidecarsAmongTheNamedFiles() {
        QTemporaryDir media, bin;
        const QStringList named{touch(media, "a.xmp"), touch(media, "a.jpg"), touch(media, "c.xmp"), touch(media, "d.xmp"), touch(media, "d.jpg")};
        touch(media, "c.jpg");
        auto backend = std::make_unique<FakeTrash>(nativeOf(bin.path()));
        backend->failNames = {"a.jpg"};
        FileOperationService service(std::move(backend));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped(named, "grid", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(ready[0][1].toMap()["targets"].toList().size(), 5);
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QCOMPARE(QDir(media.path()).entryList(QDir::Files, QDir::Name), (QStringList{"a.jpg", "a.xmp", "c.jpg"}));
    }
    // Stop during the look at the folder is a Stop, and no sidecar is said to stay for a file.
    void stopWhileTheFolderIsReadAgain() {
        struct Stops final : assets::detail::LookupBackend {
            assets::detail::LookupBackend& real = assets::detail::activeLookupBackend();
            std::atomic_int reads{};
            std::function<void()> stop;
            bool readDirectory(const fs::path& directory, const std::function<bool(const ListingInput&)>& visit) override { if (++reads == 3) stop(); return real.readDirectory(directory, visit); }
            std::optional<MutationTarget> snapshot(const fs::path& path) override { return real.snapshot(path); }
            bool caseSensitive(const fs::path& directory, const fs::path& sample) override { return real.caseSensitive(directory, sample); }
            std::chrono::steady_clock::time_point now() override { return real.now(); }
        } volume;
        QTemporaryDir media, bin;
        const QString jpg = touch(media, "a.jpg"), xmp = touch(media, "a.xmp");
        LookupScope lookups(&volume);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const quint64 id = service.planScoped({jpg}, "grid", "sidecars");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        volume.stop = [&] { QMetaObject::invokeMethod(&service, [&] { service.cancel(id); }, Qt::BlockingQueuedConnection); };
        QVERIFY(service.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QVERIFY(!QFile::exists(jpg) && QFile::exists(xmp));
        const QVariantMap last = finished[0][1].toList().value(1).toMap();
        QCOMPARE(last["outcome"].toString(), QString("cancelled"));
        QVERIFY(!last.contains("kept") && last["message"].toString().isEmpty());
    }
    // One look at the folder for the set, one for the plan and one for the run, however many sidecars there are. And one that stays is
    // named also where the list of companions has ended.
    void theFolderIsReadOnceEachTime() {
        for (const int count : {2, 300}) {
            QTemporaryDir media, bin;
            QStringList photos;
            for (int i = 0; i < count; ++i) { const QString stem = QString("p%1").arg(i, 3, 10, QLatin1Char('0')); photos << touch(media, stem + ".jpg"); touch(media, stem + ".xmp"); }
            const QString last = QFileInfo(photos.back()).completeBaseName();
            touch(media, last + ".txt");
            CountingRealVolume volume;
            LookupScope lookups(&volume);
            const auto reads = [&] { int sum = 0; for (const auto& folder : volume.reads) sum += folder.second; return sum; };
            FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
            QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
            const quint64 id = service.planScoped(photos, "grid", "sidecars");
            QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
            QCOMPARE(reads(), 2);
            QCOMPARE(ready[0][1].toMap()["targets"].toList().size(), 2 * count - 1);
            QStringList staying;
            for (const auto& row : ready[0][1].toMap()["companions"].toList()) if (!row.toMap()["included"].toBool()) staying << row.toMap()["name"].toString();
            QCOMPARE(staying, QStringList{last + ".xmp"});
            QVERIFY(service.confirm(id));
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
            QCOMPARE(reads(), 3);
            QCOMPARE(QDir(media.path()).entryList(QDir::Files, QDir::Name), (QStringList{last + ".txt", last + ".xmp"}));
        }
    }
    void planOutputOnlyGainsTheCompanionKeys() {
        QTemporaryDir media, bin;
        const QString jpg = touch(media, "IMG.jpg");
        touch(media, "IMG.xmp");
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        service.plan({jpg}, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QStringList keys = summary.keys();
        keys.sort();
        // Today's keys, plus scope and companions and the two the contract's confirmation needs (a count, and the budget notice).
        QCOMPARE(keys, (QStringList{"companions", "companionsIncomplete", "companionsNotListed", "contentCountComplete", "contentFiles", "contentFolders",
                                    "fileCount", "folderCount", "id", "origin", "rejected", "scope", "targets", "trashName"}));
        QCOMPARE(summary["scope"].toString(), QString("file"));
        QCOMPARE(namesIn(summary["targets"].toList()), QStringList{"IMG.jpg"}); // never implicit
        QCOMPARE(namesIn(summary["companions"].toList()), QStringList{"IMG.xmp"});
        QVERIFY(!summary["companions"].toList()[0].toMap()["included"].toBool());
    }
    void anUnknownScopeIsFileOnly() {
        QTemporaryDir media, bin;
        const QString jpg = touch(media, "IMG.jpg");
        touch(media, "IMG.xmp");
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        service.planScoped({jpg}, "grid", "whole-folder");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(ready[0][1].toMap()["scope"].toString(), QString("file"));
        QCOMPARE(namesIn(ready[0][1].toMap()["targets"].toList()), QStringList{"IMG.jpg"});
    }
    void theBudgetReachesTheSummary() {
        QTemporaryDir media, bin;
        const QString jpg = touch(media, "IMG.jpg");
        FakeVolume volume;
        volume.costPerRead = std::chrono::milliseconds(kExpandBudgetMs);
        volume.directories[nativeOf(media.path())] = {"IMG.jpg"};
        InstallVolume install(volume);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        service.planScoped({jpg}, "grid", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QVERIFY(ready[0][1].toMap()["companionsIncomplete"].toBool());
        QCOMPARE(ready[0][1].toMap()["targets"].toList().size(), 1);
    }
    void companionSummaryIsBounded() {
        QTemporaryDir media, bin;
        FakeVolume volume;
        InstallVolume install(volume);
        const fs::path dir = nativeOf(media.path());
        QStringList files, requested;
        for (int i = 0; i < 400; ++i) {
            files << QString("IMG_%1.CR2").arg(i) << QString("IMG_%1.JPG").arg(i);
            requested << touch(media, QString("IMG_%1.CR2").arg(i));
            touch(media, QString("IMG_%1.JPG").arg(i)); // a companion that isn't there would be listed as staying
        }
        volume.directories[dir] = files;
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        service.plan(requested, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        const QVariantMap summary = ready[0][1].toMap();
        QCOMPARE(summary["companions"].toList().size(), int(kMaxExcludedListed));
        QCOMPARE(summary["companionsNotListed"].toInt(), 400 - int(kMaxExcludedListed));
        service.planScoped(requested, "grid", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 2, kWait);
        const QVariantMap asset = ready[1][1].toMap();
        QCOMPARE(asset["companions"].toList().size(), int(kMaxExcludedListed));
        QCOMPARE(asset["companionsNotListed"].toInt(), 400 - int(kMaxExcludedListed));
        QVERIFY(asset["companions"].toList()[0].toMap()["included"].toBool());
    }
    void cancelDuringLookupsLeavesNoConfirmablePlan() {
        QTemporaryDir media, bin;
        const QString jpg = touch(media, "IMG.jpg");
        GatedVolume volume;
        InstallVolume install(volume);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        const quint64 id = service.planScoped({jpg}, "grid", "asset");
        QTRY_VERIFY_WITH_TIMEOUT(volume.entered.load() == 1, kWait);
        service.cancel(id);
        QVERIFY(!service.confirm(id));
        volume.release();
        // A later plan's result is the barrier that proves the cancelled one reported nothing.
        const quint64 next = service.planScoped({jpg}, "grid", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(ready[0][0].toULongLong(), next);
        QVERIFY(!service.confirm(id));
        QVERIFY(QFile::exists(jpg));
    }
    void aScopeSwitchSupersedesThePlanBeingBuilt() {
        QTemporaryDir media, bin;
        const QString jpg = touch(media, "IMG.jpg");
        touch(media, "IMG.xmp");
        GatedVolume volume;
        assets::detail::setLookupBackendForTests(&volume);
        FileOperationService service(std::make_unique<FakeTrash>(nativeOf(bin.path())));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        const quint64 fileScope = service.plan({jpg}, "grid");
        QTRY_VERIFY_WITH_TIMEOUT(volume.entered.load() == 1, kWait);
        const quint64 assetScope = service.planScoped({jpg}, "grid", "asset");
        volume.release();
        assets::detail::setLookupBackendForTests(nullptr); // the second plan's lookups run on the real volume
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        QCOMPARE(ready[0][0].toULongLong(), assetScope);
        QCOMPARE(ready[0][1].toMap()["scope"].toString(), QString("asset"));
        QVERIFY(!service.confirm(fileScope));
    }

    // ---- B1 round 2: what counts as one asset (R3, I-3), and one read of the destination (R2, I-2)
    void fileScopeKeepsAFullNameSidecarWithItsFile() {
        QTemporaryDir source, target;
        const QString cr2 = touch(source, "IMG.CR2"), xmp = touch(source, "IMG.CR2.xmp");
        touch(target, "IMG.CR2", "another photo");
        CopyMoveService service;
        const QVariantMap summary = planOf(service, {cr2, xmp}, target.path(), "file");
        QCOMPARE(namesIn(summary["targets"].toList(), "renamedTo"), (QStringList{"IMG (2).CR2", "IMG (2).CR2.xmp"}));
    }
    void unrelatedFilesThatShareAStemAreSeparateAssets() {
        QTemporaryDir source, target;
        const QString txt = touch(source, "notes.txt"), pdf = touch(source, "notes.pdf");
        touch(target, "notes.txt", "other notes");
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished);
        QVariantMap summary = planOf(service, {txt, pdf}, target.path(), "asset");
        QCOMPARE(namesIn(summary["targets"].toList(), "renamedTo"), (QStringList{"", "notes (2).txt"}));
        QVERIFY(service.confirmTransfer(summary["id"].toULongLong(), CopyMoveService::CollisionPolicy::Skip));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(QFile::exists(target.filePath("notes.pdf"))); // skip leaves only what collides
        QCOMPARE(QDir(target.path()).entryList(QDir::Files).size(), 2);
    }
    void aFileInNoGroupIsNumberedWithItsSidecars() {
        QTemporaryDir source, target;
        const QString psd = touch(source, "art.psd"), txt = touch(source, "art.txt");
        for (const char* file : {"art.psd.xmp", "art.xmp"}) touch(source, file);
        touch(target, "art.psd", "another one");
        CopyMoveService service;
        QCOMPARE(namesIn(planOf(service, {psd}, target.path(), "sidecars")["targets"].toList(), "renamedTo"), (QStringList{"art (2).psd", "art (2).psd.xmp", "art (2).xmp"}));
        const QVariantMap both = planOf(service, {psd, txt}, target.path(), "sidecars");
        QCOMPARE(namesIn(both["targets"].toList(), "renamedTo"), (QStringList{"art (2).psd", "art (2).psd.xmp", "art (2).txt", "art (2).xmp"})); // the two share art.xmp
        QVERIFY(!both.contains("otherCompanions"));
    }
    void aLeftOutDerivedKeepsItsOwnSidecar() {
        QTemporaryDir source, target;
        const QString cr2 = touch(source, "IMG.CR2"), tif = touch(source, "IMG.tif"), tifXmp = touch(source, "IMG.tif.xmp");
        touch(target, "IMG.tif", "another export");
        CopyMoveService service;
        for (const QString scope : {"file", "asset"}) {
            const QVariantMap summary = planOf(service, {cr2, tif, tifXmp}, target.path(), scope);
            QVariantMap renamed;
            for (const auto& row : summary["targets"].toList()) renamed[row.toMap()["name"].toString()] = row.toMap()["renamedTo"];
            QCOMPARE(renamed["IMG.tif"].toString(), QString("IMG (2).tif"));
            QCOMPARE(renamed["IMG.tif.xmp"].toString(), QString("IMG (2).tif.xmp"));
            QCOMPARE(renamed["IMG.CR2"].toString(), QString()); // the photo is another asset, and nothing collides with it
        }
    }
    void aNameTakenAfterThePlanSkipsTheWholeAsset() {
        QTemporaryDir source, target;
        const QString cr2 = touch(source, "IMG.CR2"), jpg = touch(source, "IMG.jpg");
        const QString free = touch(source, "free.png");
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::itemFinished), batch(&service, &CopyMoveService::batchFinished);
        const QVariantMap summary = planOf(service, {cr2, free}, target.path(), "asset");
        QVERIFY(summary["collisions"].toList().isEmpty());
        touch(target, "IMG.jpg", "arrived after the plan");
        QVERIFY(service.confirmTransfer(summary["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        const QDir out(target.path());
        QStringList landed = out.entryList(QDir::Files);
        landed.sort();
        QCOMPARE(landed, (QStringList{"IMG.jpg", "free.png"})); // nothing of the asset, under any name
        QFile kept(out.filePath("IMG.jpg"));
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), QByteArray("arrived after the plan"));
        QStringList reported;
        for (const auto& args : finished) {
            if (!args[2].toBool()) {
                QVERIFY2(args[3].toString().startsWith("DestinationChanged"), qPrintable(args[3].toString()));
                reported << QFileInfo(args[0].toString()).fileName();
            }
        }
        reported.sort();
        QCOMPARE(reported, (QStringList{"IMG.CR2", "IMG.jpg"}));
        QCOMPARE(batch[0][2].toInt(), 2);
    }
    void theDestinationIsReadOnceWithEveryEntry() {
        QTemporaryDir source, target;
        QStringList paths;
        for (int i = 0; i < 20; ++i) {
            paths << touch(source, QString("p%1.png").arg(i));
            touch(target, QString("p%1.png").arg(i), "taken");
        }
        paths << touch(source, ".hidden"); // hidden entries count
        touch(target, ".hidden", "taken");
        paths << touch(source, "linked.png");
#ifndef Q_OS_WIN
        QVERIFY(QFile::link(target.filePath("nowhere"), target.filePath("linked.png"))); // and so does a link that resolves nowhere
#else
        touch(target, "linked.png", "taken");
#endif
        CountingRealVolume volume;
        LookupScope scope(&volume);
        CopyMoveService service;
        const QVariantMap summary = planOf(service, paths, target.path(), "file");
        QCOMPARE(summary["collisions"].toList().size(), 22);
        QCOMPARE(volume.reads[QDir::cleanPath(target.path())], 1);
        QVERIFY(!QFileInfo::exists(target.filePath("nowhere")));
    }
    void namesFollowTheVolumesCaseRule() {
        QTemporaryDir source, target;
        const QString jpg = touch(source, "IMG.jpg");
        touch(target, "img.JPG", "another photo");
        CountingRealVolume volume;
        LookupScope scope(&volume);
        CopyMoveService service;
        volume.forceCaseSensitive = false; // NTFS, APFS: one name
        QVariantMap summary = planOf(service, {jpg}, target.path(), "file");
        QCOMPARE(namesIn(summary["collisions"].toList()), QStringList{"IMG.jpg"});
        QCOMPARE(namesIn(summary["targets"].toList(), "renamedTo"), QStringList{"IMG (2).jpg"});
        volume.forceCaseSensitive = true; // ext4: two names
        summary = planOf(service, {jpg}, target.path(), "file");
        QVERIFY(summary["collisions"].toList().isEmpty());
        // Two sources whose names differ only in case can't land on one name of an insensitive volume.
        QTemporaryDir other;
        const QString upper = touch(other, "IMG.JPG");
        volume.forceCaseSensitive = false;
        summary = planOf(service, {jpg, upper}, QDir(target.path()).filePath("."), "file");
        QCOMPARE(namesIn(summary["targets"].toList(), "renamedTo"), (QStringList{"IMG (2).jpg", "IMG (3).JPG"}));
    }
    void theNumberSearchStopsOnCancelAndAtItsLimit() {
        std::stop_source stop;
        int asked = 0;
        stop.request_stop();
        QCOMPARE(assets::detail::firstFreeNumber([&](int) { ++asked; return false; }, stop.get_token()), 0);
        QCOMPARE(asked, 0);
        QCOMPARE(assets::detail::firstFreeNumber([&](int n) { return n == 7; }), 7);
        assets::detail::setNumberLimitForTests(5);
        QCOMPARE(assets::detail::firstFreeNumber([&](int n) { return n == 7; }), 0);
        assets::detail::setNumberLimitForTests(0);
    }
    void theDestinationReadStopsOnCancel() {
        QTemporaryDir target;
        for (int i = 0; i < 3; ++i) touch(target, QString("p%1.png").arg(i));
        std::stop_source stop;
        stop.request_stop();
        const auto names = assets::detail::NameSet::read(assets::detail::nativePath(target.path()), stop.get_token());
        QVERIFY(!names.listed());
        QVERIFY(assets::detail::NameSet::read(assets::detail::nativePath(target.path())).listed());
    }

    // ---- F-007: a copy never truncates or writes through a name that is taken, whenever it was taken
    void aDanglingLinkAtTheTargetIsNeverWrittenThrough() {
        QTemporaryDir source, target, outside;
        const QString a = touch(source, "a", "ours");
        const QString escaped = outside.filePath("escaped.txt");
        // Windows: a junction, which needs no privilege, to a folder that is then removed. Elsewhere: a symbolic link.
        const QString link = target.filePath("a");
        QVERIFY(QDir().mkpath(escaped) && cstest::makeFolderAlias(escaped, link));
        const auto removeLink = qScopeGuard([&] { cstest::removeFolderAlias(link); });
        QVERIFY(QDir().rmdir(escaped));
        QVERIFY(!QFileInfo::exists(escaped)); // the link resolves nowhere, and still takes the name
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished);
        // Unplanned (enqueueTransfer), under each policy that writes a new file or skips.
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::Skip);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 2, kWait);
        // Planned: the link is a collision the confirmation shows.
        const QVariantMap summary = planOf(service, {a}, target.path(), "file");
        QCOMPARE(namesIn(summary["collisions"].toList()), QStringList{"a"});
        QVERIFY(service.confirmTransfer(summary["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 3, kWait);
        QVERIFY(!QFileInfo::exists(escaped));                // nothing written outside the destination
        QVERIFY(assets::detail::occupiedOnDisk(link));
        QCOMPARE(contents(target.filePath("a (2)")), QByteArray("ours"));
        QCOMPARE(contents(target.filePath("a (3)")), QByteArray("ours"));
        QCOMPARE(cstest::entriesIn(target.path()).size(), 3);
    }
    void aNameTakenJustBeforeTheOpenIsNeverTruncated() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.txt", "ours"), b = touch(source, "b.txt", "ours");
        int taken = 0;
        FaultHookScope hook([&](copy_safety::FaultPoint point, const QString& path, qint64) {
            if (point == copy_safety::FaultPoint::BeforeOpen && QFileInfo(path).fileName() == "a.txt" && !taken++) {
                QFile theirs(path);
                if (theirs.open(QIODevice::WriteOnly | QIODevice::NewOnly)) theirs.write("theirs");
            }
            return false;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        // Unplanned: the next free name.
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(target.filePath("a.txt")), QByteArray("theirs"));
        QCOMPARE(contents(target.filePath("a (2).txt")), QByteArray("ours"));
        // Planned: its confirmed name or nothing, and the plan said "a.txt" was free.
        QVERIFY(QFile::remove(target.filePath("a.txt")) && QFile::remove(target.filePath("a (2).txt")));
        taken = 0;
        const QVariantMap summary = planOf(service, {a, b}, target.path(), "file");
        QVERIFY(summary["collisions"].toList().isEmpty());
        finished.clear();
        QVERIFY(service.confirmTransfer(summary["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 2, kWait);
        QCOMPARE(contents(target.filePath("a.txt")), QByteArray("theirs"));
        QCOMPARE(contents(target.filePath("b.txt")), QByteArray("ours"));
        QVERIFY(!QFileInfo::exists(target.filePath("a (2).txt")));
        const QStringList failures = failuresOf(finished);
        QCOMPARE(failures.size(), 1);
        QVERIFY2(failures[0].startsWith("a.txt: DestinationChanged"), qPrintable(failures[0]));
    }
    void anExhaustedNameSearchOverwritesNothing() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.txt", "ours");
        touch(target, "a.txt", "first");
        touch(target, "a (2).txt", "second");
        touch(target, "a (3).txt", "third");
        NumberLimitScope limit(4); // only (2) and (3) may be tried
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        const QStringList failures = failuresOf(finished);
        QCOMPARE(failures.size(), 1);
        QVERIFY2(failures[0].contains("No numbered name is free"), qPrintable(failures[0])); // said, not an open error
        // The plan says so before anything runs, and has nothing to confirm.
        const QVariantMap summary = planOf(service, {a}, target.path(), "file");
        QCOMPARE(namesIn(summary["rejected"].toList(), "reason"), QStringList{"noFreeName"});
        QVERIFY(summary["targets"].toList().isEmpty());
        QVERIFY(!service.confirmTransfer(summary["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth));
        QCOMPARE(contents(target.filePath("a.txt")), QByteArray("first"));
        QCOMPARE(contents(target.filePath("a (2).txt")), QByteArray("second"));
        QCOMPARE(contents(target.filePath("a (3).txt")), QByteArray("third"));
        QCOMPARE(QDir(target.path()).entryList(QDir::Files).size(), 3);
    }

    // ---- R4: a copy into the source's own folder collides only with itself
    void aCopyIntoItsOwnFolderCollidesWithItself() {
        QTemporaryDir here, elsewhere;
        const QString mine = touch(here, "p.png"), theirs = touch(elsewhere, "q.png");
        touch(here, "q.png", "a different file");
        CopyMoveService service;
        const QVariantMap summary = planOf(service, {mine, theirs}, here.path(), "file");
        QVariantMap self;
        for (const auto& row : summary["collisions"].toList()) self[row.toMap()["name"].toString()] = row.toMap()["self"];
        QCOMPARE(self.size(), 2);
        QCOMPARE(self["p.png"].toBool(), true);
        QCOMPARE(self["q.png"].toBool(), false);
    }

    // ---- F-008: a move that copied but kept its source says so once, as a success with a warning
    void aMoveThatKeptItsSourceIsOneWarnedSuccess() {
        QTemporaryDir source;
        // GLANCELOT_CROSS_VOLUME_DIR (any platform) or /dev/shm gives a real second volume. Without one, the rename is made to
        // fail, which sends the move through the same copy, so this runs everywhere.
        QString otherVolume = qEnvironmentVariable("GLANCELOT_CROSS_VOLUME_DIR");
        if (otherVolume.isEmpty()) {
            for (const QString& candidate : {QStringLiteral("/dev/shm"), QDir::homePath()}) {
                QFileInfo info(candidate);
                if (!info.isDir() || !info.isWritable()) continue;
                if (QStorageInfo(candidate).device() != QStorageInfo(source.path()).device()) {
                    otherVolume = candidate;
                    break;
                }
            }
        }
        QTemporaryDir target(QDir(otherVolume.isEmpty() ? QDir::tempPath() : otherVolume).filePath("glancelot-b1-XXXXXX"));
        QVERIFY(target.isValid());
        const QString a = touch(source, "a.txt", "ours");
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
            return point == copy_safety::FaultPoint::RemoveSource || point == copy_safety::FaultPoint::BeforeRename;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(finished.count(), 1); // one report per item
        QCOMPARE(finished[0][2].toBool(), true);
        QVERIFY2(finished[0][3].toString().startsWith("SourceKept"), qPrintable(finished[0][3].toString()));
        QVERIFY(QFile::exists(a));
        QCOMPARE(contents(target.filePath("a.txt")), QByteArray("ours"));
    }

    // ---- Round 3, N-1: a same-volume move never replaces what appears at its target name, whenever it appears
    void renameNoReplaceNeverReplaces() {
        QTemporaryDir dir;
        const QString a = touch(dir, "a.txt", "ours"), taken = touch(dir, "taken.txt", "theirs");
        QVERIFY(!copy_safety::renameNoReplace(a, taken));
        QCOMPARE(contents(a), QByteArray("ours"));
        QCOMPARE(contents(taken), QByteArray("theirs"));
        QVERIFY(QDir(dir.path()).mkpath("folder") && QDir(dir.path()).mkpath("empty"));
        QVERIFY(!copy_safety::renameNoReplace(dir.filePath("folder"), dir.filePath("empty"))); // rename(2) replaces an empty folder
        QVERIFY(QFileInfo(dir.filePath("folder")).isDir());
        QVERIFY(!copy_safety::createNewFolder(dir.filePath("empty")));
        QVERIFY(copy_safety::createNewFolder(dir.filePath("new")) && QFileInfo(dir.filePath("new")).isDir());
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
        QVERIFY(copy_safety::renameNoReplace(a, dir.filePath("b.txt")));
        QVERIFY(!QFileInfo::exists(a));
        QCOMPARE(contents(dir.filePath("b.txt")), QByteArray("ours"));
        // A rename that only changes case isn't refused as "taken".
        QVERIFY(copy_safety::renameNoReplace(dir.filePath("b.txt"), dir.filePath("B.txt")));
        QVERIFY(cstest::entriesIn(dir.path()).contains("B.txt") && !cstest::entriesIn(dir.path()).contains("b.txt"));
#endif
    }
    void aNameTakenDuringAMoveIsNeverReplaced_data() {
        QTest::addColumn<bool>("folder");
        QTest::newRow("file") << false;
        QTest::newRow("folder") << true;
    }
    void aNameTakenDuringAMoveIsNeverReplaced() {
        QFETCH(bool, folder);
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        const auto make = [&] { // "a": a file, or a folder with one file in it
            if (!folder) return touch(source, "a", "ours");
            [&] { QVERIFY(QDir(source.path()).mkpath("a")); }();
            touch(source, "a/in.txt", "ours");
            return source.filePath("a");
        };
        const auto inside = [&](const QString& path) { return folder ? path + "/in.txt" : path; };
        const QString a = make();
        int taken = 0;
        // Both points are inside the helpers, after every check the service makes, right before the system call.
        FaultHookScope hook([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeRename && QFileInfo(path).fileName() == "a" && !taken++) {
                if (folder) QDir().mkpath(path);
                QFile theirs(inside(path));
                if (theirs.open(QIODevice::WriteOnly | QIODevice::NewOnly)) theirs.write("theirs");
            }
            return false;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        // Planned: its confirmed name or nothing.
        const QVariantMap summary = planOf(service, {a}, target.path(), "file", CopyMoveService::TransferMode::Move);
        QVERIFY(summary["collisions"].toList().isEmpty());
        QVERIFY(service.confirmTransfer(summary["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(taken, 1);
        QCOMPARE(contents(inside(target.filePath("a"))), QByteArray("theirs"));
        QCOMPARE(contents(inside(a)), QByteArray("ours"));
        QCOMPARE(cstest::entriesIn(target.path()), QStringList{"a"});
        const QStringList failures = failuresOf(finished);
        QCOMPARE(failures.size(), 1);
        QVERIFY2(failures[0].startsWith("a: DestinationChanged"), qPrintable(failures[0]));
        // Unplanned: the next free name.
        QVERIFY(folder ? QDir(target.filePath("a")).removeRecursively() : QFile::remove(target.filePath("a")));
        taken = 0;
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 2, kWait);
        QCOMPARE(contents(inside(target.filePath("a"))), QByteArray("theirs"));
        QCOMPARE(contents(inside(target.filePath("a (2)"))), QByteArray("ours"));
        QVERIFY(!QFileInfo::exists(a));
        QCOMPARE(batch[1][2].toInt(), 0);
    }
    void aFolderTakenBeforeItIsCreatedIsNeverMergedInto() {
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("a"));
        touch(source, "a/in.txt", "ours");
        int taken = 0;
        FaultHookScope hook([&](copy_safety::FaultPoint point, const QString& path, qint64) {
            if (point == copy_safety::FaultPoint::BeforeCreateFolder && QFileInfo(path).fileName() == "a" && !taken++) QDir().mkpath(path);
            return false;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        const QVariantMap summary = planOf(service, {source.filePath("a")}, target.path(), "file");
        QVERIFY(service.confirmTransfer(summary["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(taken, 1);
        QVERIFY(QDir(target.filePath("a")).isEmpty());
        QCOMPARE(failuresOf(finished).size(), 1);
        QVERIFY(failuresOf(finished)[0].startsWith("a: DestinationChanged"));
    }
    // A target that no command could change again is named before anything runs, and a sidecar doesn't go without its photo.
    void aTargetPathThatWouldBeTooLongIsRefused() {
        QTemporaryDir source, target;
        const QString photo = touch(source, "photo.cr2"), other = touch(source, "b.jpg");
        touch(source, "photo.cr2.xmp");
        const auto back = qScopeGuard([] { copy_safety::targetLimitForTesting = 0; });
        const qsizetype length = target.filePath("photo.cr2.xmp").size(); // only the sidecar gets that long
        for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
            CopyMoveService service;
            copy_safety::targetLimitForTesting = length + 1;
            QCOMPARE(planOf(service, {photo, other}, target.path(), "asset", mode)["targets"].toList().size(), 3);
            copy_safety::targetLimitForTesting = length;
            const QVariantMap summary = planOf(service, {photo, other}, target.path(), "asset", mode);
            QCOMPARE(namesIn(summary["targets"].toList()), QStringList{"b.jpg"});
            QCOMPARE(namesIn(summary["rejected"].toList()), (QStringList{"photo.cr2", "photo.cr2.xmp"}));
            QCOMPARE(namesIn(summary["rejected"].toList(), "reason"), (QStringList{"targetTooLong", "targetTooLong"}));
        }
    }
    // A sidecar that may belong to two photos stays with the one that can't go, and the other one then gets the name it has without it: its own,
    // or a number where the sidecar of another photo has that name.
    void aSidecarStaysWithAPhotoThatCantGo_data() {
        QTest::addColumn<bool>("tooLong"); // otherwise no number is free for it
        QTest::newRow("its path would be too long") << true;
        QTest::newRow("no number is free") << false;
    }
    void aSidecarStaysWithAPhotoThatCantGo() {
        QFETCH(bool, tooLong);
        QTemporaryDir source, target;
        const QString raw = touch(source, "IMG.CR2"), other = touch(source, "IMG.tiff");
        touch(source, "IMG.xmp");
        const auto back = qScopeGuard([] { copy_safety::targetLimitForTesting = 0; });
        if (tooLong) copy_safety::targetLimitForTesting = target.filePath("IMG.tiff").size(); // one character more than the others have
        else {
            for (const char* name : {"IMG.tiff", "IMG.xmp"}) touch(target, name, "there");
            QVERIFY(QDir(target.path()).mkdir("IMG (2).tiff")); // a folder takes the name too, and no photo would share "IMG (2).xmp"
        }
        NumberLimitScope limit(3); // only (2) may be tried
        CopyMoveService service;
        for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
            const bool move = mode == CopyMoveService::TransferMode::Move;
            const QVariantMap summary = planOf(service, {raw, other}, target.path(), "asset", mode);
            QCOMPARE(namesIn(summary["targets"].toList()), move ? QStringList{"IMG.CR2"} : (QStringList{"IMG.CR2", "IMG.xmp"}));
            QCOMPARE(namesIn(summary["targets"].toList(), "renamedTo"), move ? QStringList{tooLong ? "" : "IMG (2).CR2"} : tooLong ? (QStringList{"", ""}) : (QStringList{"IMG (2).CR2", "IMG (2).xmp"}));
            QCOMPARE(namesIn(summary["rejected"].toList()), QStringList{"IMG.tiff"});
            QCOMPARE(namesIn(summary["rejected"].toList(), "reason"), QStringList{tooLong ? "targetTooLong" : "noFreeName"});
            QCOMPARE(summary["rejected"].toList().value(0).toMap()["sidecars"].toString(), move ? QString("IMG.xmp") : QString());
        }
    }
    // What the service does where it writes to such a path all the same.
    void longPathsMoveAndCountAsTaken() {
        copy_safety::targetLimitForTesting = 100000;
        const auto back = qScopeGuard([] { copy_safety::targetLimitForTesting = 0; });
        QTemporaryDir source, target;
        QString deep = target.path();
        while (deep.size() < 300) deep += "/" + QString(40, 'd');
        QVERIFY(QDir().mkpath(deep));
        const QString a = touch(source, "a.txt", "first");
        QVERIFY(!assets::detail::occupiedOnDisk(deep + "/a.txt"));
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished);
        int renames = 0, copies = 0;
        FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64) {
            renames += point == copy_safety::FaultPoint::BeforeRename;
            copies += point == copy_safety::FaultPoint::BeforeOpen;
            return false;
        });
        service.enqueueTransfer({a}, deep, CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(!QFileInfo::exists(a));
        QCOMPARE(contents(deep + "/a.txt"), QByteArray("first"));
        QCOMPARE(renames, 1);
        QCOMPARE(copies, 0); // renamed, not copied and deleted
        QVERIFY(assets::detail::occupiedOnDisk(deep + "/a.txt"));
        touch(source, "a.txt", "second");
        service.enqueueTransfer({a}, deep, CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 2, kWait);
        QCOMPARE(contents(deep + "/a.txt"), QByteArray("first"));
        QCOMPARE(contents(deep + "/a (2).txt"), QByteArray("second"));
    }

    // ---- Round 3, N-7: a folder is a clean success only when all of it went, and nothing stayed
    void aMovedFolderWhoseSourceStaysIsWarned() {
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        touch(source, "Album/p.txt", "ours");
        FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64) {
            // Another program saves a file into the folder after it was listed.
            if (point == copy_safety::FaultPoint::AfterChunk) touch(source, "Album/late.txt", "late");
            return point == copy_safety::FaultPoint::BeforeRename;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(source.filePath("Album/late.txt")), QByteArray("late"));
        QCOMPARE(contents(target.filePath("Album/p.txt")), QByteArray("ours"));
        QStringList warned;
        for (const auto& args : finished) if (args[2].toBool() && !args[3].toString().isEmpty()) warned << QFileInfo(args[0].toString()).fileName() + ": " + args[3].toString();
        QCOMPARE(warned, QStringList{"Album: SourceKept: the original folder could not be removed."});
        QCOMPARE(batch[0][2].toInt(), 0);
    }
    void aFolderWithAFailedFileIsIncomplete_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("cancel");
        QTest::newRow("copy, a file fails") << false << false;
        QTest::newRow("move, a file fails") << true << false;
        QTest::newRow("copy, cancelled") << false << true;
        QTest::newRow("move, cancelled") << true << true;
    }
    void aFolderWithAFailedFileIsIncomplete() {
        QFETCH(bool, move);
        QFETCH(bool, cancel);
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album/Sub"));
        for (const char* file : {"Album/Sub/1.txt", "Album/Sub/2.txt", "Album/Sub/3.txt"}) touch(source, file, "ours");
        CopyMoveService service;
        FaultHookScope hook([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeRename) return true;
            if (cancel && point == FaultPoint::AfterChunk && path.endsWith("2.txt"))
                QMetaObject::invokeMethod(&service, [&] { service.cancel(); }, Qt::BlockingQueuedConnection);
            return !cancel && point == FaultPoint::Read && path.endsWith("2.txt");
        });
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy,
                                CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        const QString incomplete = "Incomplete: not everything in this folder was transferred.";
        QCOMPARE(failuresOf(finished), (QStringList{cancel ? "2.txt: Cancelled: stopped before it finished. Source preserved."
                                                           : "2.txt: Copy verification failed. Source preserved.",
                                                    "Sub: " + incomplete, "Album: " + incomplete}));
        QCOMPARE(contents(source.filePath("Album/Sub/2.txt")), QByteArray("ours"));
        QVERIFY(!QFileInfo::exists(target.filePath("Album/Sub/2.txt")));
        QCOMPARE(QFileInfo::exists(source.filePath("Album/Sub/3.txt")), !move || cancel);
    }

    // ---- Round 3, N-2: a folder is never copied or moved into itself, whatever path names it
    void aFolderIsNeverPutIntoItself_data() {
        QTest::addColumn<QString>("into");
        QTest::addColumn<bool>("move");
        for (const char* into : {"itself", "below", "to be created", "other case", "alias to it", "alias below it", "through an alias", "drive"}) {
            QTest::addRow("copy, %s", into) << QString(into) << false;
            QTest::addRow("move, %s", into) << QString(into) << true;
        }
    }
    void aFolderIsNeverPutIntoItself() {
        QFETCH(QString, into);
        QFETCH(bool, move);
        QTemporaryDir dir;
        const QString album = dir.filePath("Album"), alias = dir.filePath("alias");
        QVERIFY(QDir().mkpath(album + "/Sub"));
        touch(dir, "Album/0.txt", "sorts before the folder");
        touch(dir, "Album/z.txt", "sorts after it");
        touch(dir, "Album/Sub/s.txt", "below");
        const QStringList before = cstest::entriesIn(album);
        QString source = album, destination = album;
        if (into == "below") destination = album + "/Sub";
        if (into == "to be created") destination = album + "/new/newer";
        if (into == "other case") {
            destination = dir.filePath("aLBUM");
            if (!QFileInfo::exists(destination)) QSKIP("This volume tells names apart by case.");
        }
        if (into == "alias to it") { QVERIFY(cstest::makeFolderAlias(album, alias)); destination = alias; }
        if (into == "alias below it") { QVERIFY(cstest::makeFolderAlias(album + "/Sub", alias)); destination = alias; }
        if (into == "through an alias") { QVERIFY(cstest::makeFolderAlias(dir.path(), alias)); source = alias + "/Album"; destination = album + "/Sub"; }
        const auto removeAlias = qScopeGuard([&] { cstest::removeFolderAlias(alias); });
#ifdef Q_OS_WIN
        std::optional<cstest::SubstDrive> drive;
        if (into == "drive") {
            drive.emplace(album + "/Sub");
            if (!drive->isValid()) QSKIP("subst is not available on this machine.");
            destination = drive->root();
        }
#else
        if (into == "drive") QSKIP("subst drive letters exist only on Windows; a bind mount needs root.");
#endif
        const auto mode = move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy;
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        if (into != "to be created") { // a plan refuses a missing destination before anything else
            const QVariantMap summary = planOf(service, {source}, destination, "file", mode);
            QCOMPARE(namesIn(summary["rejected"].toList(), "reason"), QStringList{"insideItself"});
            QVERIFY(!service.confirmTransfer(summary["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth));
        }
        service.enqueueTransfer({source}, destination, mode, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(failuresOf(finished), QStringList{"Album: InsideItself: a folder can't be copied or moved into itself."});
        QCOMPARE(cstest::entriesIn(album), before);
        QCOMPARE(cstest::entriesIn(album + "/Sub"), QStringList{"s.txt"});
    }
    void aFolderBesideTheDestinationIsNotInsideIt() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("Album") && QDir(dir.path()).mkpath("Album 2/Sub"));
        touch(dir, "Album/p.txt", "ours");
        CopyMoveService service;
        for (const QString into : {"Album 2", "Album 2/Sub"}) {
            const QVariantMap summary = planOf(service, {dir.filePath("Album")}, dir.filePath(into), "file");
            QVERIFY2(summary["rejected"].toList().isEmpty(), qPrintable(into));
            QCOMPARE(summary["targets"].toList().size(), 1);
        }
        const QVariantMap up = planOf(service, {dir.filePath("Album 2/Sub")}, dir.path(), "file", CopyMoveService::TransferMode::Move);
        QVERIFY(up["rejected"].toList().isEmpty()); // out of a folder isn't into it
    }
    void aFolderCopiedIntoItselfPastTheCheckStillEnds_data() {
        QTest::addColumn<bool>("move");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }
    void aFolderCopiedIntoItselfPastTheCheckStillEnds() {
        QFETCH(bool, move);
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("A/Sub"));
        const QString a = dir.filePath("A"), made = a + "/Sub/A";
        touch(dir, "A/0.txt", "first");
        touch(dir, "A/z.txt", "last");
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::SelfCheck; });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, a + "/Sub", move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(cstest::entriesIn(made), (QStringList{"0.txt", "Sub", "z.txt"})); // one level, once
        QVERIFY(QDir(made + "/Sub").isEmpty());
        QCOMPARE(contents(made + "/0.txt"), QByteArray("first"));
        QCOMPARE(contents(made + "/z.txt"), QByteArray("last"));
        QCOMPARE(QFileInfo::exists(a + "/0.txt"), !move);
        QCOMPARE(failuresOf(finished).size(), 3); // the folder being made, and the two around it that are therefore incomplete
        QVERIFY(failuresOf(finished)[0].startsWith("A: InsideItself"));
    }
    // A link in the source that leads back to a folder around it. No link in a folder is entered, so it can't go round.
    void aLinkBackUpTheSourceIsNotFollowed_data() {
        QTest::addColumn<bool>("move");
        QTest::newRow("copy") << false;
        QTest::newRow("move, file by file") << true;
    }
    void aLinkBackUpTheSourceIsNotFollowed() {
        QFETCH(bool, move);
        QTemporaryDir source, target;
        const QString album = source.filePath("Album"), loop = album + "/loop";
        QVERIFY(QDir().mkpath(album));
        touch(source, "Album/a.txt", "before");
        touch(source, "Album/z.txt", "after");
        QVERIFY(cstest::makeFolderAlias(album, loop));
        const auto removeLoop = qScopeGuard([&] { cstest::removeFolderAlias(loop); });
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::BeforeRename; });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({album}, target.path(), move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(cstest::entriesIn(target.filePath("Album")), (QStringList{"a.txt", "z.txt"})); // each file once, where it belongs
        QCOMPARE(contents(target.filePath("Album/z.txt")), QByteArray("after"));
        QCOMPARE(failuresOf(finished), QStringList{move ? "loop: LinkKept: a link to a folder is not moved file by file." : "loop: LinkKept: a link inside a copied folder is not followed."});
        QCOMPARE(service.totalItems(), 4);
        QVERIFY(QFileInfo::exists(album));
    }
    void aDeepTreeIsCopiedAndABottomlessOneIsReported_data() {
        QTest::addColumn<int>("levels");
        QTest::addColumn<bool>("copied");
        QTest::newRow("deepest allowed") << 100 << true;
        QTest::newRow("one too many") << 101 << false;
    }
    void aDeepTreeIsCopiedAndABottomlessOneIsReported() {
        QFETCH(int, levels);
        QFETCH(bool, copied);
        // This is about the depth alone. On Windows the path of such a tree may also be too long, depending on where the temporary folder is.
        copy_safety::targetLimitForTesting = 100000;
        const auto back = qScopeGuard([] { copy_safety::targetLimitForTesting = 0; });
        QTemporaryDir source, target;
        QString inner;
        for (int i = 0; i < levels; ++i) inner += "/d";
        QVERIFY(QDir().mkpath(source.path() + inner));
        touch(source, inner.mid(1) + "/p.txt", "ours");
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("d")}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        const QStringList failures = failuresOf(finished);
        QVERIFY2(copied ? failures.isEmpty() : failures.value(0).startsWith("d: TooDeep"), qPrintable(failures.join('\n')));
        QCOMPARE(QFileInfo::exists(target.path() + inner + "/p.txt"), copied);
        QCOMPARE(contents(source.path() + inner + "/p.txt"), QByteArray("ours"));
    }

    // ---- Round 3, N-5: a link whose target is gone is reported, alone or inside a folder
    void aDanglingLinkIsReported() {
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        const QString name = "gone", goal = source.filePath("goal");
        QVERIFY(QDir().mkpath(goal));
        QVERIFY(cstest::makeFolderAlias(goal, source.filePath(name)) && cstest::makeFolderAlias(goal, source.filePath("Album/" + name)));
        const auto removeLinks = qScopeGuard([&] { cstest::removeFolderAlias(source.filePath(name)); cstest::removeFolderAlias(source.filePath("Album/" + name)); });
        QVERIFY(QDir().rmdir(goal));
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath(name), source.filePath("Album")}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        const QString broken = name + ": BrokenLink: what this link points to no longer exists.";
#ifdef Q_OS_WIN // a junction says that it names a folder, also when that is gone
        QCOMPARE(failuresOf(finished), (QStringList{broken, name + ": LinkKept: a link inside a copied folder is not followed."}));
#else
        QCOMPARE(failuresOf(finished), (QStringList{broken, broken, "Album: Incomplete: not everything in this folder was transferred."}));
#endif
        QCOMPARE(cstest::entriesIn(target.path()), QStringList{"Album"}); // no empty folder in the link's place
        QVERIFY(QDir(target.filePath("Album")).isEmpty());
    }
    // ---- Round 3, from the lead: a move's copy is on the disk before its source goes, and a copy keeps its modified time
    void aMoveIsOnTheDiskBeforeItsSourceGoes_data() {
        QTest::addColumn<bool>("move");
        QTest::newRow("move") << true;
        QTest::newRow("copy") << false;
    }
    void aMoveIsOnTheDiskBeforeItsSourceGoes() { // and a copy before it counts as done
        QFETCH(bool, move);
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        touch(source, "Album/a.txt", "ours");
        QStringList steps;
        FaultHookScope hook([&](FaultPoint point, const QString& path, qint64) {
            const QFileInfo at(path), to(target.path());
            const QString leaf = at.absoluteFilePath() == to.absoluteFilePath() ? "target" : at.absoluteFilePath() == to.absolutePath() ? "above" : at.fileName();
            if (point == FaultPoint::Sync) steps << "sync " + leaf;
            if (point == FaultPoint::SyncName) steps << "name " + leaf; // Windows, where a folder can't be synced
            if (point == FaultPoint::SyncFolder) steps << "folder " + leaf;
            if (point == FaultPoint::RemoveSource) steps << "remove " + leaf;
            return point == FaultPoint::BeforeRename; // as on a filesystem with no no-replace rename, or another volume
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy,
                                CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QStringList expected{"folder target", "sync a.txt", "folder Album"};
#ifdef Q_OS_WIN
        expected.insert(2, "name a.txt");
#endif
        if (move) { // only a move needs the name of the folder that all of it goes into
            expected.insert(1, "folder above");
            expected << "remove a.txt";
        }
        QCOMPARE(steps, expected);
        QCOMPARE(contents(target.filePath("Album/a.txt")), QByteArray("ours"));
        QCOMPARE(QFileInfo::exists(source.filePath("Album")), !move);
    }
    void aMoveThatCannotBeSyncedKeepsItsSource() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.txt", "ours");
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
            return point == copy_safety::FaultPoint::BeforeRename || point == copy_safety::FaultPoint::Sync;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(a), QByteArray("ours"));
        QVERIFY(QDir(target.path()).isEmpty());
        QCOMPARE(failuresOf(finished), QStringList{"a.txt: Could not save the copy to disk. Source preserved."});
    }
    void aMoveWhoseSizeOnlyLooksRightKeepsItsSource() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.bin", QByteArray(128 * 1024, 'x'));
        bool filled = false;
        // The source shrinks while it is read, and something else fills the copy up to the size expected.
        FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64 bytes) {
            if (point == copy_safety::FaultPoint::AfterChunk && bytes == 64 * 1024) {
                QFile::resize(a, bytes);
                filled = fillUp(partialIn(target), 128 * 1024);
            }
            return point == copy_safety::FaultPoint::BeforeRename;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(QFileInfo::exists(a));
        QVERIFY(filled);
        QCOMPARE(failuresOf(finished), QStringList{"a.bin: Copy verification failed. Source preserved."});
        QCOMPARE(QDir(target.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot), QStringList());
    }
    void aCopyKeepsTheModifiedTime_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("overwrite");
        QTest::newRow("copy") << false << false;
        QTest::newRow("move by copy") << true << false;
        QTest::newRow("copy over a file") << false << true;
    }
    void aCopyKeepsTheModifiedTime() {
        QFETCH(bool, move);
        QFETCH(bool, overwrite);
        QTemporaryDir source, target;
        const QString a = touch(source, "a.jpg", QByteArray(100 * 1024, 'x'));
        const QDateTime taken(QDate(2019, 5, 4), QTime(3, 2, 2), QTimeZone::UTC);
        {
            QFile file(a);
            QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(taken, QFileDevice::FileModificationTime));
        }
        if (overwrite) touch(target, "a.jpg", "older");
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::BeforeRename; });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished);
        service.enqueueTransfer({a}, target.path(), move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy,
                                overwrite ? CopyMoveService::CollisionPolicy::Overwrite : CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(QFileInfo(target.filePath("a.jpg")).size(), 100 * 1024);
        QCOMPARE(QFileInfo(target.filePath("a.jpg")).lastModified().toUTC(), taken);
    }
    void aPipeInAFolderIsReportedNotWaitedOn() {
#ifdef Q_OS_WIN
        QSKIP("Windows folders hold no pipes.");
#else
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        QVERIFY(::mkfifo(QFile::encodeName(source.filePath("Album/pipe")).constData(), 0600) == 0);
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(failuresOf(finished).contains("pipe: Cannot open source file."));
#endif
    }

    // ---- Round 4, B-1: a move never deletes a source that changed after it was read
    void aSourceEditedDuringAMoveIsKept_data() {
        using copy_safety::FaultPoint;
        QTest::addColumn<int>("when");
        QTest::addColumn<bool>("append");
        QTest::addColumn<bool>("overwrite");
        QTest::newRow("during the copy, same size") << int(FaultPoint::AfterChunk) << false << false;
        QTest::newRow("during the sync, longer") << int(FaultPoint::Sync) << true << false;
        QTest::newRow("after the sync, same size") << int(FaultPoint::SyncFolder) << false << false;
        QTest::newRow("just before the delete, same size") << int(FaultPoint::RemoveSource) << false << false;
        QTest::newRow("over a file, during the copy") << int(FaultPoint::AfterChunk) << false << true;
        QTest::newRow("over a file, just before the delete") << int(FaultPoint::RemoveSource) << false << true;
    }
    void aSourceEditedDuringAMoveIsKept() {
        using copy_safety::FaultPoint;
        QFETCH(int, when);
        QFETCH(bool, append);
        QFETCH(bool, overwrite);
        QTemporaryDir source, target;
        const QString a = touch(source, "a.xmp", "rating=1");
        age(a);
        if (overwrite) touch(target, "a.xmp", "older");
        int replaces = 0;
        FaultHookScope hook([&](FaultPoint point, const QString&, qint64) {
            if (int(point) == when) {
                QFile file(a);
                if (file.open(append ? QIODevice::Append : QIODevice::ReadWrite)) file.write(append ? "+more" : "rating=5");
            }
            return point == FaultPoint::BeforeRename || (point == FaultPoint::Replace && ++replaces == 1); // file by file
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move,
                                overwrite ? CopyMoveService::CollisionPolicy::Overwrite : CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(a), append ? QByteArray("rating=1+more") : QByteArray("rating=5"));
        const bool olderStays = overwrite && when != int(FaultPoint::AfterChunk); // the replaced target can't be put back
        QCOMPARE(failuresOf(finished), QStringList{olderStays ? kChangedCopyLeft : QString("a.xmp: Changed: it changed while it was being moved, so it was left in place.")});
        QCOMPARE(finished.count(), 1);
        if (!overwrite) QVERIFY(QDir(target.path()).isEmpty()); // no outdated copy
        else QCOMPARE(contents(target.filePath("a.xmp")), when == int(FaultPoint::AfterChunk) ? QByteArray("older") : QByteArray("rating=1"));
    }
    void anEditThatPutsTheTimeBackIsKept_data() {
        using copy_safety::FaultPoint;
        QTest::addColumn<int>("when");
        for (const auto& [name, point] : {std::pair{"while it is read", FaultPoint::AfterChunk}, {"sync", FaultPoint::Sync}, {"after the sync", FaultPoint::SyncFolder}, {"delete", FaultPoint::RemoveSource}})
            QTest::newRow(name) << int(point);
    }
    void anEditThatPutsTheTimeBackIsKept() { // round 5: same file, same size, old modified time; only the change time tells
        QFETCH(int, when);
        QTemporaryDir source, target;
        const QString a = touch(source, "a.xmp", "rating=1");
        age(a);
        const qint64 before = changeTime(a);
        const Ran ran = runWith({a}, target.path(), CopyMoveService::TransferMode::Move, [&](copy_safety::FaultPoint point, const QString&, qint64) {
            if (int(point) != when) return false;
            QElapsedTimer timer;
            timer.start();
            do { // the system's clock moves in steps, so an edit this quick can fall in the same one
                QFile file(a);
                if (file.open(QIODevice::ReadWrite)) file.write("rating=5");
                file.close();
                age(a);
            } while (changeTime(a) == before && timer.elapsed() < kWait);
            return false;
        });
        QCOMPARE(contents(a), QByteArray("rating=5"));
        QCOMPARE(ran.failures, QStringList{"a.xmp: Changed: it changed while it was being moved, so it was left in place."});
        QVERIFY(QDir(target.path()).isEmpty());
    }
    void aSourceReplacedDuringAMoveIsKept() { // as programs save: a new file takes the name, here with the same size and time
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        const QString a = touch(source, "a.xmp", "rating=1"), fresh = touch(source, "fresh.tmp", "rating=5");
        age(a);
        age(fresh);
        FaultHookScope hook([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::SyncFolder && QFile::exists(fresh)) { QFile::remove(a); QFile::rename(fresh, a); } // once
            return point == FaultPoint::BeforeRename;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(a), QByteArray("rating=5"));
        QCOMPARE(failuresOf(finished), QStringList{"a.xmp: " + kDiffers}); // what was copied is nowhere else any more
        QCOMPARE(cstest::entriesIn(target.path()), QStringList{"a.xmp"});
        QCOMPARE(contents(target.filePath("a.xmp")), QByteArray("rating=1"));
    }
    void aSourceGoneBeforeTheDeleteLeavesItsCopy() { // the copy may be the only one left
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        const QString a = touch(source, "a.txt", "ours");
        FaultHookScope hook([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::RemoveSource) QFile::remove(a);
            return point == FaultPoint::BeforeRename;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(target.filePath("a.txt")), QByteArray("ours"));
        QVERIFY(failuresOf(finished).isEmpty());
        QCOMPARE(warningsOf(finished), QStringList{}); // its folder still opens, so it is proven gone
    }
    void aSourceOpenForWritingIsKept() {
#ifndef Q_OS_WIN
        QSKIP("Only Windows can refuse a delete while another program writes.");
#else
        QTemporaryDir source, target;
        const QString a = touch(source, "a.txt", "ours");
        const HANDLE writer = CreateFileW(QDir::toNativeSeparators(a).toStdWString().c_str(), GENERIC_WRITE,
                                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(writer != INVALID_HANDLE_VALUE);
        const auto close = qScopeGuard([&] { CloseHandle(writer); });
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::BeforeRename; });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(a), QByteArray("ours"));
        QCOMPARE(warningsOf(finished), QStringList{"a.txt: SourceKept: copied successfully, but could not delete original source."});
#endif
    }
    void aSourceBeingReadIsStillRemovedAtOnce() { // an indexer or a virus scanner has it open; its folder must still go
#ifndef Q_OS_WIN
        QSKIP("Elsewhere an open file never keeps its name.");
#else
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        const QString a = touch(source, "Album/a.txt", "ours");
        const HANDLE reader = CreateFileW(QDir::toNativeSeparators(a).toStdWString().c_str(), GENERIC_READ,
                                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(reader != INVALID_HANDLE_VALUE);
        const auto close = qScopeGuard([&] { CloseHandle(reader); });
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::BeforeRename; });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(warningsOf(finished), QStringList{});
        QCOMPARE(failuresOf(finished), QStringList{});
        QVERIFY(!assets::detail::occupiedOnDisk(source.filePath("Album")));
        QCOMPARE(contents(target.filePath("Album/a.txt")), QByteArray("ours"));
#endif
    }
    void aSourceOfUnknownIdentityIsKept() { // review round 3, M1
        QTemporaryDir source, target;
        const QString a = touch(source, "a.txt", "ours");
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
            return point == copy_safety::FaultPoint::BeforeRename || point == copy_safety::FaultPoint::Identify;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(a), QByteArray("ours"));
        QCOMPARE(contents(target.filePath("a.txt")), QByteArray("ours"));
        QCOMPARE(warningsOf(finished).size(), 1);
        QVERIFY(warningsOf(finished)[0].contains("could not be confirmed as a separate file"));
    }

    // ---- Round 5: a source or target is unchanged, changed, proven gone or unknown, and unknown removes nothing
    void presenceIsOnlyGoneWhenProven() {
        using copy_safety::Presence;
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("In/Deeper"));
        const QString file = touch(dir, "In/a.txt", "ours");
        QCOMPARE(copy_safety::presenceOf(file), Presence::Present);
        QCOMPARE(copy_safety::presenceOf(dir.filePath("In")), Presence::Present);
        QCOMPARE(copy_safety::presenceOf(QDir::rootPath()), Presence::Present);
        QCOMPARE(copy_safety::presenceOf(dir.filePath("In/b.txt")), Presence::Gone);
        QCOMPARE(copy_safety::presenceOf(dir.filePath("Away/a.txt")), Presence::Unknown);
        QVERIFY(cstest::makeFolderAlias(dir.filePath("In/Deeper"), dir.filePath("link")));
        QVERIFY(QDir().rmdir(dir.filePath("In/Deeper")));
        QCOMPARE(copy_safety::presenceOf(dir.filePath("link")), Presence::Present); // the link, not what it points to
        QVERIFY(cstest::removeFolderAlias(dir.filePath("link")));
#ifdef Q_OS_WIN
        cstest::SubstDrive drive(dir.path());
        QVERIFY(drive.isValid());
        const QString root = drive.root();
        QCOMPARE(copy_safety::presenceOf(root + "b.txt"), Presence::Gone);
        drive.remove();
        QCOMPARE(copy_safety::presenceOf(root + "b.txt"), Presence::Unknown);
        QCOMPARE(copy_safety::presenceOf(root), Presence::Unknown);
#endif
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::ReadState; });
        QCOMPARE(copy_safety::presenceOf(file), Presence::Unknown);
    }
    void aSourceThatCannotBeCheckedIsKept_data() {
        using copy_safety::FaultPoint;
        QTest::addColumn<QString>("how");
        QTest::addColumn<int>("when");
        QTest::addColumn<bool>("folder");
        const std::pair<const char*, FaultPoint> points[] = {{"sync", FaultPoint::Sync}, {"after the sync", FaultPoint::SyncFolder}, {"delete", FaultPoint::RemoveSource}};
        for (const bool folder : {false, true}) for (const auto& [name, point] : points) {
            QTest::addRow("unreadable, %s, %s", name, folder ? "folder" : "file") << "unreadable" << int(point) << folder;
#ifdef Q_OS_WIN
            QTest::addRow("drive removed, %s, %s", name, folder ? "folder" : "file") << "drive" << int(point) << folder;
            if (point == FaultPoint::Sync) continue; // it is still open, so nothing can rename or delete it
            if (!folder) QTest::addRow("still being deleted, %s", name) << "deleting" << int(point) << folder;
#endif
            QTest::addRow("its folder renamed, %s, %s", name, folder ? "folder" : "file") << "renamed" << int(point) << folder;
            QTest::addRow("another folder in its place, %s, %s", name, folder ? "folder" : "file") << "swapped" << int(point) << folder;
            if (!folder) QTest::addRow("another file in another folder, %s", name) << "swapped with a file" << int(point) << folder;
        }
    }
    void aSourceThatCannotBeCheckedIsKept() {
        using copy_safety::FaultPoint;
        QFETCH(QString, how);
        QFETCH(int, when);
        QFETCH(bool, folder);
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Card/Album"));
        const QString real = touch(source, "Card/Album/a.txt", "ours");
        QString base = source.filePath("Card");
#ifdef Q_OS_WIN
        std::optional<cstest::SubstDrive> drive;
        if (how == "drive") {
            drive.emplace(base);
            QVERIFY(drive->isValid());
            base = drive->root().chopped(1);
        }
        HANDLE reader = INVALID_HANDLE_VALUE;
        const auto close = qScopeGuard([&] { if (reader != INVALID_HANDLE_VALUE) CloseHandle(reader); });
#endif
        const QString album = base + "/Album", a = album + "/a.txt";
        bool done = false;
        const Ran ran = runWith({folder ? album : a}, target.path(), CopyMoveService::TransferMode::Move, [&](FaultPoint point, const QString& path, qint64) {
            if (how == "unreadable" && done && point == FaultPoint::ReadState && path.startsWith(album)) return true;
            // The first folder sync of a pasted folder comes before its files.
            if (int(point) != when || done || (point == FaultPoint::SyncFolder && folder && !path.endsWith("Album"))) return false;
            done = true;
            if (how == "renamed" || how.startsWith("swapped")) {
                const QString from = folder ? base : album;
                if (!QDir().rename(from, source.filePath("Away"))) qWarning("rename failed");
                if (how != "renamed") QDir().mkpath(album);
                if (how == "swapped with a file") { QFile other(a); if (other.open(QIODevice::WriteOnly)) other.write("theirs"); }
            }
#ifdef Q_OS_WIN
            if (how == "drive") drive->remove();
            if (how == "deleting") { // the older delete, which leaves the name until the last reader closes
                const std::wstring name = QDir::toNativeSeparators(a).toStdWString();
                reader = CreateFileW(name.c_str(), GENERIC_READ, 7, nullptr, OPEN_EXISTING, 0, nullptr);
                const HANDLE handle = CreateFileW(name.c_str(), DELETE, 7, nullptr, OPEN_EXISTING, 0, nullptr);
                FILE_DISPOSITION_INFO gone{TRUE};
                if (!SetFileInformationByHandle(handle, FileDispositionInfo, &gone, sizeof(gone))) qWarning("delete failed");
                CloseHandle(handle);
            }
#endif
            return false;
        });
        QVERIFY(done);
        QCOMPARE(ran.failures, QStringList{});
        QStringList expected{"a.txt: " + kSourceUnknown};
        if (folder) expected << "Album: SourceUnknown: the original folder could not be checked.";
        QCOMPARE(ran.warnings, expected);
        QCOMPARE(contents(target.filePath(folder ? "Album/a.txt" : "a.txt")), QByteArray("ours")); // the only copy, for all we know
        if (how == "renamed" || how.startsWith("swapped")) QCOMPARE(contents(source.filePath(folder ? "Away/Album/a.txt" : "Away/a.txt")), QByteArray("ours"));
        else if (how != "deleting") QCOMPARE(contents(real), QByteArray("ours"));
        if (how == "swapped with a file") QCOMPARE(contents(a), QByteArray("theirs"));
    }
    void aFolderThatCannotBeCheckedIsLeft() { // its files are safe and gone from it; the folder itself can't be read any more
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        const QString a = touch(source, "Album/a.txt", "ours"), album = source.filePath("Album");
        const Ran ran = runWith({album}, target.path(), CopyMoveService::TransferMode::Move, [&](FaultPoint point, const QString& path, qint64) {
            return point == FaultPoint::ReadState && path == album && !QFile::exists(a);
        });
        QCOMPARE(ran.failures, QStringList{});
        QCOMPARE(ran.warnings, QStringList{"Album: SourceUnknown: the original folder could not be checked."});
        QVERIFY(QFileInfo(album).isDir()); // nothing removed
        QCOMPARE(contents(target.filePath("Album/a.txt")), QByteArray("ours"));
    }
    void anotherFolderInItsPlaceIsNotRemoved() {
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        touch(source, "Album/a.txt", "ours");
        const QString album = source.filePath("Album");
        bool done = false;
        const Ran ran = runWith({album}, target.path(), CopyMoveService::TransferMode::Move, [&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::ReadState && path == album && !done && QDir(album).isEmpty()) {
                done = true;
                QDir().rename(album, source.filePath("Away"));
                QDir().mkpath(album);
            }
            return false;
        });
        QVERIFY(done);
        QCOMPARE(ran.warnings, QStringList{"Album: SourceUnknown: the original folder could not be checked."});
        QVERIFY(QFileInfo(album).isDir());
    }
    // The source goes only while the copy was just seen, whole.
    void aCopyThatCannotBeConfirmedKeepsTheSource_data() {
        using copy_safety::FaultPoint;
        QTest::addColumn<QString>("how");
        QTest::addColumn<int>("when");
        QTest::addColumn<bool>("move");
        QTest::newRow("unreadable when it is verified, move") << "unreadable" << int(FaultPoint::Sync) << true;
        QTest::newRow("unreadable before the delete") << "unreadable" << int(FaultPoint::RemoveSource) << true;
        QTest::newRow("gone before the delete") << "gone" << int(FaultPoint::RemoveSource) << true;
        QTest::newRow("edited before the delete") << "edited" << int(FaultPoint::RemoveSource) << true;
        QTest::newRow("unreadable when it is verified, copy") << "unreadable" << int(FaultPoint::AfterChunk) << false;
    }
    void aCopyThatCannotBeConfirmedKeepsTheSource() {
        using copy_safety::FaultPoint;
        QFETCH(QString, how);
        QFETCH(int, when);
        QFETCH(bool, move);
        for (const auto policy : {CopyMoveService::CollisionPolicy::RenameBoth, CopyMoveService::CollisionPolicy::Overwrite}) {
            if (policy == CopyMoveService::CollisionPolicy::Overwrite && when != int(FaultPoint::RemoveSource)) continue; // its temporary: see below
            QTemporaryDir source, target;
            const QString a = touch(source, "a.txt", "ours"), copy = target.filePath("a.txt");
            bool done = false;
            int replaces = 0;
            const Ran ran = runWith({a}, target.path(), move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy, [&](FaultPoint point, const QString& path, qint64) {
                if (int(point) == when && !done) {
                    done = true;
                    if (how == "gone") QFile::remove(copy);
                    if (how == "edited") touch(target, "a.txt", "theirs");
                }
                if (point == FaultPoint::Replace && ++replaces == 1) return true; // file by file, not the same-volume rename
                return done && how == "unreadable" && point == FaultPoint::ReadState && path == copy;
            }, policy);
            QVERIFY(done);
            QCOMPARE(ran.failures, QStringList{"a.txt: " + kUnconfirmed});
            QCOMPARE(ran.succeeded, 0);
            QCOMPARE(contents(a), QByteArray("ours"));
            if (how != "gone") QCOMPARE(contents(copy), how == "edited" ? QByteArray("theirs") : QByteArray("ours"));
        }
    }
    void aFailedCopyIsTakenBackOnlyWhileTheSourceIsThere_data() {
        QTest::addColumn<bool>("complete"); // every byte arrived, and only the sync failed
        QTest::addColumn<QString>("source");
        for (const bool complete : {false, true}) for (const char* state : {"there", "unreadable", "gone"})
            QTest::addRow("%s, source %s", complete ? "complete" : "partial", state) << complete << state;
    }
    void aFailedCopyIsTakenBackOnlyWhileTheSourceIsThere() {
        using copy_safety::FaultPoint;
        QFETCH(bool, complete);
        QFETCH(QString, source);
        QTemporaryDir from, target;
        const QString a = touch(from, "a.txt", QByteArray(100000, 'x'));
        bool failed = false;
        const Ran ran = runWith({a}, target.path(), CopyMoveService::TransferMode::Move, [&](FaultPoint point, const QString& path, qint64 bytes) {
            if (point == (complete ? FaultPoint::Sync : FaultPoint::Read) && bytes > 0) { failed = true; return true; }
            if (point == FaultPoint::ReadState && failed && path == a) {
                if (source == "gone") QFile::remove(a);
                return source == "unreadable";
            }
            return false;
        });
        const QString copy = target.filePath("a.txt");
        if (source == "there") {
            QCOMPARE(ran.failures, QStringList{complete ? "a.txt: Could not save the copy to disk. Source preserved." : "a.txt: Copy verification failed. Source preserved."});
            QVERIFY(!QFile::exists(copy));
        } else if (complete) {
            QCOMPARE(ran.failures, QStringList{"a.txt: " + kUnconfirmed});
            QCOMPARE(contents(copy).size(), 100000);
        } else {
            QCOMPARE(ran.failures, QStringList{source == "gone" ? "a.txt: InterruptedSourceGone: the source was not found. The unfinished copy was removed."
                                                                : "a.txt: Interrupted: the source could not be checked. The unfinished copy was removed."});
            QVERIFY(!QFile::exists(copy));
        }
        QCOMPARE(QFile::exists(a), source != "gone");
    }
    // The review of round 5, B-2: neither the partial copy nor its original can be accounted for, so neither is claimed.
    void aPartialCopyThatStaysNeverVouchesForItsSource_data() {
        QTest::addColumn<bool>("gone");
        QTest::newRow("source gone") << true;
        QTest::newRow("source unreadable") << false;
    }
    void aPartialCopyThatStaysNeverVouchesForItsSource() {
        using copy_safety::FaultPoint;
        QFETCH(bool, gone);
        for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
            QTemporaryDir source, target;
            const QString a = touch(source, "a.jpg", QByteArray(100000, 'x')), copy = target.filePath("a.jpg");
            bool failed = false;
            const Ran ran = runWith({a}, target.path(), mode, [&](FaultPoint point, const QString& path, qint64 bytes) {
                if (point == FaultPoint::Read && bytes > 0) return failed = true;
                if (point == FaultPoint::RemovePartial) return true;
                if (!failed || point != FaultPoint::ReadState || path != a) return false;
                if (gone) QFile::remove(a);
                return !gone;
            });
            QCOMPARE(ran.failures, QStringList{QString(gone ? "a.jpg: PartialLeftSourceGone: an unfinished copy could not be removed, and the source was not found."
                                                            : "a.jpg: PartialLeft: an unfinished copy could not be removed, and the source could not be checked.") + whereIs(partialIn(target))});
            QVERIFY(!QFile::exists(copy)); // never under the photo's name
            QCOMPARE(contents(partialIn(target)).size(), 65536);
            QCOMPARE(QFile::exists(a), !gone);
        }
    }
    void aSourceLostWhileItIsOpenedIsUnreadable() { // read once, and then neither it nor its state can be read
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        const QString album = source.filePath("Album");
        bool lost = false;
        int lists = 0; // the first listing only counts the files
        QCOMPARE(runWith({album}, target.path(), CopyMoveService::TransferMode::Move, [&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::ListFolder && ++lists > 1) return lost = true;
            return lost && point == FaultPoint::ReadState && path == album; }).failures, QStringList{"Album: " + kUnreadable});
    }
    void aCopyThatStaysBehindIsSaid_data() {
        QTest::addColumn<bool>("changed"); // the source was edited, so the copy is outdated; otherwise the sync failed
        QTest::addColumn<bool>("heldOpen");
        QTest::newRow("outdated, unreadable") << true << false;
        QTest::newRow("not saved, unreadable") << false << false;
#ifdef Q_OS_WIN
        QTest::newRow("outdated, open in another program") << true << true;
        QTest::newRow("not saved, nobody can hold it") << false << true;
#endif
    }
    void aCopyThatStaysBehindIsSaid() {
        using copy_safety::FaultPoint;
        QFETCH(bool, changed);
        QFETCH(bool, heldOpen);
        QTemporaryDir source, target;
        const QString a = touch(source, "a.xmp", "rating=1"), copy = target.filePath("a.xmp");
        age(a);
        bool armed = false;
        int reads = 0;
#ifdef Q_OS_WIN
        HANDLE reader = INVALID_HANDLE_VALUE;
        const auto close = qScopeGuard([&] { if (reader != INVALID_HANDLE_VALUE) CloseHandle(reader); });
#endif
        const Ran ran = runWith({a}, target.path(), CopyMoveService::TransferMode::Move, [&](FaultPoint point, const QString& path, qint64) {
            if (point == (changed ? FaultPoint::RemoveSource : FaultPoint::Sync)) {
                armed = true;
                if (changed) touch(source, "a.xmp", "rating=5");
#ifdef Q_OS_WIN
                if (heldOpen) reader = CreateFileW(QDir::toNativeSeparators(changed ? copy : partialIn(target)).toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
#endif
                return !changed;
            }
            if (point == FaultPoint::RemovePartial) return !heldOpen;
            return armed && !heldOpen && point == FaultPoint::ReadState && path == copy && ++reads > 1; // after the check before the delete
        });
        QVERIFY(armed);
        QCOMPARE(ran.failures, QStringList{changed ? "a.xmp: " + kDiffers : heldOpen ? QString("a.xmp: Could not save the copy to disk. Source preserved.")
                                                    : "a.xmp: CopyNotSaved: the drive reported an error when the copy was saved, and it could not be removed. Source not removed." + whereIs(partialIn(target))});
        QCOMPARE(contents(a), changed ? QByteArray("rating=5") : QByteArray("rating=1"));
        QCOMPARE(QFile::exists(copy), changed); // one that isn't saved never has the final name
        if (heldOpen && !changed) QVERIFY(partialIn(target).isEmpty());
        else QCOMPARE(contents(changed ? copy : partialIn(target)), QByteArray("rating=1"));
    }
    void anOverwriteWithAnUnknownSourceKeepsTheNewCopy_data() {
        QTest::addColumn<bool>("replaceFails");
        QTest::newRow("replaced") << false;
        QTest::newRow("the replace fails") << true;
    }
    void anOverwriteWithAnUnknownSourceKeepsTheNewCopy() {
        using copy_safety::FaultPoint;
        QFETCH(bool, replaceFails);
        QTemporaryDir source, target;
        const QString a = touch(source, "a.txt", "ours");
        touch(target, "a.txt", "older");
        bool armed = false;
        FaultHookScope hook([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Sync) armed = true;
            if (point == FaultPoint::Replace) return !armed || replaceFails; // the first try is the same-volume rename
            return armed && point == FaultPoint::ReadState && path == a;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::Overwrite);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(contents(a), QByteArray("ours"));
        if (replaceFails) {
            QCOMPARE(failuresOf(finished).size(), 1);
            QVERIFY2(failuresOf(finished)[0].contains("The copy is kept as " + QDir::toNativeSeparators(target.filePath("a (2).txt"))), qPrintable(failuresOf(finished)[0]));
            QCOMPARE(contents(target.filePath("a.txt")), QByteArray("older"));
            QCOMPARE(contents(target.filePath("a (2).txt")), QByteArray("ours"));
            QCOMPARE(cstest::entriesIn(target.path()).size(), 2); // no temporary, which a later sweep would delete
        } else {
            QCOMPARE(warningsOf(finished), QStringList{"a.txt: " + kSourceUnknown});
            QCOMPARE(contents(target.filePath("a.txt")), QByteArray("ours"));
        }
    }
    void anOverwriteThatCannotCheckItsCopyChangesNothing() {
        using copy_safety::FaultPoint;
        for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
            QTemporaryDir source, target;
            const QString a = touch(source, "a.txt", "ours");
            touch(target, "a.txt", "older");
            int replaces = 0;
            const Ran ran = runWith({a}, target.path(), mode, [&](FaultPoint point, const QString& path, qint64) {
                if (point == FaultPoint::Replace) return mode == CopyMoveService::TransferMode::Move && ++replaces == 1;
                return point == FaultPoint::ReadState && copy_safety::isTemporaryName(QFileInfo(path).fileName());
            }, CopyMoveService::CollisionPolicy::Overwrite);
            QCOMPARE(ran.failures.size(), 1);
            QCOMPARE(contents(a), QByteArray("ours"));
            QCOMPARE(contents(target.filePath("a.txt")), QByteArray("older"));
            QCOMPARE(cstest::entriesIn(target.path()), QStringList{"a.txt"});
        }
    }
    void anUnreadableShortcutTakesNothingFromItsTarget() { // Qt then answers for the folder it points to
#ifndef Q_OS_WIN
        QSKIP("Shortcuts are a Windows file.");
#else
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Elsewhere"));
        const QString theirs = touch(source, "Elsewhere/theirs.txt", "theirs"), link = source.filePath("Elsewhere.lnk");
        QVERIFY(QFile::link(source.filePath("Elsewhere"), link));
        const Ran ran = runWith({link}, target.path(), CopyMoveService::TransferMode::Move, [&](copy_safety::FaultPoint point, const QString& path, qint64) {
            return point == copy_safety::FaultPoint::ReadState && path == link; });
        QCOMPARE(ran.failures, QStringList{"Elsewhere.lnk: " + kUnreadable});
        QCOMPARE(contents(theirs), QByteArray("theirs"));
        QVERIFY(QFile::exists(source.filePath("Elsewhere")) && cstest::entriesIn(source.path()).contains("Elsewhere.lnk"));
        QVERIFY(QDir(target.path()).isEmpty());
#endif
    }
    void aReplaceThatCannotCheckItsFilesRemovesNothing() {
        using copy_safety::FaultPoint;
        QTemporaryDir dir;
        const QString fresh = touch(dir, "fresh.txt", "ours"), old = touch(dir, "old.txt", "older");
        QString error;
        bool displaced = false;
#ifdef Q_OS_WIN
        const auto isBackup = [](const QString& path) { return QFileInfo(path).fileName().startsWith(".~gb"); };
        {
            FaultHookScope hook([&](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::ReadState && isBackup(path); });
            QVERIFY(!copy_safety::replaceFileAtomically(fresh, old, &error, &displaced)); // the backup's name may be taken
            QVERIFY(!displaced);
            QCOMPARE(contents(old), QByteArray("older"));
        }
        bool set = false;
        FaultHookScope hook([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::ReplacePartial) return set = true;
            return set && point == FaultPoint::ReadState && isBackup(path);
        });
        QVERIFY(!copy_safety::replaceFileAtomically(fresh, old, &error, &displaced));
        QVERIFY(displaced); // so the caller never says "Original kept"
        QVERIFY2(error.contains("may be kept as"), qPrintable(error));
        QByteArray kept;
        for (const QString& name : cstest::entriesIn(dir.path())) if (name.startsWith(".~gb")) kept = contents(dir.filePath(name));
        QCOMPARE(kept, QByteArray("older"));
#else
        QVERIFY(QFile::remove(old));
        QVERIFY(cstest::makeFileSymlink("old.txt", old)); // a link to itself: stat fails, but not because nothing is there
        QVERIFY(!copy_safety::replaceFileAtomically(fresh, old, &error, &displaced));
        QVERIFY(QFileInfo(old).isSymLink());
#endif
        QCOMPARE(contents(fresh), QByteArray("ours"));
    }
    void aSourceThatCannotBeReadIsNotCalledMissing() {
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album") && QDir(source.path()).mkpath("Elsewhere/In"));
        const QString a = touch(source, "a.txt", "ours"), album = source.filePath("Album");
        const auto nothing = [](FaultPoint, const QString&, qint64) { return false; };
        const auto mode = CopyMoveService::TransferMode::Move;
        QCOMPARE(runWith({source.filePath("b.txt")}, target.path(), mode, nothing).failures, QStringList{"b.txt: Missing: it no longer exists."});
        QCOMPARE(runWith({source.filePath("Away/b.txt")}, target.path(), mode, nothing).failures, QStringList{"b.txt: " + kUnreadable});
        QCOMPARE(runWith({a}, target.path(), mode, [&](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::ReadState && path == a; }).failures,
                 QStringList{"a.txt: " + kUnreadable});
        QCOMPARE(runWith({album}, target.path(), mode, [&](FaultPoint point, const QString& path, qint64) {
            return (point == FaultPoint::ReadState || point == FaultPoint::ListFolder) && path == album; }).failures, QStringList{"Album: " + kUnreadable});
        // A link whose target is in a folder that can't be opened: nobody can say the target is gone.
        const QString link = source.filePath("link");
        QVERIFY(cstest::makeFolderAlias(source.filePath("Elsewhere/In"), link));
        const auto removeLink = qScopeGuard([&] { cstest::removeFolderAlias(link); });
        QVERIFY(QDir(source.filePath("Elsewhere")).removeRecursively());
        QCOMPARE(runWith({link}, target.path(), CopyMoveService::TransferMode::Copy, nothing).failures, QStringList{"link: " + kUnreadable});
        QVERIFY(QDir(source.path()).mkpath("Elsewhere"));
        QCOMPARE(runWith({link}, target.path(), CopyMoveService::TransferMode::Copy, nothing).failures, QStringList{"link: BrokenLink: what this link points to no longer exists."});
        QCOMPARE(contents(a), QByteArray("ours"));
        QVERIFY(QDir(target.path()).isEmpty()); // nothing is made for an item that can't be read
    }
    void aTargetThatCannotBeCheckedIsNeitherFreeNorTaken() {
        using copy_safety::FaultPoint;
        using Policy = CopyMoveService::CollisionPolicy;
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        const QString a = touch(source, "a.txt", "ours");
        touch(source, "Album/p.txt", "ours");
        const auto unreadable = [&](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::ReadState && path.startsWith(target.path() + "/"); };
        for (const auto policy : {Policy::RenameBoth, Policy::Skip, Policy::Overwrite}) for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
            QCOMPARE(runWith({a}, target.path(), mode, unreadable, policy).failures, QStringList{"a.txt: " + kCannotWrite}); // Skip said nothing
            QCOMPARE(runWith({source.filePath("Album")}, target.path(), mode, unreadable, policy).failures, QStringList{"Album: " + kCannotWrite});
        }
        QCOMPARE(contents(a), QByteArray("ours"));
        QCOMPARE(contents(source.filePath("Album/p.txt")), QByteArray("ours"));
        QVERIFY(QDir(target.path()).isEmpty());
        // A folder still to be made is free, as before.
        QCOMPARE(runWith({source.filePath("Album")}, target.filePath("New/Deeper"), CopyMoveService::TransferMode::Copy, [](FaultPoint, const QString&, qint64) { return false; }).failures, QStringList{});
        QCOMPARE(contents(target.filePath("New/Deeper/Album/p.txt")), QByteArray("ours"));
    }
    void aPlanSaysUnreadableNotGone() {
        using copy_safety::FaultPoint;
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("In") && QDir(source.path()).mkpath("Album"));
        const QString a = touch(source, "In/a.txt", "ours"), b = touch(source, "b.jpg", "ours");
        touch(source, "b.xmp", "ours");
        CopyMoveService service;
        QCOMPARE(planOf(service, {source.filePath("gone.txt")}, target.path(), "file")["rejected"].toList().at(0).toMap()["reason"].toString(), QString("missing"));
        QCOMPARE(planOf(service, {source.filePath("Away/a.txt")}, target.path(), "file")["rejected"].toList().at(0).toMap()["reason"].toString(), QString("inaccessible"));
        const auto confirm = [&](const QStringList& paths, const QString& scope, const std::function<void()>& between, copy_safety::FaultHook hook) {
            const QVariantMap plan = planOf(service, paths, target.path(), scope, CopyMoveService::TransferMode::Move);
            between();
            FaultHookScope guard(std::move(hook));
            QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
            if (!service.confirmTransfer(plan["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth)) return QStringList{"not confirmed"};
            if (!QTest::qWaitFor([&] { return batch.count() == 1; }, kWait)) return QStringList{"timeout"};
            QStringList out = failuresOf(finished);
            out.sort();
            return out;
        };
        const auto nothing = [](FaultPoint, const QString&, qint64) { return false; };
        QCOMPARE(confirm({a}, "file", [&] { QDir().rename(source.filePath("In"), source.filePath("Away")); }, nothing), QStringList{"a.txt: " + kUnreadable});
        const auto targetUnreadable = [&](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::ReadState && path == target.filePath("b.xmp"); };
        QCOMPARE(confirm({b}, "asset", [] {}, targetUnreadable), (QStringList{"b.jpg: " + kCannotWrite, "b.xmp: " + kCannotWrite})); // never half an asset
        // The same two, after the check of the whole asset passed.
        int reads = 0;
        QCOMPARE(confirm({b}, "file", [] {}, [&](FaultPoint point, const QString& path, qint64) {
            return point == FaultPoint::ReadState && path == target.filePath("b.jpg") && ++reads > 1; }), QStringList{"b.jpg: " + kCannotWrite});
        int listings = 0; // the first one counts the files
        QCOMPARE(confirm({source.filePath("Album")}, "file", [] {}, [&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::ListFolder && ++listings == 2) QDir(target.path()).removeRecursively();
            return point == FaultPoint::BeforeRename; }), QStringList{"Album: Could not create destination folder."});
        QVERIFY(!QFileInfo::exists(target.path()));
        QVERIFY(QDir().mkpath(target.path()));
        // The confirmed destination is gone: its drive may be, so it isn't made again.
        QCOMPARE(confirm({source.filePath("Album")}, "file", [&] { QDir(target.path()).removeRecursively(); }, nothing), QStringList{"Album: " + kCannotWrite});
        QVERIFY(!QFileInfo::exists(target.path()));
        QCOMPARE(contents(b), QByteArray("ours"));
        QCOMPARE(contents(source.filePath("Away/a.txt")), QByteArray("ours"));
        QVERIFY(QFileInfo(source.filePath("Album")).isDir());
    }

    // ---- Round 4, B-2: a folder that can't be listed is a failure, never an empty folder
    void aFolderThatCannotBeListedIsAFailure_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("nested");
        QTest::addColumn<int>("read"); // entries read before the listing fails
        for (const bool move : {false, true}) for (const bool nested : {false, true}) for (const int read : {0, 1})
            QTest::addRow("%s, %s, %s", move ? "move" : "copy", nested ? "inside a folder" : "by itself", read ? "stops partway" : "refused") << move << nested << read;
    }
    void aFolderThatCannotBeListedIsAFailure() {
        using copy_safety::FaultPoint;
        QFETCH(bool, move);
        QFETCH(bool, nested);
        QFETCH(int, read);
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album/Sub"));
        touch(source, "Album/Sub/1.txt", "one");
        touch(source, "Album/Sub/2.txt", "two");
        touch(source, "Album/p.txt", "ours");
        const QString shut = nested ? "Sub" : "Album";
        FaultHookScope hook([&](FaultPoint point, const QString& path, qint64 entries) {
            return point == FaultPoint::BeforeRename || (point == FaultPoint::ListFolder && QFileInfo(path).fileName() == shut && entries == read);
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy,
                                CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QStringList expected{shut + ": Cannot open source folder."};
        if (nested) expected << "Album: Incomplete: not everything in this folder was transferred.";
        QCOMPARE(failuresOf(finished), expected);
        QVERIFY(warningsOf(finished).isEmpty());
        QCOMPARE(batch[0][1].toInt(), nested ? 1 : 0); // p.txt, and no folder counted as done
        QCOMPARE(cstest::entriesIn(target.path()), nested ? QStringList{"Album"} : QStringList{});
        if (nested) QCOMPARE(cstest::entriesIn(target.filePath("Album")), QStringList{"p.txt"});
        QCOMPARE(contents(source.filePath("Album/Sub/1.txt")), QByteArray("one"));
        QCOMPARE(contents(source.filePath("Album/Sub/2.txt")), QByteArray("two"));
    }
    void anEmptyFolderIsStillACleanSuccess() {
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album"));
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(QFileInfo(target.filePath("Album")).isDir());
        QVERIFY(failuresOf(finished).isEmpty() && warningsOf(finished).isEmpty());
    }

    // ---- Round 4, N-2: a move never takes files out of a linked folder (a copy: file_safety_02_tests)
    void aMoveLeavesALinkedFolderAlone_data() {
        QTest::addColumn<QString>("where");
        QTest::addColumn<bool>("dangling");
        QTest::newRow("in a folder") << "Album" << false;
        QTest::newRow("deeper") << "Album/Sub" << false;
        QTest::newRow("by itself") << "" << false;
#ifdef Q_OS_WIN // a dangling symbolic link doesn't say it named a folder: aDanglingLinkIsReported
        QTest::newRow("dangling, in a folder") << "Album" << true;
        QTest::newRow("dangling, by itself") << "" << true;
#endif
    }
    void aMoveLeavesALinkedFolderAlone() {
        QFETCH(QString, where);
        QFETCH(bool, dangling);
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album/Sub") && QDir(source.path()).mkpath("Elsewhere"));
        touch(source, "Album/p.txt", "ours");
        if (!dangling) touch(source, "Elsewhere/theirs.txt", "theirs");
        const QString link = where.isEmpty() ? source.filePath("link") : source.filePath(where + "/link");
        QVERIFY(cstest::makeFolderAlias(source.filePath("Elsewhere"), link));
        const auto removeLink = qScopeGuard([&] { cstest::removeFolderAlias(link); });
        if (dangling) QVERIFY(QDir().rmdir(source.filePath("Elsewhere")));
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::BeforeRename; });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({where.isEmpty() ? link : source.filePath("Album")}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(failuresOf(finished), QStringList{"link: LinkKept: a link to a folder is not moved file by file."});
        QCOMPARE(service.totalItems(), where.isEmpty() ? 1 : 4); // what is behind the link isn't counted as work
        QVERIFY(assets::detail::occupiedOnDisk(link));
        if (!dangling) QCOMPARE(contents(source.filePath("Elsewhere/theirs.txt")), QByteArray("theirs"));
        QStringList kept;
        if (where == "Album/Sub") kept << "Sub: SourceKept: the original folder could not be removed.";
        if (!where.isEmpty()) kept << "Album: SourceKept: the original folder could not be removed.";
        QCOMPARE(warningsOf(finished), kept);
        QCOMPARE(contents(target.filePath("Album/p.txt")) == "ours", !where.isEmpty());
        QVERIFY(!assets::detail::occupiedOnDisk(target.filePath((where.isEmpty() ? QString() : where + "/") + "link")));
    }
    void aRenamedFolderKeepsItsLinks_data() {
        QTest::addColumn<bool>("noReplace"); // whether the filesystem has a no-replace rename
        QTest::newRow("no-replace rename") << true;
#ifdef Q_OS_LINUX
        QTest::newRow("without one") << false; // review round 3, N-5
#endif
    }
    void aRenamedFolderKeepsItsLinks() {
        QFETCH(bool, noReplace);
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("Album") && QDir(dir.path()).mkpath("Elsewhere") && QDir(dir.path()).mkpath("To"));
        touch(dir, "Elsewhere/theirs.txt", "theirs");
        QVERIFY(cstest::makeFolderAlias(dir.filePath("Elsewhere"), dir.filePath("Album/link")));
        const auto removeLinks = qScopeGuard([&] { cstest::removeFolderAlias(dir.filePath("Album/link")); cstest::removeFolderAlias(dir.filePath("To/Album/link")); });
        FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64) { return !noReplace && point == copy_safety::FaultPoint::NoReplaceUnsupported; });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({dir.filePath("Album")}, dir.filePath("To"), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(failuresOf(finished).isEmpty() && warningsOf(finished).isEmpty());
        const QFileInfo moved(dir.filePath("To/Album/link"));
        QVERIFY(moved.isSymbolicLink() || moved.isJunction());
        QCOMPARE(contents(dir.filePath("Elsewhere/theirs.txt")), QByteArray("theirs"));
        QVERIFY(!QFileInfo::exists(dir.filePath("Album")));
    }
    void aFolderRenameWithoutNoReplaceNeverReplaces() {
#ifndef Q_OS_LINUX
        QSKIP("Windows always has a no-replace rename.");
#else
        using copy_safety::FaultPoint;
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("a/in") && QDir(dir.path()).mkpath("empty"));
        const QString a = touch(dir, "a.txt", "ours");
        bool fillTheNewFolder = false;
        FaultHookScope hook([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeCreateFolder && fillTheNewFolder) { QDir().mkpath(path); QFile file(path + "/theirs"); if (file.open(QIODevice::WriteOnly)) file.write("theirs"); }
            return point == FaultPoint::NoReplaceUnsupported;
        });
        QVERIFY(!copy_safety::renameNoReplace(dir.filePath("a"), dir.filePath("empty"))); // taken, though empty
        QVERIFY(!copy_safety::renameNoReplace(a, dir.filePath("b.txt")));                  // a file: copied instead
        QVERIFY(!copy_safety::renameNoReplace(dir.filePath("a"), dir.filePath("a/below"))); // the rename itself fails
        QVERIFY(!QFileInfo::exists(dir.filePath("a/below")));                              // and leaves no empty folder
        fillTheNewFolder = true;
        QVERIFY(!copy_safety::renameNoReplace(dir.filePath("a"), dir.filePath("late")));
        QCOMPARE(contents(dir.filePath("late/theirs")), QByteArray("theirs"));
        QVERIFY(QFileInfo::exists(dir.filePath("a/in")));
        QCOMPARE(contents(a), QByteArray("ours"));
#endif
    }

    // ---- Round 4, N-1: a shortcut is copied and moved as the file it is
    void aShortcutIsAnOrdinaryFile_data() {
        QTest::addColumn<QString>("goal");
        QTest::addColumn<bool>("move");
        for (const char* goal : {"photo", "folder", "gone"}) {
            QTest::addRow("copy, to a %s", goal) << QString(goal) << false;
            QTest::addRow("move, to a %s", goal) << QString(goal) << true;
        }
    }
    void aShortcutIsAnOrdinaryFile() {
#ifndef Q_OS_WIN
        QSKIP("Shortcut files are special only on Windows.");
#else
        QFETCH(QString, goal);
        QFETCH(bool, move);
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album") && QDir(source.path()).mkpath("folder"));
        touch(source, "photo", QByteArray(100 * 1024, 'x'));
        touch(source, "gone");
        const QString inside = source.filePath("Album/s.lnk"), alone = source.filePath("s.lnk");
        QVERIFY(QFile::link(source.filePath(goal), inside) && QFile::link(source.filePath(goal), alone));
        if (goal == "gone") QVERIFY(QFile::remove(source.filePath(goal)));
        const QByteArray bytes = contents(inside), aloneBytes = contents(alone);
        QVERIFY(bytes.size() > 0 && bytes.size() < 100 * 1024);
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::BeforeRename; });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album"), alone}, target.path(), move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy,
                                CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(failuresOf(finished), QStringList{});
        QCOMPARE(warningsOf(finished), QStringList{});
        QCOMPARE(contents(target.filePath("Album/s.lnk")), bytes);
        QCOMPARE(contents(target.filePath("s.lnk")), aloneBytes);
        QCOMPARE(assets::detail::occupiedOnDisk(inside), !move);
        QCOMPARE(assets::detail::occupiedOnDisk(alone), !move);
        QCOMPARE(service.totalBytes(), bytes.size() + aloneBytes.size());
        if (goal == "photo") QCOMPARE(QFileInfo(source.filePath("photo")).size(), 100 * 1024);
#endif
    }

    // ---- Round 4, N-3: safeguards the round 3 review could remove without a test failing
    void manyFoldersSideBySideAreNotTooDeep() { // M5
        QTemporaryDir source, target;
        for (int i = 0; i < 101; ++i) QVERIFY(QDir(source.path()).mkpath(QStringLiteral("Album/%1").arg(i)));
        touch(source, "Album/99/p.txt", "ours"); // the last by name
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(failuresOf(finished), QStringList{});
        QCOMPARE(contents(target.filePath("Album/99/p.txt")), QByteArray("ours"));
    }
    void aFolderOfUnknownIdentityIsNotMergedInto() { // M6
        QTemporaryDir source, target;
        QVERIFY(QDir(source.path()).mkpath("Album") && QDir(target.path()).mkpath("Album"));
        touch(source, "Album/p.txt", "ours");
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
            return point == copy_safety::FaultPoint::BeforeRename || point == copy_safety::FaultPoint::Identify;
        });
        CopyMoveService service;
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({source.filePath("Album")}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::Overwrite);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(failuresOf(finished), QStringList{"Album: Could not confirm that source and destination are different folders."});
        QVERIFY(QDir(target.filePath("Album")).isEmpty());
        QCOMPARE(contents(source.filePath("Album/p.txt")), QByteArray("ours"));
    }
};

QTEST_GUILESS_MAIN(AssetGroupTests)
#include "asset_group_tests.moc"
