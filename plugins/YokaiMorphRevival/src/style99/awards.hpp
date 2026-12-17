#pragma once
#include "author_canvas.h"
#include "reference/style_meter.h"
#include <cstdio>

namespace c1style {
// Same controls as AhmxdNYC/Style Meter v1.8.96, style_meter_game.h 399-401.
// Applies once per owner, before the first Sm99Open. No separate HUD multiplier.
inline void ConfigureCombat(SmCfg& cfg) noexcept {
    SmCfgDefaults(&cfg);
    for (auto& level: cfg.rankPts) level = level * 30.f / 100.f;
    cfg.decayDelayMs = 1800;
    SmCfgClamp(&cfg);
}

// SmStyleSwitched (v1.8.96), using the player's verified C1 combat style.
// No score during a temporary form or a transient swap. Reset with Score ownership.
struct StyleChange {
    Stance stable = Stance::Unknown, candidate = Stance::Unknown;
    double since = 0;
    bool Step(Stance value, bool valid, double now) noexcept {
        if (!valid || value == Stance::Unknown) { candidate=Stance::Unknown; return false; }
        if (stable == Stance::Unknown) stable = value;
        if (stable == value) { candidate=Stance::Unknown; return false; }
        if (candidate != value) { candidate=value; since=now; return false; }
        if (now-since<150.) return false;
        stable=value; candidate=Stance::Unknown; return true;
    }
};

// Snapshot only counters that can emit popups in this host. Don't award any points here.
struct Receipts {
    float hit{}, ma{}, soul{}, change{}, pulse{}, swap{}, combo{};
    unsigned mile{};
    bool perfect{};
    const unsigned variety, counters;
    const float loop, dodge, evade;
    explicit Receipts(const SmState& s) noexcept :
        variety(s.varBonuses), counters(s.counters), loop(s.loopLost+s.loopHalfLost),
        dodge(s.earned[SM_PC_DODGE]), evade(s.earned[SM_PC_EVADE]) {}
    void Display(C1StyleFx& out, const SmState& s, const SmCfg& cfg, double now) const noexcept {
        out.now=now; out.combo=s.combo;
        SmPopPrune(&out.pops, now, SM_POP_LIFE_MS);
        float big=0;
        auto pair=[&](const char* key,float value,float extra) {
            SmPopPush2(&out.pops,key,value,extra,now,SM_POP_LIFE_MS);
            big+=extra;
        };
        auto pop=[&](const char* label,float pts) {
            if (pts>0.f) { SmPopPush(&out.pops,label,pts,now,SM_POP_LIFE_MS); big+=pts; }
        };
        if (s.counters!=counters && cfg.counter>0.f && hit>0.f)
            pair("Counter!",hit>cfg.counter ? hit-cfg.counter : 0.f,cfg.counter);
        if (perfect && pulse>cfg.kiPerfect && cfg.kiPerfect>0.f) {
            pair("Perfect Ki",pulse-cfg.kiPerfect,cfg.kiPerfect); big+=pulse-cfg.kiPerfect;
        } else pop("Ki Pulse",pulse);
        pop("I-Frame Dodge!",s.earned[SM_PC_DODGE]-dodge);
        pop("Perfect Evade!",s.earned[SM_PC_EVADE]-evade);
        pop("Soul Core",soul);
        pop("Style Switch",change);
        if (swap>0.f) pair("Weapon Switch",hit,swap);
        if (combo>0.f) {
            out.mileKind=0; out.mileAt=now; out.mile=static_cast<int>(mile);
            out.milePts=static_cast<int>(combo+.5f); out.versPct=0; big+=combo;
        }
        if (s.varBonuses>variety && s.varLastPts>0.f) {
            const int vpc=SmVersPct(&s,&cfg);
            if (combo>0.f) {
                char label[40]{};
                if (vpc>0) std::snprintf(label,sizeof label,"Variety x%u! x%.2f",s.varMile,1.+vpc/100.);
                else std::snprintf(label,sizeof label,"Variety x%u!",s.varMile);
                pop(label,s.varLastPts);
            } else {
                out.mileKind=1; out.mileAt=now; out.mile=static_cast<int>(s.varMile);
                out.milePts=static_cast<int>(s.varLastPts+.5f); out.versPct=vpc;
            }
        }
        if (ma>0.f) pair("Martial Art",hit,ma);
        const auto penalty=s.loopLost+s.loopHalfLost-loop;
        if (penalty>0.f) SmPopPush(&out.pops,"Repetitive!",-penalty,now,SM_POP_LIFE_MS);
        if (big>=SM_SHAKE_PTS) out.shakeAt=now;
    }
};
} // namespace c1style
