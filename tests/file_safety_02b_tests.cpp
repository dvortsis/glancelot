// FILE-SAFETY-02, part b: a deletion of very many files is planned in one pass that hears a stop request at every step, and files whose
// names Windows mixes up or keeps for itself. The paths of the first part are made up. All files are made in a folder of the test's own.
#include "glancelot/copy_move_service.hpp"
#include "glancelot/file_operations.hpp"
#include "plan_probe.hpp"
#include "platform_trash.hpp"
#include "system_path_test_support.hpp"
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QtTest>
#include <cwctype>
#include <map>

using namespace glancelot;
namespace fs = std::filesystem;

namespace {
#ifdef Q_OS_WIN
const fs::path kPhotos = L"C:\\Photos";
#else
const fs::path kPhotos = "/photos";
#endif
constexpr std::size_t kMany = 100000;
constexpr quint64 kNever = ~quint64(0);

fs::path numbered(const fs::path& folder, const char* name, std::size_t number, const char* suffix = "") {
    return folder / (name + std::to_string(number) + suffix);
}
// A name with an ending is a file, and each item is one of its own.
struct Disk {
    std::uint64_t items = 0;
    std::optional<MutationTarget> operator()(const fs::path& path) {
        MutationTarget item;
        item.path = path;
        item.kind = path.has_extension() ? TargetKind::File : TargetKind::Folder;
        item.identity = {1, ++items};
        return item;
    }
};
struct Work { quint64 steps = 0, asked = 0; qint64 ms = 0; DeletionPlan plan; };
// Asks to stop at step `stopAt`.
Work planned(const std::vector<fs::path>& paths, quint64 stopAt = kNever) {
    std::stop_source stop;
    Work work;
    Disk disk;
    const detail::PlanProbe probe{[&](const fs::path& path) { ++work.asked; return disk(path); }, [&] { if (++work.steps == stopAt) stop.request_stop(); }};
    QElapsedTimer clock;
    clock.start();
    work.plan = detail::planDeletion(paths, stop.get_token(), 0, {}, &probe);
    work.ms = clock.elapsed();
    return work;
}
// `count` paths, and how many of them stay in the plan.
struct Shape { std::vector<fs::path> paths; std::size_t targets; };
Shape shaped(const QString& name, std::size_t count) {
    Shape shape{{}, count};
    const fs::path trip = kPhotos / "trip";
    const bool first = name == "the folder first", last = name == "the folder last";
    if (first) shape.paths.push_back(trip);
    while (shape.paths.size() + last < count) {
        const std::size_t i = shape.paths.size();
        shape.paths.push_back(name == "each in a folder of its own" ? numbered(kPhotos, "trip", i) / "a.jpg"
                              : name == "folders" ? numbered(kPhotos, "trip", i)
                              : numbered(trip, "", name == "every photo twice" ? i % (count / 2) : i, ".jpg"));
    }
    if (last) shape.paths.push_back(trip);
    if (first || last) shape.targets = 1;
    if (name == "every photo twice") shape.targets = count / 2;
    return shape;
}
fs::path::string_type folded(fs::path::string_type text) {
#ifdef Q_OS_WIN
    for (auto& c : text) c = wchar_t(std::towlower(c));
#endif
    return text;
}
// Which items stay, by the former rule: each item compared with all the others.
std::vector<fs::path> comparedWithAll(const std::vector<MutationTarget>& items) {
    std::vector<fs::path> stay;
    std::vector<bool> drop(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (std::size_t j = 0; j < items.size() && !drop[i]; ++j) {
            if (i == j || drop[j]) continue;
            const auto& a = items[j]; const auto& b = items[i];
            const auto above = folded(a.path.native()), below = folded(b.path.native());
            if (above == below || (a.identity.file != 0 && a.identity == b.identity)) drop[i] = j < i;
            else drop[i] = a.kind == TargetKind::Folder && !a.link && below.starts_with(above + fs::path::preferred_separator);
        }
        if (!drop[i]) stay.push_back(items[i].path);
    }
    return stay;
}
std::vector<fs::path> pathsOf(const std::vector<MutationTarget>& targets) {
    std::vector<fs::path> paths;
    for (const auto& target : targets) paths.push_back(target.path);
    return paths;
}
QByteArray listOf(const std::vector<fs::path>& paths) {
    QByteArray text;
    for (const auto& path : paths) text += QByteArray::fromStdString(path.generic_string()) + "  ";
    return text;
}
}

