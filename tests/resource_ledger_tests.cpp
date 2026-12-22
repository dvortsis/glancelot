// E1 (RESOURCE-LEDGER): acceptance tests from docs/contracts/RESOURCE-LEDGER.md, "Acceptance tests E1 must pass".
// Unit tests construct their own ResourceLedger (shutdown() is irreversible). The adoption tests use the process
// instance, as production does, and compare against a baseline snapshot taken at the start of each test.
#include "glancelot/resource_ledger.hpp"
#include "glancelot/display_manager.hpp"
#include "glancelot/thumbnail_service.hpp"
#include "canvas_texture_admission.hpp"
#include "decode_cache.hpp"
#include "resource_ledger_clock.hpp"
#include "resource_ledger_setup.hpp"

#include <QSignalSpy>
#include <QtTest>
#include <limits>
#include <memory>
#include <numeric>
#include <vector>

using namespace glancelot::resource;

namespace {
constexpr qint64 MiB = 1LL << 20;
Request req(OwnerId owner, Ledger ledger, qint64 bytes, Priority priority = Priority::Background, quint64 key = 0) {
    Request r;
    r.ledger = ledger; r.priority = priority; r.owner = owner; r.bytes = bytes; r.shareKey = key; r.tag = "test";
    return r;
}
LimitSources userCap(qint64 bytes) {
    LimitSources s;
    s.userCapBytes = bytes; s.safetyReserveBytes = 0;
    return s;
}
qint64 charged(const ResourceLedger& ledger, Ledger which) { return ledger.snapshot().ledgers[int(which)].charged; }
int live(const ResourceLedger& ledger) {
    int total = 0;
    for (const auto& l : ledger.snapshot().ledgers) total += l.live;
    return total;
}
QImage frame(int width, int height, QRgb colour) {
    QImage image(width, height, QImage::Format_RGBA8888);
    image.fill(colour);
    return image;
}
struct BudgetScope {
    qint64 saved = glancelot::DisplayManager::imageBudgetBytes();
    explicit BudgetScope(qint64 bytes) { glancelot::DisplayManager::setImageBudgetBytes(bytes); }
    ~BudgetScope() { glancelot::DisplayManager::setImageBudgetBytes(saved); }
};
// Runs what the ledger queued to itself (signals, reclaim passes, timer arming), and nothing else.
void flush(ResourceLedger& ledger) { QCoreApplication::sendPostedEvents(&ledger); }
// Time moves and timers fire only when the test says so.
struct ManualClock : CooldownClock {
    std::chrono::steady_clock::time_point time{std::chrono::hours(1)};
    struct Armed { int waitMs; std::function<void()> fire; };
    std::vector<Armed> armed;
    std::chrono::steady_clock::time_point now() const override { return time; }
    void singleShot(int waitMs, QObject*, std::function<void()> fire) override { armed.push_back({waitMs, std::move(fire)}); }
    void fireAfter(std::chrono::microseconds elapsed) {   // fires the only armed timer
        time += elapsed;
        const auto timer = std::exchange(armed, {});
        QCOMPARE(timer.size(), std::size_t(1));
        timer.front().fire();
    }
};
struct ClockScope {
    std::shared_ptr<ManualClock> clock = std::make_shared<ManualClock>();
    ClockScope() { setCooldownClockForTests(clock); }
    ~ClockScope() { setCooldownClockForTests({}); }
};
struct FakeOutput : glancelot::IPresentationWindow {
    void setScreen(QScreen*) override {}
    void setGeometry(const QRect&) override {}
    void show() override {}
    void hide() override {}
    void deleteLater() override {}
    void setComparisonMode(bool) override {}
    void setPrimaryImage(const QImage&) override {}
    void setSecondaryImage(const QImage&) override {}
    void setFitMode(const QString&) override {}
    QVariantMap viewportState() const override { return {}; }
    void restoreViewport(const QVariantMap&) override {}
    void viewportCommand(const QString&) override {}
    QString outputColorStatus() const override { return {}; }
    qint64 colorResourceBytes() const override { return 16 * MiB; }
    QQuickWindow* quickWindow() override { return nullptr; }
};
struct OutputFactoryScope {
    OutputFactoryScope() {
        glancelot::DisplayManager::setPresentationWindowFactory([](glancelot::DisplayManager*) { return std::make_unique<FakeOutput>(); });
    }
    ~OutputFactoryScope() { glancelot::DisplayManager::setPresentationWindowFactory(nullptr); }
};
// A pane or service that captured `this` in its reclaimer. The call count outlives it.
struct ReclaimingService {
    ResourceLedger& ledger;
    OwnerId owner;
    quint64 token;
    ReclaimingService(ResourceLedger& l, ResourceLedger::ReclaimTier tier, int& calls)
        : ledger(l), owner(l.registerOwner("service")), token(l.addReclaimer(tier, owner, [&calls](qint64) { ++calls; return qint64(0); })) {}
    ~ReclaimingService() { ledger.removeReclaimer(token); ledger.unregisterOwner(owner); }
};
} // namespace

