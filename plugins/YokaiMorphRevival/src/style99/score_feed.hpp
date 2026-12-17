#pragma once
#include "score_events.h"
#ifdef C1STYLE_HISTORY_TESTS
#include "score_transfer.h"
#endif
#include "reference/style_dodge_near.h"
#include <cmath>
#include <cstdint>
#include <span>

namespace c1style {
// Exactly one owner per build path. The historical handoff is offline-test only.
enum class ScoreSource { LocalEvidence, Embedded
#ifdef C1STYLE_HISTORY_TESTS
    , Training
#endif
};
struct HpChange {
    std::uint64_t serial = 0, attacker = 0, victim = 0, use_id = 0;
    std::uint32_t action = 0;
    std::int64_t before = 0, after = 0;
    bool settled = false, versus_enemy = false;
    int slot = -1; // active melee slot observed at this HP settlement only
    int style = -1;
    bool operator==(const HpChange&) const = default;
};
enum class Stance { Unknown, Samurai, Ninja };
enum class Move { Unknown, Other, Dodge, Evade };
enum class Defense { Unknown, Plain, Claimed };
enum class Avoid { None, IFrame, LastSecond, Perfect, Deflect, SkillCounter };

// This is an input contract, not a way to acquire any of these values.
// Complete means same-tick action row, enemy window union, player's i-frames,
// HP/guard/hurt observations, style and positions on a continuous combat clock.
// On attachment or after a gap, require an independently known clean idle tick.
struct CombatSample {
    std::uint64_t tick = 0, owner = 0, run = 0;
    std::uint32_t action = 0, skill_word = 0;
    Stance stance = Stance::Unknown;
    Move move = Move::Unknown;
    Defense priority = Defense::Unknown; // final ownership after burst, displacement and jump
    bool complete = false, clean_start = false, alive = false;
    bool enemy_open = false, iframe = false, guarded = false, hurt = false;
    bool skill_row = false, guardian_or_ninja_skill = false, deflect = false;
    float x_cm = 0.f, z_cm = 0.f, boss_cm = -1.f, startup_frames = -1.f;
    double run_age_ms = -1.0;
    bool Valid(std::uint64_t frame, std::uint64_t player) const noexcept {
        return complete && alive && frame && player && tick == frame && owner == player &&
               run && (action || clean_start) && action != SM_ACT_NONE &&
               (stance == Stance::Samurai || stance == Stance::Ninja) &&
               (move == Move::Other || move == Move::Dodge || move == Move::Evade) &&
               (!skill_row || skill_word != SM_CHAIN_NOSKILL) && (!deflect || skill_row) &&
               std::isfinite(x_cm) && std::isfinite(z_cm) && std::isfinite(boss_cm) &&
               boss_cm >= 0.f && std::isfinite(startup_frames) && startup_frames >= -1.f &&
               std::isfinite(run_age_ms) && run_age_ms >= 0.0;
    }
};

// SmFeed 1296-1301 follows damage, reaction and get-up even if no defense
// can be awarded. Losing the current defense window must not clear that veto.
class HurtHistory {
    SmHurtChain chain_{};
    double last_ = -1e18;
public:
    HurtHistory() noexcept { SmHurtReset(&chain_); }
    double Observe(double t, std::uint64_t run, bool hurt) noexcept {
        if (SmHurtStep(&chain_,t,run,hurt) || hurt) last_ = t;
        return last_;
    }
};

// SmFeed 1093-1108, 1440 and 1489-1490. The action run used for a
// martial-art bonus can differ from the multi-segment combo use key.
// A late skill row can classify its own hit, never another run's points.
class MartialMove {
    SmMaMove move_{};
    std::uint32_t action_ = 0, skill_word_ = SM_CHAIN_NOSKILL;
    float own_ = 0.f;
    bool interrupted_ = false;
    bool samurai_ = false;
    bool StaffHold(const CombatSample& f) const noexcept {
        // 01[517] uses six keyed starts per skill. Only their direct hold edge
        // goes to the shared extended row. A new start is always a new cast.
        if (!samurai_ || f.stance != Stance::Samurai || !f.skill_row ||
            skill_word_ != f.skill_word || f.run != move_.run + 1) return false;
        switch (skill_word_) {
        case 0xF17A: return f.action==0x6F76 && action_>=0x6F74 && action_<=0x6F7A && action_!=f.action;
        case 0xF190: return f.action==0x6C42 && action_>=0x6C40 && action_<=0x6C46 && action_!=f.action;
        case 0xF191: return f.action==0x6C4A && action_>=0x6C48 && action_<=0x6C4E && action_!=f.action;
        case 0xF192: return f.action==0x6C52 && action_>=0x6C50 && action_<=0x6C56 && action_!=f.action;
        default: return false;
        }
    }
public:
    int Begin(const CombatSample& f, bool observed, bool owned) noexcept {
        if (!observed) { interrupted_ = true; return 0; }
        if (move_.on && StaffHold(f)) {
            // Carry the single bonus and any veto. Only receipts from this
            // exact new run and action may contribute to its own points.
            move_.run = f.run;
            action_ = f.action;
            own_ = 0.f;
        } else if (!move_.on || move_.run != f.run) {
            action_ = f.action;
            samurai_ = f.stance == Stance::Samurai;
            skill_word_ = SM_CHAIN_NOSKILL;
            own_ = 0.f;
            interrupted_ = false;
        }
        if (f.skill_row && skill_word_ == SM_CHAIN_NOSKILL) skill_word_ = f.skill_word;
        interrupted_ |= !owned || f.action != action_ || (f.skill_row && f.skill_word != skill_word_);
        const int marked=SmMaStep(&move_,f.run,f.skill_row,f.guardian_or_ninja_skill);
        return !interrupted_ && marked;
    }
    void Add(const HpChange& h, float points) noexcept {
        if (!interrupted_ && move_.on && h.use_id == move_.run && h.action == action_ && points > 0.f)
            own_ += points;
    }
    float Pay(SmState& s, const SmCfg& c, double t) noexcept {
        return interrupted_ ? 0.f : SmMaPay(&s,&c,&move_,t,own_);
    }
};

// Adapted from AhmxdNYC/Nioh-3-Engine v1.8.96 (MIT), SmFeed 1281-1351,
// 1540-1548 and 1585-1601. Per-owner state replaces Training's process globals.
// Only unclaimed, completely observed windows can pay here. For full arbitration
// (including deferred awards), missing or disputed ownership disarms the window.
class LocalCombat {
    SmDn near_{};
    SmDnCfg distances_{};
    SmChain chain_{};
    SmSlow slow_{};
    std::uint64_t use_ = 0, run_ = 0;
    double last_evade_ = -1e18, last_dodge_ = -1e18, opened_ = 0;
    bool ready_ = false, dodge_iframe_ = false, guard_ = false;
    bool counter_ = false, counter_paid_ = false, near_slow_ = false;
public:
    LocalCombat() noexcept {
        SmDnCfgDefaults(&distances_);
        SmDnReset(&near_);
        SmChainReset(&chain_);
        SmSlowReset(&slow_);
    }
    void Reset(SmState& s) noexcept {
        if (ready_) *this = LocalCombat{};
        s.dodge = {};
    }
    Avoid Step(SmState& s, const CombatSample& f, double t, bool took,
               double last_hurt) noexcept {
        if (!ready_) {
            if (!f.clean_start || f.enemy_open || took || f.guarded || f.iframe ||
                f.move != Move::Other || f.skill_row || f.guardian_or_ninja_skill)
                return Avoid::None;
            ready_ = true;
        }
        if (run_ != f.run) { run_ = f.run; counter_ = counter_paid_ = false; }
        if (f.iframe && f.enemy_open) counter_ = true;
        use_ = SmChainStep(&chain_, f.run, f.action, f.skill_row, f.skill_word);
        if (SmSlowUse(&slow_,use_,t - f.run_age_ms)) near_slow_ = false;
        const bool skill = !f.deflect && (f.skill_row || f.guardian_or_ninja_skill);
        int avoid = SmDodgeStepDf(&s.dodge,f.enemy_open,f.iframe,took,f.deflect,skill,
                                  f.deflect && f.run_age_ms <= SM_DEFL_CLOSE_MS);
        avoid = SmDodgeHurtGate(avoid,t,last_hurt);
        const bool dodge = f.move == Move::Dodge || f.move == Move::Evade;
        if (dodge) last_dodge_ = t;
        if (f.move == Move::Evade) last_evade_ = t;
        if (f.enemy_open) {
            if (!near_.inWin) { opened_ = t; guard_ = dodge_iframe_ = false; }
            dodge_iframe_ |= f.iframe && dodge;
            guard_ |= f.guarded;
        }
        SmDnOut n{};
        SmDnStep(&near_,&distances_,t,f.enemy_open,1,f.x_cm,f.z_cm,f.boss_cm,&n);
        if (!n.closed || f.priority != Defense::Plain) return Avoid::None;
        // Only the final, unclaimed classification survives. Perfect Evade
        // comes from the specific evade row below, never the skill branch.
        if (avoid == SM_AV_DEFLECT) return Avoid::Deflect;
        if (avoid == SM_AV_COUNTER) return Avoid::SkillCounter;
        const double lead = opened_ - distances_.leadMs;
        if (avoid == SM_AV_DODGE) {
            if (last_evade_ >= lead) return Avoid::Perfect;
            if (f.stance == Stance::Samurai && dodge_iframe_ && n.ifrNear) return Avoid::IFrame;
            avoid = SM_AV_NONE;
        }
        if (avoid == SM_AV_NONE && last_dodge_ >= lead && !s.dodge.hit && !guard_ &&
            n.isNear && n.stepped && t - last_hurt >= SM_DODGE_HURT_MS)
            return Avoid::LastSecond;
        return Avoid::None;
    }
    // A verified, pre-grouped use ID remains valid without a matching action row.
    // Only the matching current run can receive timing or i-frame bonuses.
    float Hit(SmState& s, const SmCfg& c, const CombatSample& f,
              const HpChange& hp, double t) noexcept {
        if (!ready_ || hp.use_id != f.run || hp.action != f.action) {
            return SmOnHitExL(&s,&c,t,hp.action,hp.use_id,-1.f,-1.0,0);
        }
        if (SmSlowLand(&slow_,t)) near_slow_ = SmSlowNear(&c,f.boss_cm) != 0;
        const double land = slow_.landed && near_slow_ ? slow_.landMs : -1.0;
        const auto before = s.counters;
        const auto earned=SmOnHitExL(&s,&c,t,hp.action,use_,f.startup_frames,land,counter_ && !counter_paid_);
        counter_paid_ |= s.counters != before;
        return earned;
    }
    void Award(SmState& s, const SmCfg& c, const CombatSample& f, double t, Avoid kind) noexcept {
        switch (kind) {
        case Avoid::IFrame:
            if (SmOnDodge(&s,&c,t) > 0.f) {
                SmDefNote(&s,SM_DEF_DODGE,t);
                (void)SmVarietyMove(&s,&c,t,SM_VAR_DODGE);
            }
            break;
        case Avoid::LastSecond:
            if (SmOnLastSecDodge(&s,&c,t) > 0.f) {
                SmDefNote(&s,SM_DEF_LASTSEC,t);
                (void)SmVarietyMove(&s,&c,t,SM_LOOP_LASTSEC);
            }
            break;
        case Avoid::Perfect:
            if (SmOnPerfectEvade(&s,&c,t,1,f.action,use_) > 0.f) SmDefNote(&s,SM_DEF_EVADE,t);
            counter_paid_ = true;
            break;
        case Avoid::Deflect:
            if (SmOnDeflect(&s,&c,t) > 0.f) {
                SmDefNote(&s,SM_DEF_DEFLECT,t);
                (void)SmVarietyMove(&s,&c,t,SM_VAR_DEFLECT);
            }
            break;
        case Avoid::SkillCounter:
            // SmFeed 1541-1548. Same use as the move's hits. This changes
            // scoring only, never C1's burst or the native grab response.
            if (SmOnAvoidCounterUse(&s,&c,t,!counter_paid_,f.action,use_) > 0.f)
                SmDefNote(&s,SM_DEF_COUNTER,t);
            counter_paid_ = true;
            break;
        case Avoid::None: break;
        }
    }
};
} // namespace c1style