class FileSafety02bTests final : public QObject {
    Q_OBJECT
private slots:
    void theWorkGrowsWithTheNumberOfFiles_data() {
        QTest::addColumn<QString>("shape");
        for (const char* shape : {"photos in one folder", "each in a folder of its own", "the folder first", "the folder last", "folders", "every photo twice"})
            QTest::newRow(shape) << QString(shape);
    }
    void theWorkGrowsWithTheNumberOfFiles() {
        QFETCH(QString, shape);
        const Shape some = shaped(shape, kMany / 2), many = shaped(shape, kMany);
        QCOMPARE(many.paths.size(), kMany);
        constexpr quint64 tooMuch = 40 * kMany; // or a planner that compares everything with everything would take hours to fail
        const Work half = planned(some.paths, tooMuch), all = planned(many.paths, tooMuch);
        QVERIFY2(!half.plan.cancelled && !all.plan.cancelled, "far more steps than files");
        QCOMPARE(half.plan.targets.size(), some.targets);
        QCOMPARE(all.plan.targets.size(), many.targets);
        QCOMPARE(all.plan.rejected.size(), kMany - many.targets);
        QCOMPARE(all.asked, quint64(kMany));
        qInfo("%zu paths: %llu steps, %lld ms. Half of them: %llu steps, %lld ms.", kMany, all.steps, all.ms, half.steps, half.ms);
        QVERIFY(all.steps >= kMany && 10 * all.steps <= 21 * half.steps); // twice the files, twice the work
    }
    void aStopIsHeardInEveryPart_data() {
        QTest::addColumn<QString>("shape");
        QTest::addColumn<double>("part");
        for (const char* shape : {"photos in one folder", "the folder last"})
            for (const double part : {0.0, 0.2, 0.5, 0.8, 1.0}) QTest::addRow("%s, %.0f%%", shape, 100 * part) << QString(shape) << part;
    }
    void aStopIsHeardInEveryPart() {
        QFETCH(QString, shape); QFETCH(double, part);
        const auto paths = shaped(shape, 1000).paths;
        const quint64 steps = planned(paths).steps, at = std::max<quint64>(1, quint64(part * double(steps)));
        QVERIFY(steps >= 2000);
        const Work stopped = planned(paths, at);
        QVERIFY(stopped.plan.cancelled);
        QVERIFY(stopped.plan.targets.empty() && stopped.plan.rejected.empty());
        QVERIFY2(stopped.steps - at <= 4, qPrintable(QString::number(stopped.steps - at))); // the folders above one path at most
    }
    void theSameItemsGoAsBefore() {
        QRandomGenerator random(20270101);
        const auto below = [&](int limit) { return int(random.bounded(limit)); };
        int dropped = 0;
        for (int round = 0; round < 4000; ++round) {
            std::map<fs::path::string_type, MutationTarget> disk; // what is asked for twice is the same item twice
            std::uint64_t folders = 100;
            std::vector<fs::path> paths;
            std::vector<MutationTarget> items;
            for (int i = 2 + below(9); i > 0; --i) {
                fs::path path = kPhotos;
                for (int depth = 1 + below(3); depth > 0; --depth) {
                    std::string name(1 + below(2), char('a' + below(2)));
#ifdef Q_OS_WIN
                    if (!below(3)) name[0] = char(name[0] - 'a' + 'A');
#endif
                    path /= name;
                }
                auto [found, isNew] = disk.try_emplace(folded(path.native()));
                MutationTarget& item = found->second;
                if (isNew) {
                    item.kind = below(3) ? TargetKind::Folder : TargetKind::File;
                    item.link = !below(5);
                    // Files can share a number, as two names of one file do. 0: the drive has none.
                    item.identity = {1, item.kind == TargetKind::Folder ? ++folders : std::uint64_t(below(4))};
                }
                paths.push_back(path);
                items.push_back(item);
                items.back().path = path;
            }
            const detail::PlanProbe probe{[&](const fs::path& path) {
                MutationTarget item = disk.at(folded(path.native()));
                item.path = path;
                return std::optional(item);
            }, {}};
            const auto plan = detail::planDeletion(paths, {}, 0, {}, &probe);
            const auto expected = comparedWithAll(items), found = pathsOf(plan.targets);
            const QByteArray lists = "asked for: " + listOf(paths) + "\nexpected: " + listOf(expected) + "\nfound: " + listOf(found);
            QVERIFY2(found == expected, lists.constData());
            QCOMPARE(plan.rejected.size(), paths.size() - expected.size());
            for (const auto& row : plan.rejected) QVERIFY(row.reason == PlanRejection::Duplicate);
            dropped += int(plan.rejected.size());
        }
        QVERIFY(dropped > 1000);
    }
    // One folder mounted at two places: what is in the second goes with the first.
    void whatIsInAFolderUnderItsOtherName() {
        const fs::path one = kPhotos / "one", two = kPhotos / "two";
        const detail::PlanProbe probe{[&](const fs::path& path) {
            auto item = Disk{}(path);
            item->identity = {1, item->kind == TargetKind::Folder ? 7u : 8u};
            return item;
        }, {}};
        const auto plan = detail::planDeletion({one, two, two / "a.jpg"}, {}, 0, {}, &probe);
        QVERIFY(pathsOf(plan.targets) == std::vector<fs::path>{one});
        QCOMPARE(plan.rejected.size(), std::size_t(2));
    }

