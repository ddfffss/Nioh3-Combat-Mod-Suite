#pragma once
#include <stdio.h>
#include "reference/style_meter.h"
#include "rules/rules.hpp"

namespace style99 {
using namespace living;
static_assert(SM_RANKS == 7, "Recheck the rank mapping before updating Training");

// Read on the owner thread, immediately after scoring. Never use the interpolated
// HUD letter, the boss result grade or SmGauge (which is progress within a rank).
inline int current_rank(const SmState* meter, bool enabled) {
    return enabled && meter && meter->active && meter->rank >= 0 && meter->rank < SM_RANKS
         ? meter->rank : -1;
}

// Contract only. The distribution contains no live implementation.
struct Actions {
    // Both operations must be atomic, without side effects on failure.
    // A hold applies only while the host receives a current Free decision.
    virtual bool start_held() = 0;
    virtual bool exit_held_without_cost() = 0;
    // Confirm entry + actual release + dedicated, targeted counter together.
    // Never use a transform shockwave as a successful counter.
    virtual bool escape_and_counter() = 0;
    virtual ~Actions() = default;
};
struct Capabilities {
    bool original_input = false, original_form = false;
    bool capture_known = false, gauge_known = false;
    bool hold_and_resume = false, safe_cancel = false;
    bool targeted_counter = false;
    bool dismiss_input = false; // original sheathe/dismiss command is observable
    bool hold_hit_cost = false; // time alone does not cover the vanilla damage drain
};
struct Decision {
    Result result;
    bool handled = false;  // false leaves the original command alone
    bool hold = false;     // false immediately releases the temporary waiver
};
class Session {
    Rules rules;
    struct Port final : Adapter {
        Actions& actions;
        explicit Port(Actions& a) : actions(a) {}
        bool try_enter(Entry route) override {
            if (route == Entry::EscapeGrab) return actions.escape_and_counter();
            if (route == Entry::HoldCost) return actions.start_held();
            return false; // original input proceeds exactly once, outside this port
        }
        bool try_manual_exit() override { return actions.exit_held_without_cost(); }
    };
public:
    explicit Session(Config cfg = {}) : rules(cfg) {}
    Ms remaining() const noexcept { return rules.remaining(); }
    bool still_free(Ms elapsed) const {
        return rules.state() == State::Free && elapsed < rules.remaining();
    }
    Decision sample(Frame f, const SmState* meter, bool enabled, Capabilities cap, Actions& a) {
        f.style_rank = current_rank(meter, enabled);
        const bool may_hold = cap.hold_and_resume && cap.safe_cancel &&
                              cap.dismiss_input && cap.hold_hit_cost;
        f.valid = f.valid && cap.original_input && cap.original_form &&
                  cap.capture_known && cap.gauge_known &&
                  (rules.state() != State::Free || may_hold);
        f.can_enter = f.can_enter && may_hold && f.style_rank == 6;
        f.can_escape = f.can_escape && cap.targeted_counter;
        Port port(a);
        const Result r = rules.step(f, port);
        // GrabCounter is a receipt here, never a request to play the action twice.
        return {r, r.entered || r.free_exit, rules.state() == State::Free};
    }
};
} // namespace style99
