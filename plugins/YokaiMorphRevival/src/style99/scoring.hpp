#pragma once
#include "rank_snapshot.hpp"
#include "capture.hpp"
#include "score_view.hpp"
#include "awards.hpp"

namespace c1style {
// Confirmed settlements, stable style changes and observed combat events share one score.
// A missing solo-session proof does not confer any privilege on the HUD.
struct Publication {
    RankSnapshot rank{};
    View view{};
    CaptureStats stats{};
    Sm99Batch events{Sm99Empty(SM99_UNAVAILABLE)};
    // Borrowed only for immediate game-thread logging, never put in the HUD or rank.
    std::span<const Contact> settled{};
};

class Score {
    Capture capture_{};
    LocalCombat local_{};
    MartialMove martial_{};
    HurtHistory recovery_{};
    SmCfg cfg_{};
    SmState meter_{};
    Sm99Cursor cursor_{};
    std::uint64_t last_ = 0, owner_ = 0;
    double now_ = 0, feedback_until_ = 0, bonus_until_ = 0;
    Feedback feedback_{};
    StyleChange change_{};
    int weapon_style_ = -1;
    std::uint8_t previous_ki_ = 0xff;
    C1StyleFx fx_{};
    int bonus_ = 0;
public:
    Score() noexcept { ConfigureCombat(cfg_); SmReset(&meter_); }
    [[nodiscard]] const SmState& state() const noexcept { return meter_; }
    void Reset() noexcept { *this = Score{}; }

    [[nodiscard]] Publication Finish(const CaptureInput& in, double dt_ms, bool solo) noexcept {
        if (in.tick && in.tick == last_ && owner_ == in.owner) return {};
        if (last_ && in.tick < last_) return {};
        if ((last_ && in.tick != last_+1) || owner_ != in.owner) {
            const bool had_state = last_ != 0;
            Reset();
            if (had_state) return {};
        }
        Collected c{};
        if (!std::isfinite(dt_ms) || dt_ms <= 0. || dt_ms >= 250. ||
            !capture_.Read(in,in.tick,in.owner,c)) { Reset(); return {}; }
        if (!cursor_.epoch && !Sm99Open(&cursor_,1,in.tick-1,&meter_,&cfg_)) { Reset(); return {}; }
        owner_ = in.owner; last_ = in.tick;
        now_ += dt_ms;
        auto& f = c.frame;
        const bool took = c.stats.matched_incoming > 0;
        const bool clean = f.Valid(last_,owner_) && f.priority == Defense::Plain && !f.guarded;
        if (!clean) local_.Reset(meter_);
        const double hurt = recovery_.Observe(now_,f.run,took || f.hurt);
        auto avoid = clean ? local_.Step(meter_,f,now_,took || f.hurt,hurt) : Avoid::None;
        // Distance and displacement are not evidence of an actual avoided contact.
        // Leave skill counters, jump, deflect and near-miss bonuses to their own sources.
        if (avoid != Avoid::IFrame && avoid != Avoid::Perfect) avoid = Avoid::None;
        const bool ma = martial_.Begin(f,true,clean) != 0;
        meter_.defPctNow = SmDefPct(&meter_,&cfg_,now_);
        Receipts receipt(meter_);
        const bool changed=change_.Step(f.stance,clean && !took && !f.hurt,now_);
        const auto count = meter_.countedHits;
        int slot=-1, style=-1;
        for (unsigned i=0; i<c.stats.matched; ++i) {
            const auto& h = c.receipts[i];
            if (h.attacker != owner_) continue;
            const float landed=local_.Hit(meter_,cfg_,f,h,now_);
            martial_.Add(h,landed);
            receipt.hit+=landed;
            if (h.slot>=0 && h.slot<=1 && h.style>=0 && h.style<=1) {
                slot=h.slot; style=h.style;
            }
        }
        // Each style owns a different pair of slots. Switching stance alone is not a weapon swap.
        if (slot>=0 && !(meter_.lpOn && meter_.lpPen==SM_LP_FULL)) {
            if (style!=weapon_style_) { weapon_style_=style; meter_.hitSlot=-1; }
            receipt.swap=SmWeaponHit(&meter_,&cfg_,now_,slot);
        }
        receipt.combo=SmComboHits(&meter_,&cfg_,now_,static_cast<int>(meter_.countedHits-count),&receipt.mile);
        if (ma) ++meter_.maUses;
        const auto bonus = martial_.Pay(meter_,cfg_,now_);
        receipt.ma=bonus;
        receipt.soul=in.soul_cast ? SmOnSkill(&meter_, &cfg_, now_, 1) : 0.f;
        local_.Award(meter_,cfg_,f,now_,avoid);
        if (changed) receipt.change=SmOnStyle(&meter_,&cfg_,now_);
        const auto ki=in.player.ki_result;
        if (!previous_ki_ && (ki==1 || ki==3) && clean && !took && !f.hurt) {
            receipt.perfect=ki==3;
            receipt.pulse=SmOnKiEx(&meter_,&cfg_,now_,receipt.perfect);
        }
        previous_ki_=ki;
        if (took) SmOnDamaged(&meter_,&cfg_,now_);
        SmComboTick(&meter_,&cfg_,now_);
        SmTick(&meter_,&cfg_,now_,dt_ms);
        Publication out{};
        out.events = Sm99Observe(&cursor_,1,last_,&meter_,&cfg_);
        if (out.events.status != SM99_FRESH) { Reset(); return {}; }
        out.stats = c.stats;
        if (c.stats.matched == in.contacts.size()) out.settled=in.contacts;
        out.view = ScoreView(out.events,static_cast<int>(receipt.soul+.5f));
        if (out.view.rank<0) fx_={};
        else {
            receipt.Display(fx_,meter_,cfg_,now_);
            out.view.fx=fx_;
        }
        out.rank = {last_,owner_,solo && out.view.rank >= 0,out.view.rank};
        const auto feed = ScoredFeedback(out.events,c.stats.matched,c.stats.matched_incoming);
        if (feed.Any()) { feedback_ = feed; feedback_until_ = now_ + 750.; }
        if (bonus > 0.f) { bonus_ = static_cast<int>(bonus+0.5f); bonus_until_ = now_+900.; }
        if (now_ < feedback_until_) out.view.feedback = feedback_;
        if (now_ < bonus_until_) out.view.martial_bonus = bonus_;
        return out;
    }
};
} // namespace c1style