    void theNeighbourStays_data() {
        QTest::addColumn<QString>("odd");
        QTest::newRow("dot") << QString("a.jpg.");
        QTest::newRow("space") << QString("a.jpg ");
        QTest::newRow("dots and spaces") << QString("a.jpg . .");
    }
    // "a.jpg" and "a.jpg." are two files. The plain one goes to the trash alone, and the other one is refused.
    void theNeighbourStays() {
#ifdef Q_OS_WIN
        QFETCH(QString, odd);
        // Puts aside exactly the file at the path that it gets.
        struct Aside final : TrashBackend {
            std::wstring to;
            DeleteResult moveToTrash(const MutationTarget& target) override {
                const bool moved = MoveFileExW((L"\\\\?\\" + target.path.native()).c_str(), to.c_str(), 0);
                return {target.path, moved ? DeleteOutcome::Trashed : DeleteOutcome::Failed, {}};
            }
        };
        const bool real = qEnvironmentVariableIsSet("GLANCELOT_TRASH_SMOKE"); // as in file_operation_service_tests
        qInfo("%s", real ? "Also with the real Recycle Bin, which keeps the generated file." : "Without the real Recycle Bin.");
        for (int pass = 0; pass <= int(real); ++pass) {
            pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path("photos")) && pathtest::makeFolder(root.path("trash")));
            const QString plain = root.path("photos/a.jpg"), other = root.path("photos/" + odd);
            QVERIFY(pathtest::write(plain, "plain") && pathtest::write(other, "odd"));
            QCOMPARE(pathtest::read(plain), std::optional<QByteArray>("plain")); // two files indeed
            const auto path = [](const QString& text) { return fs::path(QDir::toNativeSeparators(text).toStdWString()); };
            Aside aside;
            aside.to = pathtest::raw(root.path("trash/a.jpg"));
            const auto recycler = platform_trash::make();
            TrashBackend& trash = pass ? *recycler : static_cast<TrashBackend&>(aside);

            const DeletionPlan refused = planDeletion({path(other)});
            QVERIFY(refused.targets.empty());
            QCOMPARE(int(refused.rejected.at(0).reason), int(PlanRejection::UnsupportedPath));
            QVERIFY2(refused.rejected[0].message == "a name in its path ends in a dot or a space", refused.rejected[0].message.c_str());
            DeletionPlan anyway; // even one made in another way
            anyway.targets.emplace_back().path = path(other);
            QCOMPARE(int(executeDeletion(anyway, trash).at(0).outcome), int(DeleteOutcome::Failed));
            QVERIFY(pathtest::read(plain) == QByteArray("plain") && pathtest::read(other) == QByteArray("odd"));

