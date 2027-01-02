#pragma once
#include <chrono>
#include <functional>
#include <memory>

class QObject;

// E1 (RESOURCE-LEDGER): the time source behind the pressure cooldown, so a test can make the recheck timer fire early,
// as Qt timers really do. Production always uses steady_clock and QTimer.
namespace glancelot::resource {
struct CooldownClock {
    virtual ~CooldownClock() = default;
    virtual std::chrono::steady_clock::time_point now() const;   // called under the ledger lock: must not call the ledger
    // Called on the ledger's thread, outside the lock. `fire` must not run after `context` (the ledger) is destroyed.
    virtual void singleShot(int waitMs, QObject* context, std::function<void()> fire);
};
// Ledgers constructed while a clock is set keep it. Tests only, from the thread that constructs the ledgers.
void setCooldownClockForTests(std::shared_ptr<CooldownClock> clock);
}
