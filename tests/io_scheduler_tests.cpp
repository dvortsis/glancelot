#include "glancelot/io_scheduler.hpp"
#include "glancelot/thumbnail_service.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/resource_ledger.hpp"
#include "resource_limit_probe.hpp"
#include <QTest>
#include <QDeadlineTimer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <thread>

#ifndef GLANCELOT_DECODER_PATH
#define GLANCELOT_DECODER_PATH ""
#endif

using namespace glancelot;
namespace res = glancelot::resource;

namespace {
constexpr qint64 MiB = 1LL << 20;
// E1B: the process ledger with a limit of its own, and another part of the app that holds some of it.
struct LedgerScope {
    res::ResourceLedger& ledger = res::ResourceLedger::instance();
    res::OwnerId other = ledger.registerOwner("other");
    const res::ResourceLedger::Snapshot before = ledger.snapshot();
    const qint64 baseline = before.aggregate;
    explicit LedgerScope(qint64 room) {
        ledger.setThresholds({0.80, 0.65, 0.95, 0}); // no cooldown
        limit(room);
        QCoreApplication::processEvents();           // what an earlier test left behind
    }
    ~LedgerScope() {
        IoScheduler::instance().reset();
        ledger.unregisterOwner(other); ledger.setLimitSources({}); ledger.setThresholds({});
        res::containerBytes = res::kUnknown;
    }
    void limit(qint64 room) { res::LimitSources s; s.userCapBytes = baseline + room; s.safetyReserveBytes = 0; ledger.setLimitSources(s); }
    res::Reservation hold(qint64 bytes) {
        return ledger.tryReserve({res::Ledger::CpuPixels, res::Priority::Foreground, other, bytes, 0, 0, "other"});
    }
    qint64 more(res::Ledger which) const { return ledger.snapshot().ledgers[int(which)].charged - before.ledgers[int(which)].charged; }
};
const QString kPhoto = "/fast/photo.jpg";
}

class IoSchedulerTests : public QObject {
    Q_OBJECT
private slots:
    void init() {
        IoScheduler::instance().reset();
    }

    void testDetectStorageTypeWithOverrides() {
        auto& sched = IoScheduler::instance();
        
        // UNC paths automatically detect as Network
        QCOMPARE(sched.detectStorageType("//nas/photos/img.jpg"), StorageDeviceType::Network);
        QCOMPARE(sched.detectStorageType("\\\\server\\share\\photo.png"), StorageDeviceType::Network);

        // Path overrides for test fixtures
        sched.setPathOverride("/mnt/fast_nvme", StorageDeviceType::Ssd);
        sched.setPathOverride("/mnt/archive_hdd", StorageDeviceType::Rotational);
        sched.setPathOverride("/mnt/smb_share", StorageDeviceType::Network);

        QCOMPARE(sched.detectStorageType("/mnt/fast_nvme/pic.jpg"), StorageDeviceType::Ssd);
        QCOMPARE(sched.detectStorageType("/mnt/archive_hdd/sub/pic.jpg"), StorageDeviceType::Rotational);
        QCOMPARE(sched.detectStorageType("/mnt/smb_share/test.png"), StorageDeviceType::Network);

        sched.clearPathOverrides();
        // After clearing overrides, /mnt/fast_nvme falls back to default
        QCOMPARE(sched.detectStorageType("/mnt/fast_nvme/pic.jpg"), StorageDeviceType::Ssd);
    }

    void testManualProfileOverride() {
        auto& sched = IoScheduler::instance();
        sched.setPathOverride("/mnt/hdd", StorageDeviceType::Rotational);
        QCOMPARE(sched.detectStorageType("/mnt/hdd/img.jpg"), StorageDeviceType::Rotational);
        QCOMPARE(sched.effectiveStorageType("/mnt/hdd/img.jpg"), StorageDeviceType::Rotational);

        // Force manual SSD profile
        sched.setProfile(StorageProfile::Ssd);
        QCOMPARE(sched.profile(), StorageProfile::Ssd);
        QCOMPARE(sched.effectiveStorageType("/mnt/hdd/img.jpg"), StorageDeviceType::Ssd);

        // Force manual Network profile
        sched.setProfile(StorageProfile::Network);
        QCOMPARE(sched.profile(), StorageProfile::Network);
        QCOMPARE(sched.effectiveStorageType("/mnt/hdd/img.jpg"), StorageDeviceType::Network);

        // Revert to Auto
        sched.setProfile(StorageProfile::Auto);
        QCOMPARE(sched.profile(), StorageProfile::Auto);
        QCOMPARE(sched.effectiveStorageType("/mnt/hdd/img.jpg"), StorageDeviceType::Rotational);
    }