            const DeletionPlan plan = planDeletion({path(plain), path(other)});
            QCOMPARE(plan.targets.size(), std::size_t(1));
            const auto results = executeDeletion(plan, trash);
            QVERIFY2(results.at(0).outcome == DeleteOutcome::Trashed, results[0].message.c_str());
            QVERIFY(!pathtest::exists(plain));
            QCOMPARE(pathtest::read(other), std::optional<QByteArray>("odd"));
            if (!pass) QCOMPARE(pathtest::read(root.path("trash/a.jpg")), std::optional<QByteArray>("plain"));
        }
#else
        QSKIP("Elsewhere these are ordinary names.");
#endif
    }
    void aNameThatWindowsKeepsForItself_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("move");
        for (const char* name : {"nul.jpg", "aux.jpg", "con.jpg"})
            for (const bool move : {false, true}) QTest::addRow("%s %s", move ? "move" : "copy", name) << QString(name) << move;
    }
    // Some versions of Windows take "nul.jpg" for a device, others for a file. Either the file arrives as it is, or it stays and the
    // person hears of it. It never counts as copied or moved when it isn't.
    void aNameThatWindowsKeepsForItself() {
#ifdef Q_OS_WIN
        QFETCH(QString, name); QFETCH(bool, move);
        pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path("from")) && pathtest::makeFolder(root.path("to")));
        const QString source = root.path("from/" + name), copy = root.path("to/" + name);
        QVERIFY(pathtest::write(source, "mine"));
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), finished(&service, &CopyMoveService::batchFinished);
        const quint64 id = service.planTransfer({source}, root.path("to"), move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 15000);
        const QVariantMap plan = ready[0][1].toMap();
        bool arrived = false;
        if (!plan["targets"].toList().isEmpty()) {
            QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 30000);
            arrived = finished[0][1].toInt() == 1;
            QCOMPARE(finished[0][2].toInt(), arrived ? 0 : 1);
        } else QCOMPARE(plan["rejected"].toList().size(), 1);
        qInfo("%s: %s", qPrintable(name), arrived ? "an ordinary file here" : "refused here");
        QCOMPARE(pathtest::read(source), arrived && move ? std::nullopt : std::optional<QByteArray>("mine"));
        QCOMPARE(pathtest::read(copy), arrived ? std::optional<QByteArray>("mine") : std::nullopt);
#else
        QSKIP("Elsewhere these are ordinary names.");
#endif
    }
    void deletingANameThatWindowsKeepsForItself() {
#ifdef Q_OS_WIN
        pathtest::Folder root; QVERIFY(root.valid());
        for (const char* name : {"nul.jpg", "aux.jpg", "con.jpg"}) QVERIFY(pathtest::write(root.path(name), "mine"));
        struct Counting final : TrashBackend {
            int calls = 0;
            DeleteResult moveToTrash(const MutationTarget& target) override { ++calls; return {target.path, DeleteOutcome::Trashed, {}}; }
        } trash;
        for (const char* name : {"nul.jpg", "aux.jpg", "con.jpg"}) {
            const DeletionPlan plan = planDeletion({fs::path(QDir::toNativeSeparators(root.path(name)).toStdWString())});
            QCOMPARE(plan.targets.size() + plan.rejected.size(), std::size_t(1)); // never silently gone from the plan
            trash.calls = 0;
            for (const auto& target : plan.targets) QCOMPARE(target.bytes, std::uintmax_t(4)); // the file, not the device
            QCOMPARE(executeDeletion(plan, trash).size(), plan.targets.size());
            QCOMPARE(trash.calls, int(plan.targets.size()));
            QCOMPARE(pathtest::read(root.path(name)), std::optional<QByteArray>("mine"));
        }
#else
        QSKIP("Elsewhere these are ordinary names.");
#endif
    }
};

QTEST_GUILESS_MAIN(FileSafety02bTests)
#include "file_safety_02b_tests.moc"