class ResourceLedgerTests : public QObject {
    Q_OBJECT
private slots:
    void refusalPrecedenceChangesNothing() {
        ResourceLedger ledger;
        const auto owner = ledger.registerOwner("owner");
        QVERIFY(owner);
        QCOMPARE(ledger.tryReserve(req(OwnerId{999}, Ledger::CpuPixels, 1)).refusal(), Refusal::InvalidRequest);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::CpuPixels, -1)).refusal(), Refusal::InvalidRequest);
        ledger.setLimitSources(userCap(100));
        ledger.setLedgerCeiling(Ledger::CpuPixels, 50);
        ledger.setOwnerQuota(owner, Ledger::CpuPixels, 10);
        const auto before = ledger.snapshot();
        // Quota, then ceiling, then aggregate: the first failure wins.
        auto refused = ledger.tryReserve(req(owner, Ledger::CpuPixels, 200, Priority::Foreground));
        QVERIFY(!refused);
        QCOMPARE(refused.refusal(), Refusal::OwnerQuota);
        ledger.setOwnerQuota(owner, Ledger::CpuPixels, kUnknown);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::CpuPixels, 200, Priority::Foreground)).refusal(), Refusal::LedgerCeiling);
        ledger.setLedgerCeiling(Ledger::CpuPixels, kUnknown);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::CpuPixels, 200, Priority::Foreground)).refusal(), Refusal::AggregateLimit);
        const auto after = ledger.snapshot();
        QCOMPARE(after.aggregate, before.aggregate);
        QCOMPARE(after.ledgers[int(Ledger::CpuPixels)].charged, 0);
        QCOMPARE(after.ledgers[int(Ledger::CpuPixels)].live, 0);
        QCOMPARE(after.ledgers[int(Ledger::CpuPixels)].refusals, quint64(3));
        QCOMPARE(ledger.ownerBytes(owner, Ledger::CpuPixels), 0);
        ledger.shutdown();
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::CpuPixels, 1)).refusal(), Refusal::ShuttingDown);
        QCOMPARE(ledger.tryReserve(req(OwnerId{999}, Ledger::CpuPixels, 1)).refusal(), Refusal::InvalidRequest);
    }
    void overflowAndNegativeSizesAreInvalid() {
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(std::numeric_limits<qint64>::max()));
        const auto owner = ledger.registerOwner("owner");
        auto one = ledger.tryReserve(req(owner, Ledger::Transfer, 1, Priority::Foreground));
        QVERIFY(one);
        auto huge = ledger.tryReserve(req(owner, Ledger::Transfer, std::numeric_limits<qint64>::max(), Priority::Foreground));
        QCOMPARE(huge.refusal(), Refusal::InvalidRequest);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::Transfer, std::numeric_limits<qint64>::min())).refusal(), Refusal::InvalidRequest);
        QCOMPARE(charged(ledger, Ledger::Transfer), 1);
    }
    void commitShrinkReturnsTheDifference() {
        ResourceLedger ledger;
        const auto owner = ledger.registerOwner("owner");
        auto r = ledger.tryReserve(req(owner, Ledger::CpuPixels, 100));
        QVERIFY(r && !r.owned());
        QVERIFY(!r.commit(101));   // growing needs a new reservation
        QVERIFY(r.commit(60));
        QVERIFY(r.owned());
        QCOMPARE(r.bytes(), 60);
        QCOMPARE(r.charged(), 60);
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 60);
        QCOMPARE(ledger.ownerBytes(owner, Ledger::CpuPixels), 60);
        QVERIFY(!r.commit(10));    // already owned: no change
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 60);
    }
    void commitWithShareKeyPublishesAndCommitOntoAKeyShares() {
        ResourceLedger ledger;
        const auto a = ledger.registerOwner("a"), b = ledger.registerOwner("b");
        auto first = ledger.tryReserve(req(a, Ledger::CpuPixels, 100));
        QVERIFY(first.commit(100, 42));
        auto later = ledger.tryReserve(req(b, Ledger::CpuPixels, 100, Priority::Visible, 42));
        QVERIFY(later && later.owned());
        QCOMPARE(later.charged(), 0);
        QCOMPARE(later.bytes(), 100);
        QCOMPARE(ledger.ownerBytes(b, Ledger::CpuPixels), 100);   // the owner view counts the share
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 100);        // physical: once
        auto racer = ledger.tryReserve(req(b, Ledger::CpuPixels, 100));
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 200);
        QVERIFY(racer.commit(100, 42));                          // the buffer already exists: becomes a share
        QCOMPARE(racer.charged(), 0);
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 100);
        QCOMPARE(ledger.ownerBytes(b, Ledger::CpuPixels), 100);   // deduplicated per owner
    }
    void releaseHappensExactlyOnce() {
        ResourceLedger ledger;
        const auto owner = ledger.registerOwner("owner");
        {
            auto r = ledger.tryReserve(req(owner, Ledger::WorkerScratch, 10));
            r.release(); r.release();
            QCOMPARE(charged(ledger, Ledger::WorkerScratch), 0);
            QCOMPARE(live(ledger), 0);
        }
        auto a = ledger.tryReserve(req(owner, Ledger::WorkerScratch, 10));
        auto b = ledger.tryReserve(req(owner, Ledger::WorkerScratch, 20));
        a = std::move(b);   // releases a's 10 first
        QCOMPARE(charged(ledger, Ledger::WorkerScratch), 20);
        Reservation moved(std::move(a));
        QVERIFY(!a);
        a.release();        // a moved-from handle releases nothing
        QCOMPARE(charged(ledger, Ledger::WorkerScratch), 20);
        { Reservation scoped = std::move(moved); }
        QCOMPARE(charged(ledger, Ledger::WorkerScratch), 0);
        QCOMPARE(ledger.snapshot().ledgers[int(Ledger::WorkerScratch)].live, 0);
        QCOMPARE(ledger.ownerBytes(owner, Ledger::WorkerScratch), 0);
    }
    void liveReservationsAreBounded() {
        ResourceLedger ledger;
        const auto owner = ledger.registerOwner("owner");
        std::vector<Reservation> held;
        held.reserve(kMaxLiveReservations);
        for (int i = 0; i < kMaxLiveReservations; ++i) held.push_back(ledger.tryReserve(req(owner, Ledger::Thumbnails, 1)));
        QVERIFY(held.back());
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::Thumbnails, 1)).refusal(), Refusal::TooManyReservations);
        held.pop_back();
        QVERIFY(ledger.tryReserve(req(owner, Ledger::Thumbnails, 1)));
        held.clear();
        QCOMPARE(live(ledger), 0);
    }
    void shareChargesOnceAndTheChargeMigrates() {
        ResourceLedger ledger;
        const auto cache = ledger.registerOwner("decoded-cache"), controller = ledger.registerOwner("controller");
        auto cached = ledger.tryReserve(req(cache, Ledger::RetainedCache, 100, Priority::Speculative, 7));
        QCOMPARE(charged(ledger, Ledger::RetainedCache), 100);
        const auto aggregate = ledger.snapshot().aggregate;
        // The current image shares the cached buffer: charged once, to the most essential holder.
        auto current = ledger.tryReserve(req(controller, Ledger::CpuPixels, 100, Priority::Foreground, 7));
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 100);
        QCOMPARE(charged(ledger, Ledger::RetainedCache), 0);
        QCOMPARE(ledger.snapshot().aggregate, aggregate);
        QCOMPARE(current.charged(), 100);
        QCOMPARE(cached.charged(), 0);
        current.release();   // the charge moves back under the same lock: totals never dip and double
        QCOMPARE(charged(ledger, Ledger::RetainedCache), 100);
        QCOMPARE(ledger.snapshot().aggregate, aggregate);
        QCOMPARE(ledger.snapshot().highWater, aggregate);
        cached.release();
        QCOMPARE(ledger.snapshot().aggregate, 0);
    }
    void ownerViewIsDeduplicatedPerOwner() {
        ResourceLedger ledger;
        const auto owner = ledger.registerOwner("presentation");
        ledger.setOwnerQuota(owner, Ledger::CpuPixels, 100);
        auto current = ledger.tryReserve(req(owner, Ledger::CpuPixels, 100, Priority::Foreground, 9));
        auto previous = ledger.tryReserve(req(owner, Ledger::CpuPixels, 100, Priority::Background, 9));
        auto reference = ledger.tryReserve(req(owner, Ledger::CpuPixels, 100, Priority::Visible, 9));
        QVERIFY(previous && reference);   // the same buffer fits the quota once
        QCOMPARE(ledger.ownerBytes(owner, Ledger::CpuPixels), 100);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::CpuPixels, 1, Priority::Foreground, 10)).refusal(), Refusal::OwnerQuota);
        current.release(); previous.release();
        QCOMPARE(ledger.ownerBytes(owner, Ledger::CpuPixels), 100);
        reference.release();
        QCOMPARE(ledger.ownerBytes(owner, Ledger::CpuPixels), 0);
    }
    void effectiveLimitCombinesKnownSources() {
        const qint64 user = 3000 * MiB, os = 2000 * MiB, cgroup = 1000 * MiB;
        for (int mask = 0; mask < 8; ++mask) {
            LimitSources s;
            s.userCapBytes = (mask & 1) ? user : kUnknown;
            s.osHeadroomBytes = (mask & 2) ? os : kUnknown;
            s.cgroupLimitBytes = (mask & 4) ? cgroup : kUnknown;
            s.overheadBytes = 100 * MiB;
            qint64 base = kDefaultFallbackBytes;
            if (mask) {
                base = std::numeric_limits<qint64>::max();
                if (mask & 1) base = std::min(base, user);
                if (mask & 2) base = std::min(base, os);
                if (mask & 4) base = std::min(base, cgroup);
            }
            QCOMPARE(effectiveLimit(s), base - 100 * MiB - kDefaultSafetyReserveBytes);
        }
        LimitSources tiny;
        tiny.cgroupLimitBytes = 10 * MiB;
        QCOMPARE(effectiveLimit(tiny), 0);   // floored at zero
        LimitSources zero;
        zero.userCapBytes = 0;
        QCOMPARE(effectiveLimit(zero), 0);   // a known zero is not unknown
        QCOMPARE(effectiveLimit(LimitSources{}), kMaxForegroundHeadroomBytes);
    }
    void foregroundHeadroomIsKeptFree_data() {
        QTest::addColumn<qint64>("limit");
        QTest::addColumn<qint64>("headroom");
        QTest::newRow("above twice the cap") << 4 * kMaxForegroundHeadroomBytes << kMaxForegroundHeadroomBytes;
        QTest::newRow("below twice the cap") << kMaxForegroundHeadroomBytes << kMaxForegroundHeadroomBytes / 2;
    }
    void foregroundHeadroomIsKeptFree() {
        QFETCH(qint64, limit);
        QFETCH(qint64, headroom);
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(limit));
        Thresholds noCooldown; noCooldown.cooldownMs = 0;   // reaching 100 % below raises pressure; let it fall at once
        ledger.setThresholds(noCooldown);
        const auto owner = ledger.registerOwner("owner");
        const qint64 room = limit - headroom;
        auto background = ledger.tryReserve(req(owner, Ledger::Transfer, room, Priority::Background));
        QVERIFY(background);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::Transfer, 1, Priority::Visible)).refusal(), Refusal::AggregateLimit);
        auto foreground = ledger.tryReserve(req(owner, Ledger::Transfer, headroom, Priority::Foreground));
        QVERIFY(foreground);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::Transfer, 1, Priority::Foreground)).refusal(), Refusal::AggregateLimit);
        foreground.release(); background.release();
        ledger.setForegroundHeadroom(headroom * 2);   // a profile may lower it, never raise it
        QVERIFY(ledger.tryReserve(req(owner, Ledger::Transfer, room, Priority::Background)));
        ledger.setForegroundHeadroom(0);
        QVERIFY(ledger.tryReserve(req(owner, Ledger::Transfer, limit, Priority::Background)));
    }
    void largestDecodeFitsWithEverySourceUnknown() {
        ResourceLedger ledger;
        QCOMPARE(ledger.snapshot().effectiveLimit, kMaxForegroundHeadroomBytes);
        const auto owner = ledger.registerOwner("controller");
        const qint64 pixels = 256 * MiB;
        auto source = ledger.tryReserve(req(owner, Ledger::WorkerScratch, pixels, Priority::Foreground));
        auto converted = ledger.tryReserve(req(owner, Ledger::WorkerScratch, pixels, Priority::Foreground));
        auto transfer = ledger.tryReserve(req(owner, Ledger::Transfer, pixels, Priority::Foreground));
        auto copy = ledger.tryReserve(req(owner, Ledger::CpuPixels, pixels, Priority::Foreground));
        QVERIFY(source && converted && transfer && copy);
        QCOMPARE(ledger.snapshot().aggregate, 4 * pixels);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::CpuPixels, 1, Priority::Foreground)).refusal(), Refusal::AggregateLimit);
    }
    void migrationOverACeilingRefusesNothingAndStartsReclaim() {
        ResourceLedger ledger;
        const auto cache = ledger.registerOwner("decoded-cache"), controller = ledger.registerOwner("controller");
        auto cached = ledger.tryReserve(req(cache, Ledger::RetainedCache, 100, Priority::Speculative, 5));
        auto current = ledger.tryReserve(req(controller, Ledger::CpuPixels, 100, Priority::Foreground, 5));
        ledger.setLedgerCeiling(Ledger::RetainedCache, 50);   // charged 0 there: the current image pays
        QSignalSpy pressure(&ledger, &ResourceLedger::pressureChanged);
        qint64 asked = 0;
        int calls = 0;
        ledger.addReclaimer(ResourceLedger::ReclaimTier::Speculative, cache, [&](qint64 target) {
            ++calls; asked = target; const auto freed = cached.bytes(); cached.release(); return freed;
        });
        current.release();   // the charge moves to RetainedCache, over its ceiling: allowed, nothing refused
        QVERIFY(cached);
        QCOMPARE(charged(ledger, Ledger::RetainedCache), 100);
        QCOMPARE(calls, 0);  // reclaim runs later, on the ledger's thread, outside the lock
        QTRY_COMPARE_WITH_TIMEOUT(calls, 1, 10000);
        QCOMPARE(asked, 50);
        QCOMPARE(charged(ledger, Ledger::RetainedCache), 0);
        QCOMPARE(pressure.count(), 0);
    }
    void retiredOwnerRefusesAndGoesAfterItsLastRelease() {
        ResourceLedger ledger;
        std::vector<OwnerId> owners;
        for (int i = 0; i < kMaxOwners; ++i) owners.push_back(ledger.registerOwner(QStringLiteral("o%1").arg(i)));
        QVERIFY(owners.back());
        QVERIFY(!ledger.registerOwner("one too many"));
        QCOMPARE(ledger.tryReserve(req(OwnerId{}, Ledger::CpuPixels, 1)).refusal(), Refusal::InvalidRequest);
        auto late = ledger.tryReserve(req(owners[0], Ledger::Transfer, 10));
        ledger.unregisterOwner(owners[0]);
        QCOMPARE(ledger.tryReserve(req(owners[0], Ledger::Transfer, 1)).refusal(), Refusal::InvalidRequest);
        QVERIFY(!ledger.registerOwner("still full"));   // the retired owner stays until its last handle releases
        late.release();
        const auto replacement = ledger.registerOwner("replacement");
        QVERIFY(replacement);
        QVERIFY(!(replacement == owners[0]));
        QCOMPARE(charged(ledger, Ledger::Transfer), 0);
    }
    void pressureRisesAtOnceAndFallsOnlyBelowRecoverAfterCooldown() {
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(1000));
        ledger.setForegroundHeadroom(0);
        Thresholds t; t.cooldownMs = 60 * 60 * 1000;
        ledger.setThresholds(t);
        QSignalSpy spy(&ledger, &ResourceLedger::pressureChanged);
        const auto owner = ledger.registerOwner("owner");
        auto base = ledger.tryReserve(req(owner, Ledger::Transfer, 600, Priority::Foreground));
        auto bump = ledger.tryReserve(req(owner, Ledger::Transfer, 250, Priority::Foreground));   // 85 %
        QCOMPARE(ledger.snapshot().pressure, Pressure::Elevated);
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 10000);
        QCOMPARE(spy.at(0).at(0).value<Pressure>(), Pressure::Elevated);
        auto spike = ledger.tryReserve(req(owner, Ledger::Transfer, 110, Priority::Foreground));     // 96 %
        QCOMPARE(ledger.snapshot().pressure, Pressure::Critical);
        spike.release();   // 85 %: no fall above recoverAt
        QCOMPARE(ledger.snapshot().pressure, Pressure::Critical);
        bump.release();    // 60 %, below recoverAt, but inside the cooldown
        QCOMPARE(ledger.snapshot().pressure, Pressure::Critical);
        t.cooldownMs = 50;
        ledger.setThresholds(t);
        QTRY_COMPARE_WITH_TIMEOUT(ledger.snapshot().pressure, Pressure::Normal, 10000);
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 3, 10000);
        QCOMPARE(spy.last().at(0).value<Pressure>(), Pressure::Normal);
        // An external signal raises it; it falls when the signal clears and the aggregate is low.
        ledger.notifyExternalPressure(Pressure::Critical);
        QCOMPARE(ledger.snapshot().pressure, Pressure::Critical);
        ledger.notifyExternalPressure(Pressure::Normal);
        QTRY_COMPARE_WITH_TIMEOUT(ledger.snapshot().pressure, Pressure::Normal, 10000);
    }
    void pressureHoldsAboveRecoverWithNoCooldownLeft() {
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(1000));
        ledger.setForegroundHeadroom(0);
        Thresholds t; t.cooldownMs = 0;   // so only recoverAt can hold the level
        ledger.setThresholds(t);
        const auto owner = ledger.registerOwner("owner");
        auto base = ledger.tryReserve(req(owner, Ledger::Transfer, 600, Priority::Foreground));
        auto middle = ledger.tryReserve(req(owner, Ledger::Transfer, 100, Priority::Foreground));
        auto top = ledger.tryReserve(req(owner, Ledger::Transfer, 150, Priority::Foreground));   // 85 %
        QCOMPARE(ledger.snapshot().pressure, Pressure::Elevated);
        top.release();      // 70 %: below reclaimAt, above recoverAt
        QCOMPARE(ledger.snapshot().pressure, Pressure::Elevated);
        middle.release();   // 60 %
        QCOMPARE(ledger.snapshot().pressure, Pressure::Normal);
    }
    void aTimerThatFiresEarlyIsArmedAgain() {
        using namespace std::chrono_literals;
        ClockScope scope;
        auto& clock = *scope.clock;
        ResourceLedger ledger;   // the default 2000 ms cooldown
        QSignalSpy spy(&ledger, &ResourceLedger::pressureChanged);
        for (int cycle = 1; cycle <= 2; ++cycle) {   // the second cycle: an early fire leaves nothing behind
            ledger.notifyExternalPressure(Pressure::Critical);
            ledger.notifyExternalPressure(Pressure::Normal);
            flush(ledger);
            QCOMPARE(clock.armed.size(), std::size_t(1));
            QCOMPARE(clock.armed.front().waitMs, 2000);
            clock.fireAfter(1995ms);                 // 5 ms early
            QCOMPARE(ledger.snapshot().pressure, Pressure::Critical);
            flush(ledger);
            QCOMPARE(clock.armed.size(), std::size_t(1));   // one timer, for the remainder
            QCOMPARE(clock.armed.front().waitMs, 5);
            clock.fireAfter(4700us);                 // 0.3 ms early
            flush(ledger);
            QCOMPARE(clock.armed.size(), std::size_t(1));
            QCOMPARE(clock.armed.front().waitMs, 1);        // never 0: it can't spin
            QCOMPARE(ledger.snapshot().pressure, Pressure::Critical);
            clock.fireAfter(300us);
            QCOMPARE(ledger.snapshot().pressure, Pressure::Normal);
            flush(ledger);
            QVERIFY(clock.armed.empty());
            QCOMPARE(spy.count(), 2 * cycle);
        }
    }
    void pressureShedsByPriority() {
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(1000));
        ledger.setForegroundHeadroom(0);
        const auto owner = ledger.registerOwner("owner");
        auto held = ledger.tryReserve(req(owner, Ledger::CpuPixels, 850, Priority::Foreground));
        QCOMPARE(ledger.snapshot().pressure, Pressure::Elevated);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::Thumbnails, 1, Priority::Speculative)).refusal(), Refusal::PressureShed);
        QVERIFY(ledger.tryReserve(req(owner, Ledger::Thumbnails, 1, Priority::Background)));
        ledger.notifyExternalPressure(Pressure::Critical);
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::Thumbnails, 1, Priority::Background)).refusal(), Refusal::PressureShed);
        QVERIFY(ledger.tryReserve(req(owner, Ledger::Thumbnails, 1, Priority::Visible)));
        QVERIFY(ledger.tryReserve(req(owner, Ledger::Transfer, 150, Priority::Foreground)));   // ignores pressure
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::Transfer, 151, Priority::Foreground)).refusal(), Refusal::AggregateLimit);
        // Outside the aggregate, pressure does not apply.
        QVERIFY(ledger.tryReserve(req(owner, Ledger::GpuTextures, 5000, Priority::Speculative)));
    }
    void reclaimersRunOutsideTheLockInTierOrder() {
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(1000));
        ledger.setForegroundHeadroom(0);
        const auto owner = ledger.registerOwner("owner");
        std::vector<Reservation> speculative, hidden;
        for (int i = 0; i < 2; ++i) speculative.push_back(ledger.tryReserve(req(owner, Ledger::RetainedCache, 100, Priority::Speculative)));
        for (int i = 0; i < 4; ++i) hidden.push_back(ledger.tryReserve(req(owner, Ledger::Thumbnails, 100, Priority::Background)));
        auto current = ledger.tryReserve(req(owner, Ledger::CpuPixels, 200, Priority::Foreground));
        QStringList order;
        Refusal fromReclaimer = Refusal::None;
        const auto drain = [&](std::vector<Reservation>& pool, const QString& name, qint64 target) {
            order << name;
            (void)ledger.snapshot();   // takes the ledger lock: deadlocks if the reclaimer ran under it
            fromReclaimer = ledger.tryReserve(req(owner, Ledger::Transfer, 1, Priority::Foreground)).refusal();
            qint64 freed = 0;
            while (!pool.empty() && freed < target) { freed += pool.back().bytes(); pool.back().release(); pool.pop_back(); }
            return freed;
        };
        ledger.addReclaimer(ResourceLedger::ReclaimTier::Background, owner, [&](qint64 t) { return drain(hidden, "background", t); });
        ledger.addReclaimer(ResourceLedger::ReclaimTier::Hidden, owner, [&](qint64 t) { return drain(hidden, "hidden", t); });
        const auto quality = ledger.addReclaimer(ResourceLedger::ReclaimTier::Quality, owner, [&](qint64) { order << "quality"; return qint64(0); });
        ledger.addReclaimer(ResourceLedger::ReclaimTier::Speculative, owner, [&](qint64 t) { return drain(speculative, "speculative", t); });
        ledger.removeReclaimer(quality);
        auto spike = ledger.tryReserve(req(owner, Ledger::CpuPixels, 100, Priority::Foreground));   // 900, Elevated
        QVERIFY(spike);
        QTRY_VERIFY_WITH_TIMEOUT(!order.isEmpty() && ledger.snapshot().aggregate <= 650, 10000);
        QCOMPARE(order.first(), QStringLiteral("speculative"));
        QCOMPARE(order.size(), 2);   // 900 - 650 = 250: both cached frames (200), then one hidden thumbnail
        QCOMPARE(order.at(1), QStringLiteral("hidden"));
        QCOMPARE(fromReclaimer, Refusal::InvalidRequest);   // a reclaimer that reserves is rejected
        QVERIFY(current);            // the current image is never reclaimed
    }
    // Nothing below frees memory, so every pass has a target and reaches the last tier.
    void aReclaimerRemovedDuringAPassIsNotCalled() {
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(1000));
        const auto owner = ledger.registerOwner("owner");
        using Tier = ResourceLedger::ReclaimTier;
        int serviceCalls = 0, removedCalls = 0, selfCalls = 0, unregisteredCalls = 0, lastCalls = 0;
        auto service = std::make_unique<ReclaimingService>(ledger, Tier::Hidden, serviceCalls);
        const auto removed = ledger.addReclaimer(Tier::Hidden, owner, [&](qint64) { ++removedCalls; return qint64(0); });
        const auto other = ledger.registerOwner("other");
        ledger.addReclaimer(Tier::Hidden, other, [&](qint64) { ++unregisteredCalls; return qint64(0); });
        quint64 self = 0;
        self = ledger.addReclaimer(Tier::Speculative, owner, [&](qint64) {
            ++selfCalls;
            ledger.removeReclaimer(self);      // itself, while it runs
            ledger.removeReclaimer(removed);   // a later one
            service.reset();                   // a later one's owner is destroyed
            ledger.unregisterOwner(other);     // retiring an owner drops its reclaimers
            return qint64(0);
        });
        ledger.addReclaimer(Tier::Quality, owner, [&](qint64) { ++lastCalls; return qint64(0); });
        auto held = ledger.tryReserve(req(owner, Ledger::CpuPixels, 850, Priority::Foreground));   // Elevated
        flush(ledger);
        QCOMPARE(lastCalls, 1);   // the pass went on past the removed ones
        QCOMPARE(selfCalls, 1);
        QCOMPARE(removedCalls, 0);
        QCOMPARE(serviceCalls, 0);
        QCOMPARE(unregisteredCalls, 0);
        ledger.notifyExternalPressure(Pressure::Critical);   // the next rise
        flush(ledger);
        QCOMPARE(lastCalls, 2);
        QCOMPARE(selfCalls, 1);
    }
    void aReclaimerMayDestroyTheLedger() {
        auto ledger = std::make_unique<ResourceLedger>();
        ledger->setLimitSources(userCap(1000));
        const auto owner = ledger->registerOwner("owner");
        int calls = 0, later = 0;
        auto held = ledger->tryReserve(req(owner, Ledger::CpuPixels, 850, Priority::Foreground));
        ledger->addReclaimer(ResourceLedger::ReclaimTier::Speculative, owner, [&](qint64) { ++calls; ledger.reset(); return qint64(0); });
        ledger->addReclaimer(ResourceLedger::ReclaimTier::Hidden, owner, [&](qint64) { ++later; return qint64(0); });
        QTRY_COMPARE_WITH_TIMEOUT(calls, 1, 10000);
        QVERIFY(!ledger);
        QCOMPARE(later, 0);
        QVERIFY(held);   // the handle still outlives it
    }
    void aRemovedReclaimerIsDestroyedOutsideTheLock() {
        ResourceLedger ledger;
        const auto owner = ledger.registerOwner("owner"), other = ledger.registerOwner("other");
        const auto add = [&](OwnerId by) {   // the closure's destructor releases a reservation: deadlocks under the lock
            auto held = std::make_shared<Reservation>(ledger.tryReserve(req(owner, Ledger::CpuPixels, 10)));
            return ledger.addReclaimer(ResourceLedger::ReclaimTier::Speculative, by, [held](qint64) { return qint64(0); });
        };
        const auto token = add(owner);
        add(other);
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 20);
        ledger.removeReclaimer(token);
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 10);
        ledger.unregisterOwner(other);
        QCOMPARE(charged(ledger, Ledger::CpuPixels), 0);
    }
    void aggregateRoomWakesEveryLedgerItRefused() {
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(1000));
        ledger.setForegroundHeadroom(0);
        const auto owner = ledger.registerOwner("owner");
        QSignalSpy spy(&ledger, &ResourceLedger::capacityAvailable);
        const auto woken = [&] {   // the ledgers signalled since the last call
            flush(ledger);
            QList<Ledger> result;
            for (const auto& call : std::exchange(static_cast<QList<QList<QVariant>>&>(spy), {})) result << call.at(0).value<Ledger>();
            return result;
        };
        const auto refuse = [&] { return ledger.tryReserve(req(owner, Ledger::Thumbnails, 500, Priority::Visible)).refusal(); };
        auto cached = ledger.tryReserve(req(owner, Ledger::RetainedCache, 300, Priority::Foreground, 3));
        auto current = ledger.tryReserve(req(owner, Ledger::CpuPixels, 300, Priority::Foreground, 3));
        auto transfer = ledger.tryReserve(req(owner, Ledger::Transfer, 400, Priority::Foreground));
        QCOMPARE(refuse(), Refusal::AggregateLimit);
        QCOMPARE(woken(), QList<Ledger>{});
        current.release();    // only moves the charge: no room, so no wake for the refused ledger
        QCOMPARE(woken(), QList<Ledger>{Ledger::CpuPixels});
        transfer.release();   // room that Thumbnails was refused
        QCOMPARE(woken(), (QList<Ledger>{Ledger::Transfer, Ledger::Thumbnails}));
        transfer = ledger.tryReserve(req(owner, Ledger::Transfer, 400, Priority::Foreground));
        transfer.release();   // nobody was refused since the last wake
        QCOMPARE(woken(), QList<Ledger>{Ledger::Transfer});
        transfer = ledger.tryReserve(req(owner, Ledger::Transfer, 400, Priority::Foreground));
        QCOMPARE(refuse(), Refusal::AggregateLimit);
        QVERIFY(transfer.commit(100));   // a commit that shrinks frees room too
        QCOMPARE(woken(), (QList<Ledger>{Ledger::Transfer, Ledger::Thumbnails}));
        ledger.setForegroundHeadroom(500);
        QCOMPARE(refuse(), Refusal::AggregateLimit);
        ledger.setForegroundHeadroom(0);
        QCOMPARE(woken(), QList<Ledger>{Ledger::Thumbnails});
    }
    void shadowAdmitsAndCountsWhatWouldBeRefused() {
        ResourceLedger ledger;
        ledger.setEnforcement(Enforcement::Shadow);
        ledger.setLimitSources(userCap(100));
        const auto owner = ledger.registerOwner("owner");
        ledger.setOwnerQuota(owner, Ledger::CpuPixels, 10);
        auto over = ledger.tryReserve(req(owner, Ledger::CpuPixels, 500, Priority::Foreground));
        QVERIFY(over);
        const auto snap = ledger.snapshot();
        QCOMPARE(snap.ledgers[int(Ledger::CpuPixels)].wouldRefuse, quint64(1));
        QCOMPARE(snap.ledgers[int(Ledger::CpuPixels)].refusals, quint64(0));
        QCOMPARE(snap.ledgers[int(Ledger::CpuPixels)].charged, 500);
        QCOMPARE(ledger.tryReserve(req(OwnerId{77}, Ledger::CpuPixels, 1)).refusal(), Refusal::InvalidRequest);
    }
    void shutdownRefusesNewWorkAndInFlightWorkReleases() {
        ResourceLedger ledger;
        const auto owner = ledger.registerOwner("io");
        auto inFlight = ledger.tryReserve(req(owner, Ledger::Transfer, 64, Priority::Foreground));
        auto worker = std::make_unique<Reservation>(ledger.tryReserve(req(owner, Ledger::WorkerScratch, 128, Priority::Foreground)));
        ledger.shutdown();
        QCOMPARE(ledger.tryReserve(req(owner, Ledger::Transfer, 1, Priority::Foreground)).refusal(), Refusal::ShuttingDown);
        QVERIFY(inFlight.commit(64));
        inFlight.release();
        worker.reset();
        QCOMPARE(live(ledger), 0);
        QCOMPARE(ledger.snapshot().aggregate, 0);
    }
    void handlesMayOutliveTheirLedger() {
        Reservation survivor;
        {
            ResourceLedger ledger;
            const auto owner = ledger.registerOwner("late");
            survivor = ledger.tryReserve(req(owner, Ledger::Transfer, 10));
            QVERIFY(survivor);
        }
        QVERIFY(survivor);
        survivor.release();
        QVERIFY(!survivor);
    }
    void reservationsAreThreadSafe() {
        ResourceLedger ledger;
        ledger.setLimitSources(userCap(1LL << 40));
        const auto owner = ledger.registerOwner("threads");
        std::vector<std::unique_ptr<QThread>> threads;
        for (int t = 0; t < 4; ++t) {
            threads.emplace_back(QThread::create([&ledger, owner, t] {
                for (int i = 0; i < 2000; ++i) {
                    auto r = ledger.tryReserve(req(owner, Ledger(quint8(t % 3)), 1 + i % 17, Priority::Foreground, (i % 5) ? 0 : quint64(1 + i % 3)));
                    if (i % 2) { Reservation moved = std::move(r); }
                }
            }));
            threads.back()->start();
        }
        for (auto& thread : threads) QVERIFY(thread->wait(30000));
        QCOMPARE(live(ledger), 0);
        QCOMPARE(ledger.snapshot().aggregate, 0);
        QCOMPARE(ledger.ownerBytes(owner, Ledger::CpuPixels), 0);
    }

    // ---- Adoption: DisplayManager (owner "presentation") and CanvasTextureAdmission (one owner per canvas group) ----
    void presentationSlotsAreChargedOnceAndMatchTheLegacyCount() {
        auto& ledger = ResourceLedger::instance();
        const auto baseline = ledger.snapshot();
        {
            glancelot::DisplayManager dm;
            const auto p1 = frame(64, 64, 0xff112233), p2 = frame(64, 32, 0xff445566);
            const qint64 one = p1.sizeInBytes(), half = p2.sizeInBytes();
            dm.updateImage("p1", p1, 1);
            QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline.ledgers[int(Ledger::CpuPixels)].charged, one);
            QCOMPARE(dm.retainedImageBytes(), one);
            QVERIFY(dm.setReferenceImage("p1", p1, 1));   // the reference shares the current buffer
            QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline.ledgers[int(Ledger::CpuPixels)].charged, one);
            QCOMPARE(dm.retainedImageBytes(), one);
            dm.updateImage("p2", p2, 2);
            QCOMPARE(dm.retainedImageBytes(), one + half);
            QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline.ledgers[int(Ledger::CpuPixels)].charged, one + half);
            dm.clearReferenceImage();
            QCOMPARE(dm.retainedImageBytes(), half);
            dm.releaseCachedImages();
            QCOMPARE(dm.retainedImageBytes(), half);
        }
        const auto after = ledger.snapshot();
        QCOMPARE(after.ledgers[int(Ledger::CpuPixels)].charged, baseline.ledgers[int(Ledger::CpuPixels)].charged);
        QCOMPARE(after.ledgers[int(Ledger::CpuPixels)].live, baseline.ledgers[int(Ledger::CpuPixels)].live);
    }
    void referenceAdmissionRefusesAtExactlyTheSameBudget() {
        auto& ledger = ResourceLedger::instance();
        const auto baseline = charged(ledger, Ledger::CpuPixels);
        const auto p1 = frame(64, 64, 0xff010203), p2 = frame(64, 64, 0xff040506);
        const qint64 one = p1.sizeInBytes();
        {
            BudgetScope budget(2 * one - 1);
            glancelot::DisplayManager dm;
            dm.updateImage("p1", p1, 1);
            QVERIFY(!dm.setReferenceImage("p2", p2, 1));   // refused, nothing changes
            QCOMPARE(dm.retainedImageBytes(), one);
            QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline, one);
        }
        {
            BudgetScope budget(2 * one);
            glancelot::DisplayManager dm;
            dm.updateImage("p1", p1, 1);
            QVERIFY(dm.setReferenceImage("p2", p2, 1));    // exactly at the budget: admitted, and the quota agrees
            QCOMPARE(dm.retainedImageBytes(), 2 * one);
            QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline, 2 * one);
            QSignalSpy shed(&dm, &glancelot::DisplayManager::referenceShed);
            const auto p3 = frame(64, 65, 0xff070809);   // slightly larger: p2 and p3 no longer fit together
            dm.updateImage("p3", p3, 2);
            QCOMPARE(shed.count(), 1);              // the reference makes room for the newer frame
            QCOMPARE(dm.retainedImageBytes(), p3.sizeInBytes());
            QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline, p3.sizeInBytes());
        }
        QCOMPARE(charged(ledger, Ledger::CpuPixels), baseline);
    }
    void retainedBytesAreCurrentInsideSignalHandlers() {
        const auto p1 = frame(64, 64, 0xff010203), p2 = frame(64, 64, 0xff040506), p3 = frame(64, 65, 0xff070809);
        BudgetScope budget(2 * p1.sizeInBytes());
        glancelot::DisplayManager dm;
        QList<qint64> seen;
        const auto record = [&] { seen << dm.retainedImageBytes(); };
        dm.updateImage("p1", p1, 1);
        connect(&dm, &glancelot::DisplayManager::referenceShed, &dm, record);
        connect(&dm, &glancelot::DisplayManager::referenceChanged, &dm, record);
        connect(&dm, &glancelot::DisplayManager::imageRouted, &dm, record);
        QVERIFY(dm.setReferenceImage("p2", p2, 1));
        QCOMPARE(std::exchange(seen, {}), QList<qint64>{2 * p1.sizeInBytes()});
        dm.updateImage("p3", p3, 2);   // sheds the reference: referenceShed, referenceChanged, imageRouted
        QCOMPARE(std::exchange(seen, {}), QList<qint64>(3, p3.sizeInBytes()));
        dm.updateImage("p1", p1, 3);
        QCOMPARE(std::exchange(seen, {}), QList<qint64>{p1.sizeInBytes()});
        QVERIFY(dm.setReferenceImage("p2", p2, 3));
        seen.clear();
        dm.clearReferenceImage();
        QCOMPARE(seen, QList<qint64>{p1.sizeInBytes()});
    }
    void theOutputHoldsItsColourReservation() {
        auto& ledger = ResourceLedger::instance();
        const auto baseline = ledger.snapshot();
        const auto held = [&] { return charged(ledger, Ledger::GpuTextures) - baseline.ledgers[int(Ledger::GpuTextures)].charged; };
        OutputFactoryScope factory;
        {
            glancelot::DisplayManager dm;
            QVERIFY(dm.openPresentation());
            QCOMPARE(held(), 16 * MiB);
            QVERIFY(dm.openPresentation());   // the same window: charged once
            QCOMPARE(held(), 16 * MiB);
            QCOMPARE(dm.retainedImageBytes(), 0);   // reported apart from decoded pixels, as before
            QCOMPARE(ledger.snapshot().aggregate, baseline.aggregate);
            dm.closePresentation();
            QCOMPARE(held(), 0);
            QVERIFY(dm.openPresentation());
            QCOMPARE(held(), 16 * MiB);
        }
        QCOMPARE(held(), 0);
        QCOMPARE(live(ledger), std::accumulate(baseline.ledgers.begin(), baseline.ledgers.end(), 0, [](int n, const auto& l) { return n + l.live; }));
    }
    void processLedgerEnforcesTodaysCeilings() {
        auto& ledger = ResourceLedger::instance();
        ledger.setEnforcement(Enforcement::Shadow);   // configureProcessLedger() must set each of these itself
        ledger.setAggregateMember(Ledger::GpuTextures, true);
        for (int pass = 0; pass < 2; ++pass) {        // idempotent
            QCOMPARE(&configureProcessLedger(), &ledger);
            const auto snap = ledger.snapshot();
            QCOMPARE(snap.ledgers[int(Ledger::RetainedCache)].ceiling, qint64(glancelot::detail::DecodeCache::capacityKiB) * 1024);
            QCOMPARE(snap.ledgers[int(Ledger::Thumbnails)].ceiling, ThumbnailService::kCacheBytes);
        }
        const auto owner = ledger.registerOwner("ceilings");
        const auto refusal = [&](Ledger which, qint64 bytes) { return ledger.tryReserve(req(owner, which, bytes)).refusal(); };
        QCOMPARE(refusal(Ledger::RetainedCache, 128 * MiB), Refusal::None);
        QCOMPARE(refusal(Ledger::RetainedCache, 128 * MiB + 1), Refusal::LedgerCeiling);
        QCOMPARE(refusal(Ledger::Thumbnails, 64 * MiB), Refusal::None);
        QCOMPARE(refusal(Ledger::Thumbnails, 64 * MiB + 1), Refusal::LedgerCeiling);
        const auto aggregate = ledger.snapshot().aggregate;
        auto texture = ledger.tryReserve(req(owner, Ledger::GpuTextures, 10));
        QVERIFY(texture);
        QCOMPARE(ledger.snapshot().aggregate, aggregate);
        texture.release();
        ledger.unregisterOwner(owner);
    }
    void textureAdmissionKeepsItsArithmeticAndHoldsReservations() {
        auto& ledger = ResourceLedger::instance();
        const auto baseline = charged(ledger, Ledger::GpuTextures);
        const auto aggregate = ledger.snapshot().aggregate;
        CanvasTextureAdmission admission;
        QVERIFY(admission.reserve(60, 100));
        QCOMPARE(ledger.snapshot().aggregate, aggregate);   // GpuTextures stays outside the aggregate in M1
        QVERIFY(admission.ledgerOwner());
        QCOMPARE(charged(ledger, Ledger::GpuTextures) - baseline, 60);
        QCOMPARE(ledger.ownerBytes(admission.ledgerOwner(), Ledger::GpuTextures), 60);
        QVERIFY(!admission.reserve(41, 100));   // the same limit as before
        {   // The ledger holds the group to the same budget by itself, and its refusal reaches the caller.
            auto outside = ledger.tryReserve(req(admission.ledgerOwner(), Ledger::GpuTextures, 40));
            QVERIFY(outside);
            QCOMPARE(ledger.tryReserve(req(admission.ledgerOwner(), Ledger::GpuTextures, 1)).refusal(), Refusal::OwnerQuota);
            QVERIFY(!admission.reserve(1, 100));   // 61 of 100 locally
            QCOMPARE(admission.bytes(), 60);
        }
        QVERIFY(admission.reserve(101, 1000));   // a larger group budget admits more
        admission.release(101);
        QVERIFY(admission.reserve(40, 100));
        QCOMPARE(admission.bytes(), 100);
        // Device loss: the renderer's reset releases every texture; recovery re-reserves within the quota.
        admission.release(60); admission.release(40);
        QCOMPARE(admission.bytes(), 0);
        QCOMPARE(charged(ledger, Ledger::GpuTextures), baseline);
        QVERIFY(admission.reserve(100, 100));
        QVERIFY(!admission.reserve(1, 100));
        admission.release(100);
        QCOMPARE(charged(ledger, Ledger::GpuTextures), baseline);
    }
    void twoWindowsOnOneSourceChargeOnceAndCloseInAnyOrder_data() {
        QTest::addColumn<QList<int>>("closeOrder");
        QTest::newRow("main, reference, presentation") << QList<int>{0, 1, 2};
        QTest::newRow("presentation, main, reference") << QList<int>{2, 0, 1};
        QTest::newRow("reference, presentation, main") << QList<int>{1, 2, 0};
    }
    void twoWindowsOnOneSourceChargeOnceAndCloseInAnyOrder() {
        QFETCH(QList<int>, closeOrder);
        auto& ledger = ResourceLedger::instance();
        const auto baseline = ledger.snapshot();
        const auto source = frame(128, 64, 0xff336699);
        const qint64 bytes = source.sizeInBytes();
        {
            auto dm = std::make_unique<glancelot::DisplayManager>();
            dm->updateImage("same", source, 1);
            QVERIFY(dm->setReferenceImage("same", source, 1));
            // Main canvas, F040 reference canvas and presentation window: one GPU owner per canvas group. The groups
            // stand in for the windows; the canvases' own use of them is covered by the viewport and output tests.
            std::array<std::unique_ptr<CanvasTextureAdmission>, 3> groups;
            for (auto& group : groups) { group = std::make_unique<CanvasTextureAdmission>(); QVERIFY(group->reserve(bytes, 256 * MiB)); }
            QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline.ledgers[int(Ledger::CpuPixels)].charged, bytes);
            QCOMPARE(charged(ledger, Ledger::GpuTextures) - baseline.ledgers[int(Ledger::GpuTextures)].charged, 3 * bytes);
            qint64 open = 3;
            for (const int index : closeOrder) {
                groups[index]->release(bytes);
                groups[index].reset();
                if (index == 1) dm->clearReferenceImage();   // the reference window
                QCOMPARE(dm->referenceImage().isNull(), !groups[1]);   // closing another window keeps the reference
                QCOMPARE(charged(ledger, Ledger::GpuTextures) - baseline.ledgers[int(Ledger::GpuTextures)].charged, --open * bytes);
                QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline.ledgers[int(Ledger::CpuPixels)].charged, bytes);
            }
            QCOMPARE(charged(ledger, Ledger::GpuTextures), baseline.ledgers[int(Ledger::GpuTextures)].charged);
            QCOMPARE(charged(ledger, Ledger::CpuPixels) - baseline.ledgers[int(Ledger::CpuPixels)].charged, bytes);
        }
        const auto after = ledger.snapshot();
        for (int i = 0; i < kLedgerCount; ++i) {
            QCOMPARE(after.ledgers[i].charged, baseline.ledgers[i].charged);
            QCOMPARE(after.ledgers[i].live, baseline.ledgers[i].live);
        }
    }
};

QTEST_MAIN(ResourceLedgerTests)
#include "resource_ledger_tests.moc"
