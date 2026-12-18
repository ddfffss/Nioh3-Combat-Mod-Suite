#pragma once
#include "burst_counter_controller.hpp"
#include "scoring.hpp"
#include "soul_core_stat_scaler.hpp"
#include <atomic>
#include <cstring>

namespace c1style {
// Reads use the same local game layouts as C1's burst_counter_controller.cpp.
// The game thread publishes *values*. No actor is retained for dereferencing after a tick.
using Id = std::uintptr_t;

struct Action {
    Id object{}, row{};
    std::uint32_t code{}, skill = SM_CHAIN_NOSKILL;
    bool operator==(const Action&) const = default;
};
struct PlayerInfo {
    Action action{};
    CaptureRow row{};
    std::int64_t hp = 0;
};
struct Enemy {
    Id actor{};
    Action action{};
    float x{}, z{};
    bool open{};
};
struct Scene {
    std::array<Enemy,26> enemies{};
    std::size_t count = 0;
    const Enemy* Find(Id actor) const noexcept {
        for (std::size_t i=0; i<count; ++i) if (enemies[i].actor == actor) return &enemies[i];
        return nullptr;
    }
};
namespace native {
template<class T> inline T At(Id p,std::size_t n=0) noexcept {
    return *reinterpret_cast<const volatile T*>(p+n);
}
inline Id Ctrl(Id actor) noexcept {
    return At<Id>(At<Id>(actor,0x3b0),8);
}
inline bool Row(Id ctrl,Action& act) noexcept {
    act.object=At<Id>(ctrl,0xe8);
    if (!act.object) return false;
    act.code=At<std::uint32_t>(act.object);
    act.row=At<Id>(act.object,0x20);
    if (!act.row || act.code == SM_ACT_NONE || act.code != At<std::uint16_t>(act.row,0x0c)) return false;
    act.skill=At<std::uint32_t>(act.row,0xdc);
    return true;
}
inline bool Player(Id actor,PlayerInfo& info) noexcept {
    __try {
        if (!actor || (At<std::uint8_t>(actor)&15)) return false;
        const auto ctrl=Ctrl(actor), status=At<Id>(actor,0x3a0);
        if (!ctrl || !status || !Row(ctrl,info.action)) return false;
        const auto row=info.action.row;
        auto& p=info.row;
        p.action=info.action.code; p.skill_word=info.action.skill;
        // The native consumer distinguishes 0x01000000 and 0x03000000.
        // Bit 26 can outlive both and is not evidence of recovery.
        p.ki_result=static_cast<std::uint8_t>((At<std::uint64_t>(ctrl,0x1060)>>24)&3u);
        p.skill=SmSkillRow(p.skill_word)!=0;
        const auto b2=At<std::uint8_t>(row,2), f8=At<std::uint8_t>(row,0xf8);
        p.move=(b2&0x20) && (f8&0x10) ? ((b2&2) ? Move::Evade : Move::Dodge) : Move::Other;
        p.stance=At<std::uint32_t>(status,0x2470)&1 ? Stance::Ninja : Stance::Samurai;
        info.hp=At<std::int64_t>(status,0x58);
        p.alive=info.hp>0 && At<std::uint32_t>(status,0x48)!=1;
        p.x_cm=At<float>(actor,0x110); p.z_cm=At<float>(actor,0x118);
        const auto flags=At<std::uint64_t>(status,0x2dc8);
        p.guarded=(flags & ((1ull<<11)|(1ull<<48)))!=0 || At<std::uint8_t>(ctrl,0xea9)!=0;
        // EA5 (v2.02 EA1) is the native hurt rejection during a dodge. Never promote permanent
        // invulnerability, no-hit mode, guards or a forced form to a clean dodge.
        p.immunity.predicates=At<std::uint8_t>(ctrl,0xea5) ? 1u : 0u;
        const bool other_immunity=At<std::uint8_t>(ctrl,0xea4) || At<std::uint8_t>(ctrl,0xeb4) ||
            At<std::uint8_t>(ctrl,0xeb5) || At<std::uint8_t>(actor,0xabd0) ||
            At<std::uint8_t>(actor,0xadc1) || (flags&(1ull<<31));
        p.defense=other_immunity ? Defense::Claimed : Defense::Plain;
        const auto motion=At<std::uint32_t>(row,0x20);
        p.idle=!p.skill && p.move==Move::Other && (p.action==0 || p.action==0x7d0 ||
               p.action==0x5dc || ((p.action==2 || p.action==0x61a8) && (motion==2000 || motion==2002)));
        return p.alive && std::isfinite(p.x_cm) && std::isfinite(p.z_cm);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// C1 supplies the candidate list. Also check the team at contact, as in
// Training's TeamPtr / ActorTeam: an actor can change sides between ticks.
inline bool Opposed(Id me,Id actor) noexcept {
    __try {
        if (!me || !actor || actor==me) return false;
        const auto a=At<Id>(me,0xb0), b=At<Id>(actor,0xb0);
        if (!a || !b) return false;
        const auto mine=At<std::int32_t>(a,0x10), theirs=At<std::int32_t>(b,0x10);
        return mine>=0 && theirs>=0 && mine!=theirs;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool EnemyNow(Id me,Id actor,Enemy& e) noexcept {
    __try {
        if (!Opposed(me,actor) || (At<std::uint8_t>(actor)&15)) return false;
        const auto status=At<Id>(actor,0x3a0);
        if (!status || At<std::int64_t>(status,0x58)<=0 || At<std::uint32_t>(status,0x48)==1) return false;
        e.actor=actor; e.x=At<float>(actor,0x110); e.z=At<float>(actor,0x118);
        if (!std::isfinite(e.x) || !std::isfinite(e.z)) return false;
        const auto coll=At<Id>(actor,0xc0);
        const auto logic=At<Id>(actor,0x3b0);
        const auto ctrl=logic ? At<Id>(logic,8) : 0;
        if (ctrl && Row(ctrl,e.action))
            e.open=coll && At<std::uint64_t>(coll,0x10)>0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Enemies(const yokai::BurstCounterApi& api,Id me,Scene& scene) noexcept {
    __try {
        if (!api.p_g_actor_root || !*api.p_g_actor_root || !api.fn_get_enemy_list ||
            !api.fn_enemy_iter_begin || !api.fn_enemy_iter_next) return false;
        void* range[3]{};
        (void)api.fn_get_enemy_list(*api.p_g_actor_root,range);
        alignas(void*) std::uint8_t it[32]{};
        api.fn_enemy_iter_begin(it,range[0],range[1]);
        for (unsigned n=0; n<256; ++n) {
            const Id node=At<Id>(reinterpret_cast<Id>(it));
            if (!node) return true;
            const auto actor=node-0xe0;
            Enemy e{};
            if (EnemyNow(me,actor,e)) {
                if (scene.count>=scene.enemies.size()) return false;
                scene.enemies[scene.count++]=e;
            }
            api.fn_enemy_iter_next(it);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
struct Hit { Id raw{}, source{}, target{}; };
inline bool Actors(const yokai::BurstCounterApi& api, Id hit, Hit& h) noexcept {
    __try {
        if (!hit || !api.fn_hit_result_resolve_owner || !At<std::uint8_t>(hit,0x150)) return false;
        h.target=At<Id>(hit,0x1c8); h.raw=At<Id>(hit,0x198);
        if (!h.raw || !h.target || (At<std::uint8_t>(h.target)&15)) return false;
        h.source=reinterpret_cast<Id>(api.fn_hit_result_resolve_owner(reinterpret_cast<void*>(h.raw)));
        return h.source && h.source!=h.target && !(At<std::uint8_t>(h.source)&15);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Hp(Id actor, Id hp, std::int64_t& result) noexcept {
    __try {
        if (!actor || !hp || At<Id>(actor,0x3a0)+0x38!=hp) return false;
        result=At<std::int64_t>(hp,0x20);
        return result>=0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool SoloCandidate(Id slot) noexcept {
    __try {
        const auto session=slot ? At<Id>(slot) : 0;
        // IsOnlinePlay and IsTokoyoCoopMode read 1 and 2. Require an actual
        // non-null record with zero, never equate a failed read with solo.
        return session && At<std::uint32_t>(session,0x34)==0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Verify the exact local v3.0.2.0 call, both nonoverlapping observation sites and
// the HP debit function. Leave the existing call untouched. No alternative sites.
inline bool Ea1Path(Id base) noexcept {
    constexpr unsigned char pre[] = {0x48,0x83,0xec,0x28,0x48,0x85,0xd2,0x74,0x15};
    constexpr unsigned char inner[] = {0x48,0x83,0xec,0x28,0x44,0x8b,0xda,0x4c,0x8b,0xd1};
    constexpr unsigned char first[] = {0x0f,0xbf,0x50,0x72,0xe8,0x12,0x00,0x00,0x00,0x84,0xc0,0x75,0x07,0xb0,0x01};
    constexpr unsigned char second[] = {0x48,0x8b,0xc8,0x48,0x8b,0xd7,0xe8,0x4e,0x6f,0xd5,0xff,0x84,0xc0,0x74,0x1c,0x48};
    constexpr unsigned char branch[] = {0x41,0x80,0xba,0xa5,0x0e,0x00,0x00,0x00,0x74,0x0d,0x41,0x83,0xfb,0x04,0x74,0x17,0xb0,0x01,0x48,0x83};
    return !std::memcmp(reinterpret_cast<const void*>(base+0x682820),pre,sizeof(pre)) &&
           !std::memcmp(reinterpret_cast<const void*>(base+0x68284c),inner,sizeof(inner)) &&
           !std::memcmp(reinterpret_cast<const void*>(base+0x682831),first,sizeof(first)) &&
           !std::memcmp(reinterpret_cast<const void*>(base+0x92b8c7),second,sizeof(second)) &&
           !std::memcmp(reinterpret_cast<const void*>(base+0x68288c),branch,sizeof(branch));
}
inline bool Ea1Reason(Id base,Id sp,Id hit,Id ctrl,std::uint32_t category) noexcept {
    // At 682896, EA5 (v2.02 EA1) has already tested positive. Category 4 bypasses the rejection.
    // Both 0x28 stack allocations and both exact callers are pinned in Ea1Path.
    __try {
        return base && sp && hit && ctrl && category!=4 &&
               At<Id>(sp,0x28)==base+0x68283a && At<Id>(sp,0x58)==base+0x92b8d2 &&
               Ctrl(At<Id>(hit,0x1c8))==ctrl && At<std::uint8_t>(ctrl,0xea5);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool SettlementLayout(Id base,std::uint32_t size) noexcept {
    constexpr unsigned char around[]={
        0x45,0x8a,0x85,0x8d,0x02,0x00,0x00,0x45,0x33,0xc9,0xf3,0x41,0x0f,0x2c,0xd7,
        0x48,0x8b,0xce,0x44,0x0f,0x28,0xd8,0xe8,0x7d,0x5f,0x16,0x00,
        0x49,0x8b,0xcd,0xe8,0x7d,0xe3,0xff,0xff};
    constexpr unsigned char debit[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x83,0x79,0x10,0x01};
    constexpr unsigned char online[]={
        0x48,0x83,0xec,0x28,0x48,0x8b,0x05,0xf5,0xa6,0x71,0x04,0x33,0xc9,0x48,0x85,0xc0,
        0x74,0x06,0x83,0x78,0x34,0x01,0x74,0x09,0xe8,0xb3,0x99,0x00,0x00};
    constexpr unsigned char coop[]={0x48,0x8b,0x05,0x29,0x0d,0x71,0x04,0x48,0x85,0xc0,0x74,0x08,0x83,0x78,0x34,0x02};
    return base && size>=0x4A3CB80+sizeof(Id) && Ea1Path(base) &&
           !std::memcmp(reinterpret_cast<const void*>(base+0x322480),online,sizeof(online)) &&
           !std::memcmp(reinterpret_cast<const void*>(base+0x32be50),coop,sizeof(coop)) &&
           !std::memcmp(reinterpret_cast<const void*>(base+0x931470),around,sizeof(around)) &&
           !std::memcmp(reinterpret_cast<const void*>(base+0xa97408),debit,sizeof(debit));
}
} // namespace native

class Observer {
    Score score_{};
    Scene scene_{};
    Id player_{}, ea1_hit_{};
    std::uint64_t frame_=0, serial_=0, run_=0;
    Action action_{};
    double age_=0;
    std::int64_t last_hp_=0;
    using SoulCast = std::uint64_t (*)(Id player,Id child) noexcept;
    std::uint64_t last_soul_{}, queued_soul_{};
    struct Pending {
        std::uint64_t soul{};
        Id hit{}, hp{};
        native::Hit actors{};
        std::int64_t before{};
        int amount{};
        std::uint64_t use{};
        std::uint32_t code{};
    } pending_{};
    struct DefenseWindow {
        Id actor{};
        Action attack{};
        std::uint64_t run{};
        float x{},z{};
    } window_{};
    std::uint64_t tried_=0;
    bool claimed_=false, veto_=false, fresh_=false, broken_=false;
    std::array<Contact,64> events_{};
    std::array<Id,64> hit_ids_{};
    std::size_t count_=0;
    std::atomic<DWORD> thread_{};
    std::atomic<bool> foreign_{};

    bool OnOwner() noexcept {
        const auto expected=thread_.load(std::memory_order_acquire);
        if (expected==0) return false;
        if (expected==GetCurrentThreadId()) return true;
        foreign_.store(true,std::memory_order_release);
        return false;
    }
    void Identify(const Action& act) noexcept {
        if (act!=action_) { action_=act; ++run_; age_=0; }
    }
    void ClearTick() noexcept {
        queued_soul_=0;
        pending_={}; ea1_hit_=0; count_=0; fresh_=veto_=broken_=false;
    }
public:
    void Clear() noexcept {
        thread_.store(0,std::memory_order_release);
        foreign_.store(false,std::memory_order_release);
        score_.Reset(); scene_={}; action_={}; player_=0; last_hp_=0; frame_=0; age_=0;
        claimed_=false; window_={}; tried_=0; ClearTick();
    }
    [[nodiscard]] const SmState& state() const noexcept { return score_.state(); }
    void Before(const yokai::BurstCounterApi& api,Id hit,Id hp,int amount,bool occupied,
                SoulCast owned=nullptr) noexcept {
        if (!OnOwner()) return;
        if (pending_.hit) { broken_=true; return; }
        native::Hit h{};
        if (!native::Actors(api,hit,h)) return;
        const bool incoming=h.target==player_ && scene_.Find(h.source) && native::Opposed(player_,h.source);
        // Reject indirect hits rather than charging the player's new move for a late projectile.
        const bool outgoing=h.raw==player_ && h.source==player_ && scene_.Find(h.target) &&
                            native::Opposed(player_,h.target);
        if (h.target==player_ && (!incoming || amount<=0)) veto_=true;
        if (amount<=0) return;
        // Never credit the player's current move for the child. Require exact active cast.
        std::uint64_t soul=0;
        if (!incoming && !outgoing) {
            if (!owned || !occupied || h.raw==player_ || (h.source!=h.raw && h.source!=player_) ||
                !scene_.Find(h.target) || !native::Opposed(player_,h.target)) return;
            soul=owned(player_,h.raw);
            if (!soul || soul<=last_soul_ || queued_soul_) return;
        }
        std::int64_t hp_before{};
        if (!native::Hp(h.target,hp,hp_before) || hp_before<=0) { broken_=true; return; }
        PlayerInfo p{};
        if (!native::Player(player_,p)) { broken_=true; return; }
        if (outgoing && (occupied || claimed_ || p.row.idle || !p.row.action)) return;
        Identify(p.action);
        pending_={soul,hit,hp,h,hp_before,amount,run_,p.action.code};
    }
    void After(Id hit,Id hp,SoulCast owned=nullptr) noexcept {
        if (!OnOwner() || !pending_.hit) return;
        const auto p=pending_; pending_={};
        std::int64_t after{};
        if (p.hit!=hit || p.hp!=hp || !native::Hp(p.actors.target,hp,after) ||
            after>p.before || p.before-after>p.amount) { broken_=true; return; }
        if (p.actors.target==player_) veto_=true;
        if (after==p.before) return;
        if (p.soul) {
            if (owned && owned(player_,p.actors.raw)==p.soul &&
                native::Opposed(player_,p.actors.target))
                queued_soul_=last_soul_=p.soul;
            return; // once per cast, never a weapon hit, combo tick or martial bonus
        }
        for (std::size_t i=0; i<count_; ++i) {
            const auto& prior=events_[i].result;
            if (hit_ids_[i]==hit && prior.attacker==p.actors.source && prior.victim==p.actors.target &&
                prior.before==p.before && prior.after==after) return;
        }
        if (count_==events_.size()) { broken_=true; return; }
        Contact& c=events_[count_]; hit_ids_[count_++]=hit;
        c={frame_+1,++serial_,p.actors.source,p.actors.target,Side::Enemy,p.amount,{}};
        c.result={c.serial,c.attacker,c.victim,p.use,p.code,p.before,after,true,true};
        if (c.attacker==player_) {
            const auto stats=yokai::ReadPlayerActiveMeleeWeaponStats(reinterpret_cast<void*>(player_),nullptr);
            if (stats.valid) { c.result.slot=stats.active_melee_slot; c.result.style=stats.style; }
        }
    }
    void Ea1(Id hit) noexcept { if (OnOwner()) ea1_hit_=hit; }
    // Observe the original CanHit result before the burst controller can alter it.
    void Gate(const yokai::BurstCounterApi& api,Id hit,bool can_hit,bool occupied) noexcept {
        if (!OnOwner()) return;
        native::Hit h{};
        const bool observed=ea1_hit_ && ea1_hit_==hit;
        ea1_hit_=0;
        if (!can_hit && !observed) return;
        if (!native::Actors(api,hit,h) || h.target!=player_) return;
        Enemy enemy{};
        if (!scene_.Find(h.source) || !native::EnemyNow(player_,h.source,enemy)) return;
        PlayerInfo p{};
        if (can_hit || occupied || claimed_ || !native::Player(player_,p) || p.row.guarded ||
            p.row.defense!=Defense::Plain) { veto_=true; return; }
        Identify(p.action);
        if (tried_==run_ || p.row.move==Move::Other || !p.row.immunity.predicates || p.row.skill) return;
        const bool sam=p.row.stance==Stance::Samurai;
        if ((sam && p.row.move!=Move::Dodge) || (!sam && p.row.move!=Move::Evade)) return;
        if (!enemy.open) return;
        const auto dx=p.row.x_cm-enemy.x, dz=p.row.z_cm-enemy.z;
        const float reach=static_cast<float>(sam ? SM_DN_IFR_NEAR_CM : SM_DN_NEAR_CM);
        if (dx*dx+dz*dz>reach*reach) return;
        tried_=run_; window_={h.source,enemy.action,run_,enemy.x,enemy.z}; fresh_=true;
    }
    [[nodiscard]] Publication Tick(std::uint64_t frame,Id me,const yokai::BurstCounterApi& api,
                    float delta60,bool playable,bool occupied,bool solo) noexcept {
        if (!playable || !me || !frame || !std::isfinite(delta60) || delta60<=0.f || delta60>=15.f) {
            Clear(); return {};
        }
        if (me==player_ && frame==frame_) return {};
        const bool gap=frame_ && (me!=player_ || frame!=frame_+1);
        if (gap || pending_.hit || broken_ || foreign_.exchange(false,std::memory_order_acq_rel)) {
            Clear(); return {};
        }
        PlayerInfo p{};
        Scene next{};
        if (!native::Player(me,p) || !native::Enemies(api,me,next)) { Clear(); return {}; }
        const double dt=static_cast<double>(delta60)*1000./60.;
        age_+=dt; Identify(p.action);
        p.row.run=run_; p.row.age_ms=age_;
        p.row.hurt=last_hp_>p.hp;
        if (occupied || claimed_ || veto_ || p.row.hurt || p.row.guarded ||
            p.row.defense!=Defense::Plain || (fresh_ && window_.run!=run_) ||
            (window_.actor && !next.Find(window_.actor))) {
            p.row.defense=Defense::Claimed;
            window_={}; fresh_=false;
        }
        // Only the enemy whose attack met this dodge can keep the window open.
        // On expiry use its last position for the close tick; never substitute a bystander.
        std::array<Threat,26> threats{};
        std::size_t used=0;
        if (window_.actor) {
            const auto* e=next.Find(window_.actor);
            const bool active=fresh_ || (e && e->open && e->action==window_.attack);
            threats[used++]={window_.attack.code,true,active,false,false,window_.x,window_.z};
            if (!active) window_={};
        } else {
            for (std::size_t i=0; i<next.count; ++i) {
                const auto& e=next.enemies[i];
                threats[used++]={e.action.code,true,false,false,false,e.x,e.z};
            }
        }
        const auto result=score_.Finish({frame,me,true,p.row,{threats.data(),used},{},
                                         {events_.data(),count_},queued_soul_},dt,solo);
        player_=me; last_hp_=p.hp; frame_=frame; scene_=next; claimed_=occupied;
        ClearTick(); thread_.store(GetCurrentThreadId(),std::memory_order_release);
        return result;
    }
};
} // namespace c1style
