#pragma once
// Observation only. Input masks, native gauge, C1 ownership and display flags are never written.
#include "shadow_mode.hpp"
#include "style99/rank_snapshot.hpp"
#include "proxy_morph_controller.hpp"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace c1living {
using Id = std::uintptr_t;
using Log = void(*)(const char*, ...) noexcept;
template<class T> inline T At(Id owner, std::size_t offset=0) noexcept {
    return *reinterpret_cast<const volatile T*>(owner+offset);
}

struct Gauge {
    float amrita{}, remaining{}, capacity{};
    std::int32_t full{}, ceiling{};
    std::uint8_t flags{};
    bool blocked{};
    bool Active() const noexcept { return (flags & 2)!=0; }
    bool Full() const noexcept { return full>0 && std::isfinite(amrita) && amrita>=static_cast<float>(full); }
    bool Valid() const noexcept {
        return full>0 && ceiling>=full && std::isfinite(amrita) && amrita>=0 &&
               amrita<=static_cast<float>(ceiling) && (!Active() ||
               (std::isfinite(remaining) && std::isfinite(capacity) && capacity>0 &&
                remaining>=0 && remaining<=capacity));
    }
};
// A sample describes what C1's renderer flags actually say. No visibility inference.
struct Appearance {
    int body=-1, parts=-1, suppressed=-1;
    bool operator==(const Appearance&) const = default;
};
struct Native {
    Id player{}, data{}, model{}, paired_source{};
    Gauge gauge{};
    std::uint16_t action{};
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
    std::uint16_t event_key{};
#endif
    std::int32_t motion{};
    bool victim_flag{}, priority{};
};
inline Id LinkedGrabber(Id attacker_fsm, Id target) noexcept;
inline Id PairedSource(Id victim_fsm,Id player) noexcept {
    __try {
        const auto source=At<Id>(victim_fsm,0xae0);
        if (!source || source==player || source!=At<Id>(victim_fsm,0xb18)) return 0;
        const auto bundle=At<Id>(source,0x3b0);
        const auto owner=bundle ? LinkedGrabber(At<Id>(bundle,8),player) : 0;
        return owner==source ? owner : 0;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline bool ReadGauge(Id player, Native& out) noexcept {
    __try {
        if (!player || At<int>(player,0xab94)!=0) return false;
        const auto data=At<Id>(player,0x3a0), bundle=At<Id>(player,0x3b0);
        const auto fsm=bundle ? At<Id>(bundle,8) : 0;
        const auto state=fsm ? At<Id>(fsm,0xe8) : 0;
        const auto row=state ? At<Id>(state,0x20) : 0;
        if (!data || !row || At<Id>(fsm,0xe0)!=player) return false;
        out.player=player; out.data=data; out.model=At<Id>(player,0x20);
        out.action=At<std::uint16_t>(row,0x0c);
        out.motion=At<std::int32_t>(row,0x20);
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
        out.event_key=At<std::uint16_t>(row,0x40);
#endif
        const auto flags=At<std::uint64_t>(fsm,0xa8);
        out.victim_flag=(flags & 0x100000ull)!=0;
        out.paired_source=out.victim_flag ? PairedSource(fsm,player) : 0;
        out.priority=At<std::uint32_t>(player,0x904)==2 && At<std::uint32_t>(player,0x900)!=2;
        auto& g=out.gauge;
        g.flags=At<std::uint8_t>(data,0x188);
        g.amrita=At<float>(data,0x15c);
        g.full=At<std::int32_t>(data,0x160);
        g.ceiling=At<std::int32_t>(data,0x164);
        g.remaining=At<float>(data,0x198);
        g.capacity=At<float>(data,0x19c);
        g.blocked=(At<std::uint32_t>(data,0x2dc8)&0x8000000u)!=0;
        return g.Valid() && At<Id>(player,0x3a0)==data && At<std::uint8_t>(data,0x188)==g.flags;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline int HideBits(Id model) noexcept {
    if (!model) return -1;
    const auto alpha=At<float>(model,0x0c);
    if (!std::isfinite(alpha)) return -1;
    return (At<std::uint8_t>(model,0x3b1) ? 1:0) | (At<std::uint8_t>(model,0x78) ? 2:0) |
           (alpha<=0 ? 4:0) | (At<std::uint8_t>(model,0x3b2) ? 0:8);
}
inline Appearance ReadAppearance(const Native& n) noexcept {
    Appearance out{};
    __try {
        out.body=HideBits(n.model);
        const Id manager=n.player+0xa00;
        const auto ptr=At<Id>(manager,0x9f60);
        const Id slots=(ptr && At<std::uint32_t>(manager,0x9f6c)) ? ptr : manager+0x20;
        int seen=0, suppressed=0;
        for (std::size_t i=0;i<49;++i) {
            const auto part=At<Id>(slots,0x340*i+0x10);
            if (!part) continue;
            const auto model=At<Id>(part,0x20);
            if (!model) continue;
            const auto bits=HideBits(model);
            if (bits<0) return out;
            ++seen; suppressed+=((bits&7)!=0);
        }
        out.parts=seen; out.suppressed=suppressed;
        return out;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return out; }
}

struct Keys { Id player{}; unsigned held{}, pressed{}, attack{}; };
inline unsigned Semantic(const std::uint64_t* mask) noexcept {
    return unsigned(yokai::HasInputBit(mask,0xae)) |
           (unsigned(yokai::HasInputBit(mask,yokai::kInputCodeSheatheIai))<<1);
}
inline Keys ReadKeys(const SafetyHookContext& ctx) noexcept {
    __try {
        if (!ctx.rbx || !ctx.rsp || At<int>(ctx.rbx,0x998)!=0) return {};
        const auto actor=At<Id>(ctx.rbx,0x10);
        if (!actor || At<int>(actor,0xab94)!=0) return {};
        const auto pressed=reinterpret_cast<const std::uint64_t*>(ctx.rsp+0x80);
        return {actor, Semantic(reinterpret_cast<const std::uint64_t*>(ctx.rsp+0x60)),Semantic(pressed),
                unsigned(yokai::HasInputBit(pressed,yokai::kInputCodeX)) |
                (unsigned(yokai::HasInputBit(pressed,yokai::kInputCodeY))<<1)};
    } __except(EXCEPTION_EXECUTE_HANDLER) { return {}; }
}
inline int NetworkMode(Id slot) noexcept {
    __try {
        const auto p=slot ? At<Id>(slot) : 0;
        return p ? At<int>(p,0x34) : -1;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
inline bool MatchesBuild(Id base,std::uint32_t image_size) noexcept {
    if (!base || image_size!=0x567b000u) return false;
    __try {
        return std::memcmp(reinterpret_cast<const void*>(base+0xa0e003),
            "\x66\x41\x0f\x6e\x89\x60\x01\x00\x00\xf3\x41\x0f\x10\x81\x5c\x01\x00\x00",18)==0 &&
            std::memcmp(reinterpret_cast<const void*>(base+0x262c6a1),"\x8a\x80\x88\x01\x00\x00\xd0\xe8\x24\x01",10)==0 &&
            std::memcmp(reinterpret_cast<const void*>(base+0x322484),"\x48\x8b\x05\xf5\xa6\x71\x04",7)==0 &&
            std::memcmp(reinterpret_cast<const void*>(base+0x32be50),"\x48\x8b\x05\x29\x0d\x71\x04",7)==0;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline Id LinkedGrabber(Id attacker_fsm, Id target) noexcept {
    __try {
        if (!attacker_fsm || !target || At<Id>(attacker_fsm,0xae0)!=target) return 0;
        const Id source=At<Id>(attacker_fsm,0xe0);
        const Id bundle=source && source!=target ? At<Id>(source,0x3b0) : 0;
        return bundle && At<Id>(bundle,8)==attacker_fsm ? source : 0;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

} // namespace c1living
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
#include "balance.hpp"
#include "preview.hpp"
#endif
namespace c1living {
class Probe {
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
    Preview preview{};
#endif
    Id session_slot{};
    std::atomic<std::uint64_t> last_tick{};
    std::atomic<Id> awaiting_attack{}, passed_attack{};
    bool watch_action{};
    Native prev{};
    Appearance previous_appearance{};
    int previous_rank=-1;
    unsigned previous_busy{};
    std::uint64_t last_line{};
    int gap=-1;
public:
    void Bind(Id slot) noexcept { session_slot=slot; }
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
    void Fee(FeePoint point,const SafetyHookContext& c,Id base) noexcept {
        if (!session_slot || NetworkMode(session_slot)!=0) return;
        preview.Witness(point,c,base);
    }
#endif
    Keys Input(const SafetyHookContext& ctx) const noexcept { return session_slot ? ReadKeys(ctx) : Keys{}; }
    void KeysSeen(Keys before,Keys after,Log log) noexcept {
        if (!before.player || before.player!=after.player) return;
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
        if (NetworkMode(session_slot)==0) preview.Input(before,after,log);
#endif
        const bool attack=awaiting_attack.load()==before.player && (before.attack || after.attack);
        if (!attack && !before.pressed && !after.pressed) return;
        if (NetworkMode(session_slot)!=0) return;
        if (attack) {
            log("[99 CONTROL] tick_seen=%llu actor=%llX attack=%u:%u",
                last_tick.load(std::memory_order_relaxed),before.player,before.attack,after.attack);
            if (after.attack) { awaiting_attack=0; passed_attack=before.player; }
        }
        if (!before.pressed && !after.pressed) return;
        log("[99 KEY] tick_seen=%llu actor=%llX held=%u:%u pressed=%u:%u",
            last_tick.load(std::memory_order_relaxed),before.player,before.held,after.held,
            before.pressed,after.pressed);
    }
    void Grab(Id fsm,Id player,bool accepted,Log log) const noexcept {
        if (!player || NetworkMode(session_slot)!=0) return;
        const Id owner=accepted ? LinkedGrabber(fsm,player) : 0;
        log("[99 GRAB] tick_seen=%llu actor=%llX accepted=%d linked=%d source=%llX",
            last_tick.load(std::memory_order_relaxed),player,int(accepted),int(owner!=0),owner);
    }
    void Tick(std::uint64_t tick,Id player,bool playing,unsigned busy,
              const c1style::RankSnapshot& score,Log log
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
              ,float delta60=0.f,const SmState* meter=nullptr
#endif
              ) noexcept {
        if (!session_slot) return;
        last_tick.store(tick,std::memory_order_relaxed);
        Native n{};
        const int net=NetworkMode(session_slot);
        const int problem=net!=0 ? 1 : !playing || !player ? 2 : !ReadGauge(player,n) ? 3 : 0;
        if (problem) {
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
            preview.Gap(tick,problem,log);
#endif
            if (gap!=problem) log("[99 GAP] tick=%llu reason=%d mode=%d",tick,problem,net);
            gap=problem; prev={}; last_line=0; awaiting_attack=0; passed_attack=0; watch_action=false;
            return;
        }
        gap=0;
        const auto& g=n.gauge;
        const int rank=score.For(tick,player);
        const bool start=n.player!=prev.player || n.data!=prev.data;
        const bool edge=!start && g.Active()!=prev.gauge.Active();
        const auto looks=ReadAppearance(n);
        const bool combat=g.Active() || n.victim_flag || n.priority;
        if (start || combat || busy) { awaiting_attack=0; passed_attack=0; watch_action=false; }
        else if (previous_busy || prev.gauge.Active() || prev.victim_flag || prev.priority) {
            awaiting_attack=player;
        }
        // A forwarded button and a subsequent different action are observations, not proof of control.
        if (passed_attack.exchange(0)==player) watch_action=true;
        if (watch_action && n.action!=prev.action) {
            log("[99 ACTION] tick=%llu actor=%llX prior_ac=%04X ac=%04X mot=%d",
                tick,player,unsigned(prev.action),unsigned(n.action),n.motion);
            watch_action=false;
        }
        const bool changed=start || edge || n.model!=prev.model || busy!=previous_busy ||
            n.victim_flag!=prev.victim_flag || n.priority!=prev.priority || (combat && n.action!=prev.action) ||
            n.paired_source!=prev.paired_source ||
            g.Full()!=prev.gauge.Full() || g.flags!=prev.gauge.flags || g.blocked!=prev.gauge.blocked ||
            (rank!=previous_rank && (rank==6 || previous_rank==6)) ||
            looks!=previous_appearance ||
            (g.Active() && (tick-last_line>=12 || prev.gauge.remaining-g.remaining>g.capacity*0.02f));
        if (changed) {
            const char* label=start ? "BASE" : edge ? (g.Active() ? "ENTER":"LEAVE") : "SAMPLE";
            log("[99 %s] tick=%llu actor=%llX ac=%04X mot=%d rank=%d a=%.6g/%d cap=%d full=%d "
                "form=%d left=%.6g/%.6g flags=%02X blocked=%d victim=%d prio=%d busy=%u "
                "body=%d parts=%d suppressed=%d model_change=%d prior_a=%.6g prior_left=%.6g pair=%llX",
                label,tick,player,unsigned(n.action),n.motion,rank,double(g.amrita),g.full,g.ceiling,int(g.Full()),
                int(g.Active()),double(g.remaining),double(g.capacity),unsigned(g.flags),int(g.blocked),
                int(n.victim_flag),int(n.priority),busy,looks.body,looks.parts,looks.suppressed,
                int(!start && prev.model!=n.model),start?-1.:double(prev.gauge.amrita),
                start?-1.:double(prev.gauge.remaining),n.paired_source);
            last_line=tick;
        }
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
        preview.Sample(tick,n,prev,start,busy,previous_busy,rank,meter,delta60,log);
#endif
        prev=n; previous_appearance=looks; previous_rank=rank; previous_busy=busy;
    }
};
} // namespace c1living