    void testConcurrencyLimitsAndDeadlinesByProfile() {
        auto& sched = IoScheduler::instance();
        sched.setPathOverride("/fast", StorageDeviceType::Ssd);
        sched.setPathOverride("/slow", StorageDeviceType::Rotational);
        sched.setPathOverride("/remote", StorageDeviceType::Network);

        // SSD allows up to 2 workers, 5000ms deadline, prefetch allowed
        QCOMPARE(sched.maxConcurrentBackgroundWorkers("/fast/1.jpg"), 2);
        QCOMPARE(sched.recommendedThumbnailDeadlineMs("/fast/1.jpg"), 5000);
        QVERIFY(sched.isPrefetchPermitted("/fast/1.jpg"));

        // Rotational limits to 1 worker, 8000ms deadline
        QCOMPARE(sched.maxConcurrentBackgroundWorkers("/slow/1.jpg"), 1);
        QCOMPARE(sched.recommendedThumbnailDeadlineMs("/slow/1.jpg"), 8000);

        // Network limits to 1 worker, 3000ms deadline, prefetch disabled
        QCOMPARE(sched.maxConcurrentBackgroundWorkers("/remote/1.jpg"), 1);
        QCOMPARE(sched.recommendedThumbnailDeadlineMs("/remote/1.jpg"), 3000);
        QVERIFY(!sched.isPrefetchPermitted("/remote/1.jpg"));
    }

    void testPriorityAdmissionAndPreemption() {
        auto& sched = IoScheduler::instance();
        sched.setPathOverride("/test", StorageDeviceType::Ssd);

        // Admit 2 background thumbnail jobs on SSD
        QVERIFY(sched.tryAdmit(101, JobPriority::Thumbnail, 1024, "/test/1.jpg"));
        QVERIFY(sched.tryAdmit(102, JobPriority::Thumbnail, 1024, "/test/2.jpg"));
        QCOMPARE(sched.activeJobCount(), 2);

        // 3rd background job on SSD exceeds max background workers (2)
        QVERIFY(!sched.tryAdmit(103, JobPriority::Thumbnail, 1024, "/test/3.jpg"));

        // Foreground decode ALWAYS admits regardless of background count
        QVERIFY(sched.tryAdmit(1, JobPriority::Foreground, 1024, "/test/hero.jpg"));
        QCOMPARE(sched.activeJobCount(), 3);
        QCOMPARE(sched.activeForegroundJobs(), 1);

        // Speculative prefetch is denied while foreground decode is running
        QVERIFY(!sched.isPrefetchPermitted("/test/ahead.jpg"));
        QVERIFY(!sched.tryAdmit(201, JobPriority::Prefetch, 1024, "/test/ahead.jpg"));

        // Release foreground decode
        sched.release(1);
        QCOMPARE(sched.activeForegroundJobs(), 0);
        QCOMPARE(sched.activeJobCount(), 2);

        // Release one background job
        sched.release(101);
        QCOMPARE(sched.activeJobCount(), 1);

        // Now prefetch is allowed
        QVERIFY(sched.isPrefetchPermitted("/test/ahead.jpg"));
        QVERIFY(sched.tryAdmit(201, JobPriority::Prefetch, 1024, "/test/ahead.jpg"));
        QCOMPARE(sched.activeJobCount(), 2);
    }

    void testRotationalSerialization() {
        auto& sched = IoScheduler::instance();
        sched.setPathOverride("/disk", StorageDeviceType::Rotational);

        // Rotational only allows 1 background worker to avoid head thrashing
        QVERIFY(sched.tryAdmit(10, JobPriority::Thumbnail, 512, "/disk/1.jpg"));
        QVERIFY(!sched.tryAdmit(11, JobPriority::Thumbnail, 512, "/disk/2.jpg"));

        // Rotational prefetch denied if any job active
        QVERIFY(!sched.isPrefetchPermitted("/disk/next.jpg"));

        sched.release(10);
        QCOMPARE(sched.activeJobCount(), 0);
        QVERIFY(sched.isPrefetchPermitted("/disk/next.jpg"));
    }

    void testMemoryBudgetCeiling() {
        auto& sched = IoScheduler::instance();
        sched.setMemoryLimit(10000); // 10,000 bytes limit

        QVERIFY(sched.tryAdmit(1, JobPriority::Thumbnail, 6000, "/local/1.jpg"));
        QCOMPARE(sched.admittedBytes(), 6000);

        // Second job requests 5000 bytes: 6000 + 5000 > 10000 -> rejected
        QVERIFY(!sched.tryAdmit(2, JobPriority::Thumbnail, 5000, "/local/2.jpg"));
        QCOMPARE(sched.admittedBytes(), 6000);

        // Release first job
        sched.release(1);
        QCOMPARE(sched.admittedBytes(), 0);

        // Now second job can admit
        QVERIFY(sched.tryAdmit(2, JobPriority::Thumbnail, 5000, "/local/2.jpg"));
        QCOMPARE(sched.admittedBytes(), 5000);
        sched.release(2);
    }

    void testHelperStringConversions() {
        QCOMPARE(storageDeviceTypeToString(StorageDeviceType::Ssd), "SSD");
        QCOMPARE(storageDeviceTypeToString(StorageDeviceType::Rotational), "HDD");
        QCOMPARE(storageDeviceTypeToString(StorageDeviceType::Network), "Network");
        QCOMPARE(storageDeviceTypeToString(StorageDeviceType::Unknown), "Unknown");

        QCOMPARE(storageProfileToString(StorageProfile::Auto), "auto");
        QCOMPARE(storageProfileToString(StorageProfile::Ssd), "ssd");
        QCOMPARE(storageProfileToString(StorageProfile::Rotational), "hdd");
        QCOMPARE(storageProfileToString(StorageProfile::Network), "network");

        QCOMPARE(parseStorageProfile("SSD"), StorageProfile::Ssd);
        QCOMPARE(parseStorageProfile("hdd"), StorageProfile::Rotational);
        QCOMPARE(parseStorageProfile("Rotational"), StorageProfile::Rotational);
        QCOMPARE(parseStorageProfile("network"), StorageProfile::Network);
        QCOMPARE(parseStorageProfile("smb"), StorageProfile::Network);
        QCOMPARE(parseStorageProfile("nfs"), StorageProfile::Network);
        QCOMPARE(parseStorageProfile("invalid"), StorageProfile::Auto);
    }

    void testThumbnailServiceIntegration() {
        auto& sched = IoScheduler::instance();
        sched.setPathOverride("/slow_disk", StorageDeviceType::Rotational);

        ThumbnailService thumbs(GLANCELOT_DECODER_PATH);
        thumbs.setWorkerCount(2);

        // Request a thumbnail on Rotational disk
        const quint64 id1 = thumbs.request("/slow_disk/img1.png", 64, thumbs.epoch());
        QVERIFY(id1 > 0);

        // Admission ledger reflects job or attempt
        thumbs.cancel(id1);
        QCOMPARE(sched.activeForegroundJobs(), 0);

        thumbs.shutdown();
    }

    void testViewerControllerIntegration() {
        ViewerController controller;
        auto& sched = IoScheduler::instance();

        // Check defaults
        QCOMPARE(controller.storageProfile(), "auto");
        QCOMPARE(sched.profile(), StorageProfile::Auto);

        // Setting profile
        controller.setStorageProfile("ssd");
        QCOMPARE(controller.storageProfile(), "ssd");
        QCOMPARE(sched.profile(), StorageProfile::Ssd);

        // Commands
        controller.trigger("storage-profile-hdd");
        QCOMPARE(controller.storageProfile(), "hdd");
        QCOMPARE(sched.profile(), StorageProfile::Rotational);

        controller.trigger("storage-profile-network");
        QCOMPARE(controller.storageProfile(), "network");
        QCOMPARE(sched.profile(), StorageProfile::Network);

        controller.trigger("storage-profile-auto");
        QCOMPARE(controller.storageProfile(), "auto");
        QCOMPARE(sched.profile(), StorageProfile::Auto);

        // Current storage type
        QVERIFY(!controller.currentStorageType().isEmpty());
    }

    void testLookaheadStorageGating() {
        auto& sched = IoScheduler::instance();
        sched.setPathOverride("//remote_share/folder", StorageDeviceType::Network);
        sched.setPathOverride("/local_hdd/folder", StorageDeviceType::Rotational);
        sched.setPathOverride("/local_ssd/folder", StorageDeviceType::Ssd);

        // Network: Lookahead prefetch is completely disallowed to prevent remote congestion
        QVERIFY(!sched.isPrefetchPermitted("//remote_share/folder/item.jpg"));

        // SSD: Lookahead permitted when idle
        QVERIFY(sched.isPrefetchPermitted("/local_ssd/folder/item.jpg"));

        // Rotational: Lookahead permitted when idle, but disallowed when any I/O is active
        QVERIFY(sched.isPrefetchPermitted("/local_hdd/folder/item.jpg"));
        sched.tryAdmit(500, JobPriority::Thumbnail, 2048, "/local_hdd/folder/thumb.jpg");
        QVERIFY(!sched.isPrefetchPermitted("/local_hdd/folder/item.jpg"));
        sched.release(500);
        QVERIFY(sched.isPrefetchPermitted("/local_hdd/folder/item.jpg"));
    }

    // ---- E1B: the process ledger ----
    void aJobCountsInTheLedgerUntilItEnds() {
        LedgerScope scope(1024 * MiB);
        auto& sched = IoScheduler::instance(); sched.setProfile(StorageProfile::Ssd);
        QVERIFY(sched.tryAdmit(1, JobPriority::Prefetch, 30 * MiB, kPhoto));
        QVERIFY(sched.tryAdmit(2, JobPriority::Foreground, 10 * MiB, kPhoto));
        QVERIFY(sched.tryAdmit(3, JobPriority::Thumbnail, 5 * MiB, kPhoto));
        QVERIFY(sched.tryAdmit(4, JobPriority::Foreground, 0, kPhoto));
        QCOMPARE(scope.more(res::Ledger::Transfer), 40 * MiB);
        QCOMPARE(scope.more(res::Ledger::WorkerScratch), 5 * MiB);
        QCOMPARE(sched.admittedBytes(), 45 * MiB);
        for (quint64 id = 1; id <= 4; ++id) sched.release(id);
        QCOMPARE(scope.ledger.snapshot().aggregate, scope.baseline);
    }
    void littleMemoryHoldsBackOnlyBackgroundWork() {
        LedgerScope scope(100 * MiB);
        auto& sched = IoScheduler::instance(); sched.setProfile(StorageProfile::Ssd);
        QSignalSpy throttled(&sched, &IoScheduler::admissionThrottled);
        const auto held = scope.hold(75 * MiB);
        QVERIFY(held);
        QVERIFY(!sched.tryAdmit(1, JobPriority::Prefetch, 1 * MiB, kPhoto));
        QCOMPARE(throttled.count(), 1);
        QVERIFY(sched.tryAdmit(2, JobPriority::Thumbnail, 1 * MiB, kPhoto));    // one at a time always goes on
        QVERIFY(!sched.tryAdmit(3, JobPriority::Thumbnail, 1 * MiB, kPhoto));
        QVERIFY(!sched.tryAdmit(4, JobPriority::Metadata, 1 * MiB, kPhoto));
        QCOMPARE(throttled.count(), 3);
        QVERIFY(sched.tryAdmit(5, JobPriority::Foreground, 200 * MiB, kPhoto)); // more than there is
        sched.release(5); sched.release(2);
        QVERIFY(sched.tryAdmit(6, JobPriority::Metadata, 1 * MiB, kPhoto));
        QCOMPARE(sched.activeJobCount(), 1);
    }
    void aJobThatWasHeldBackIsWoken_data() {
        QTest::addColumn<bool>("released"); QTest::newRow("memory released") << true; QTest::newRow("limit raised") << false;
    }
    void aJobThatWasHeldBackIsWoken() {
        QFETCH(bool, released);
        LedgerScope scope(100 * MiB);
        auto& sched = IoScheduler::instance(); sched.setProfile(StorageProfile::Ssd);
        auto held = scope.hold(75 * MiB);
        QVERIFY(!sched.tryAdmit(1, JobPriority::Prefetch, 1 * MiB, kPhoto));
        QSignalSpy available(&sched, &IoScheduler::admissionAvailable);
        QCoreApplication::processEvents();
        QCOMPARE(available.count(), 0);
        if (released) held.release(); else scope.limit(1024 * MiB);
        QTRY_COMPARE_WITH_TIMEOUT(available.count(), 1, 10000);
        QVERIFY(sched.tryAdmit(1, JobPriority::Prefetch, 1 * MiB, kPhoto));
        // Nobody waits any more: what the ledger says is no news.
        scope.hold(1 * MiB).release();
        QCoreApplication::processEvents(); QCoreApplication::processEvents();
        QCOMPARE(available.count(), 1);
    }
    // The memory comes free right after the ledger has refused a job on another thread, often before the scheduler has noted it.
    void noWakeUpIsLost() {
        LedgerScope scope(100 * MiB);
        auto& sched = IoScheduler::instance(); sched.setProfile(StorageProfile::Ssd);
        QSignalSpy available(&sched, &IoScheduler::admissionAvailable);
        const auto refusals = [&] { return scope.ledger.snapshot().ledgers[int(res::Ledger::Transfer)].refusals; };
        const auto ask = [&] { return sched.tryAdmit(1, JobPriority::Prefetch, 1 * MiB, kPhoto); };
        for (int i = 0; i < 100; ++i) {
            auto held = scope.hold(75 * MiB);
            const auto before = refusals();
            bool admitted = true;
            std::thread other([&] { admitted = ask(); });
            const QDeadlineTimer deadline(10000);
            while (refusals() == before && !deadline.hasExpired()) std::this_thread::yield();
            held.release();
            QCoreApplication::processEvents();
            other.join();
            QVERIFY(!admitted);
            QTRY_COMPARE_WITH_TIMEOUT(available.count(), 1, 10000);
            QVERIFY(ask());
            sched.release(1);
            QTRY_COMPARE_WITH_TIMEOUT(available.count(), 2, 10000);   // its own signal: in the next round it would hide a loss
            available.clear();
        }
    }
    void aLimitThatShrinksLetsRunningWorkFinish() {
        LedgerScope scope(1024 * MiB);
        auto& sched = IoScheduler::instance(); sched.setProfile(StorageProfile::Ssd);
        QVERIFY(sched.tryAdmit(1, JobPriority::Thumbnail, 20 * MiB, kPhoto));
        QVERIFY(sched.tryAdmit(2, JobPriority::Foreground, 20 * MiB, kPhoto));
        scope.limit(10 * MiB);
        QCOMPARE(sched.activeJobCount(), 2);
        QCOMPARE(scope.more(res::Ledger::WorkerScratch), 20 * MiB);
        QVERIFY(!sched.tryAdmit(3, JobPriority::Thumbnail, 1 * MiB, kPhoto));
        sched.release(1); sched.release(2);
        QCOMPARE(scope.ledger.snapshot().aggregate, scope.baseline);
        QVERIFY(sched.tryAdmit(3, JobPriority::Thumbnail, 1 * MiB, kPhoto));
    }
    void aContainerHoldsBackLookaheadThatCouldEndTheApp() {
        LedgerScope scope(1024 * MiB);
        auto& sched = IoScheduler::instance(); sched.setProfile(StorageProfile::Ssd);
        res::containerBytes = scope.baseline + 100 * MiB;
        QVERIFY(!sched.tryAdmit(1, JobPriority::Prefetch, 26 * MiB, kPhoto));   // a decode takes four times its picture
        QVERIFY(sched.tryAdmit(1, JobPriority::Prefetch, 25 * MiB, kPhoto));
        sched.release(1);
        QVERIFY(sched.tryAdmit(2, JobPriority::Foreground, 200 * MiB, kPhoto));
    }
    // Last: the process ledger stays shut down.
    void shutdownLetsRunningWorkEnd() {
        LedgerScope scope(1024 * MiB);
        auto& sched = IoScheduler::instance(); sched.setProfile(StorageProfile::Ssd);
        QVERIFY(sched.tryAdmit(1, JobPriority::Foreground, 20 * MiB, kPhoto));
        QVERIFY(sched.tryAdmit(2, JobPriority::Thumbnail, 1 * MiB, kPhoto));
        scope.ledger.shutdown();
        QVERIFY(!sched.tryAdmit(3, JobPriority::Thumbnail, 1 * MiB, kPhoto));
        sched.release(2);
        QVERIFY(!sched.tryAdmit(4, JobPriority::Foreground, 1 * MiB, kPhoto));
        sched.release(1);
        QCOMPARE(sched.activeJobCount(), 0);
        QCOMPARE(scope.ledger.snapshot().aggregate, scope.baseline);
    }
};

QTEST_MAIN(IoSchedulerTests)
#include "io_scheduler_tests.moc"

