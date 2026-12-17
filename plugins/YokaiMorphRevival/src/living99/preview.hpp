#pragma once
// Only included in the extra P1 replay overlay. No engine API, writes or hook registrations here.
#include "style99/bridge.hpp"
#include "dispatch.hpp"

namespace c1living {
class Preview {
    using Count=std::uint64_t;
    static constexpr living::Config trial{}; // 4000/120 are imported trial values.
    static_assert(trial.window==4000 && trial.debounce==120);
    // Session is used strictly as a calculator. Nothing reads its 'handled' output.
    struct Calculator final : style99::Actions {
        bool observed_entry{}, dismiss_attempt{};
        bool start_held() override { return observed_entry; }
        bool exit_held_without_cost() override { dismiss_attempt=true; return false; }
        bool escape_and_counter() override { return false; }
    };
    style99::Session rules{trial};
    std::atomic<DWORD> thread{};
    std::atomic<bool> foreign{};
    Id owner{};
    std::atomic<Id> watched{};
    FeeRecord fees{};
    Count previous{}, request{}, entry{}, elapsed{}, next_report{}, held_from{}, sheathe{};
    int request_rank=-1;
    unsigned level{}, edge{};
    bool armed{}, got_input{}, projected{}, conflict{}, waiting{};
    double frames60{};
    float start_amrita{}, start_left{}, start_capacity{};
    unsigned down_steps{}, up_steps{}, unchanged_steps{};

    void End() noexcept {
        fees={};
        rules=style99::Session{trial};
        request=entry=elapsed=sheathe=0; waiting=false;
        request_rank=-1;
        next_report=1000;
        projected=false;
        frames60=0.;
        down_steps=up_steps=unchanged_steps=0;
    }
    void ClearInput() noexcept {
        armed=got_input=conflict=false;
        edge=level=0; held_from=0;
    }
public:
    // Same thread discipline as the C1 Style Meter callbacks. A second producer revokes correlation.
    void Input(Keys a, Keys b, Log log) noexcept {
        const auto bound=thread.load(std::memory_order_acquire);
        if (!bound) return;
        if (bound!=GetCurrentThreadId()) { foreign.store(true,std::memory_order_release); return; }
        if (!owner || a.player!=owner || b.player!=owner) {
            if (owner) conflict=true;
            return;
        }
        got_input=true;
        const unsigned mask=b.held;
        const bool changed=level!=mask;
        const char* kind=nullptr;
        if (a.held!=b.held || a.pressed!=b.pressed) {
            if (a.pressed || b.pressed || changed) kind="filtered";
            armed=false; conflict=true;
        } else if (!(mask|b.pressed)) {
            if (level) kind="neutral";
            armed=true;
        } else if (!entry && (mask&1u)) {
            // The common C51 dispatch consumes held AE. A fresh edge is not required.
            if (!request && edge!=1u) { edge=1; kind="ae"; }
            armed=false;
        } else if (entry && (mask&1u) && ((mask|b.pressed)&2u)) {
            // AE during the form can route to C5F. Never treat this chord as a manual exit.
            if (changed || b.pressed) kind="ae_priority";
            armed=false;
        } else if (entry && (b.pressed&2u) && !(mask&1u)) {
            // Dedicated exits consume pressed 14, including a tap already released.
            if (edge && edge!=2u) conflict=true;
            edge=2; kind="sheathe"; armed=false;
        } else if (mask==3u || b.pressed==3u || (b.pressed && mask!=b.pressed)) {
            kind="chord_or_inconsistent"; armed=false; conflict=true;
        } else if (!b.pressed || !armed) {
            if (changed || b.pressed) kind=(level==mask && b.pressed)?"held_press":"not_armed";
            armed=false;
        } else {
            if (edge) conflict=true;
            edge=b.pressed; armed=false;
            kind=edge==2?"sheathe":entry?"repeat_ae":"ae";
        }
        if (changed && mask) held_from=previous;
        if (kind) log("[99S KEY] seen=%llu actor=%llX kind=%s held=%u:%u pressed=%u:%u held_from=%llu conflict=%u",
                      previous,owner,kind,a.held,b.held,a.pressed,b.pressed,held_from,unsigned(conflict));
        level=mask;
        if (!mask) held_from=0;
    }
    void Witness(FeePoint point,const SafetyHookContext& c,Id base) noexcept {
        const Id data=watched.load(std::memory_order_acquire);
        const Id form=point==FeePoint::Start?c.rbx:point==FeePoint::Debit?c.rcx:c.rdi;
        if (!data || form!=data+0x178) return;
        if (thread.load(std::memory_order_acquire)!=GetCurrentThreadId()) {
            foreign.store(true,std::memory_order_release); return;
        }
        fees.See(point,c,base,owner,data);
    }
    void Gap(Count tick,int reason,Log log) noexcept {
        watched.store(0,std::memory_order_release);
        if (owner) log("[99S STOP] tick=%llu actor=%llX reason=gap_%d entry=%llu elapsed_ms=%llu",
                       tick,owner,reason,entry,elapsed);
        thread.store(0,std::memory_order_release);
        owner=previous=0; End(); ClearInput(); foreign.store(false,std::memory_order_release);
    }
    void Sample(Count tick,const Native& n,const Native& prev,bool start,unsigned busy,unsigned prior_busy,
                int rank,const SmState* meter,float dt60,Log log) noexcept {
        if (!std::isfinite(dt60) || dt60<=0.f || dt60>=15.f || !tick) {
            Gap(tick,4,log); return;
        }
        if (foreign.exchange(false,std::memory_order_acq_rel) ||
            (thread.load() && thread.load()!=GetCurrentThreadId())) {
            Gap(tick,5,log); return;
        }
        const auto& g=n.gauge;
        const bool active=g.Active(), captured=n.victim_flag || n.priority;
        if (start || owner!=n.player || previous+1!=tick) {
            if (owner) Gap(tick,6,log);
            End(); ClearInput();
            owner=n.player; previous=tick; thread.store(GetCurrentThreadId(),std::memory_order_release);
            watched.store(n.data,std::memory_order_release);
            log("[99S BASE] tick=%llu actor=%llX form=%u window_trial_ms=%llu debounce_trial_ms=%llu writes=0",
                tick,owner,unsigned(active),trial.window,trial.debounce);
            return;
        }
        previous=tick;
        const unsigned key=conflict ? 0u : edge;
        const bool ambiguous=conflict;
        const bool input_seen=got_input;
        edge=0; conflict=false; got_input=false;
        const bool enter=active && !prev.gauge.Active();
        const bool leave=!active && prev.gauge.Active();
        const bool verified_rank=rank>=0 && rank==style99::current_rank(meter,true);
        const bool in_row=MatchesEnter(n), out_row=MatchesDismiss(n);
        if (captured!=bool(prev.victim_flag || prev.priority) || n.paired_source!=prev.paired_source ||
            (captured && key)) {
            log("[99S CAPTURE] tick=%llu actor=%llX victim=%u priority=%u pair=%llX previous_pair=%llX key=%u counter=0",
                tick,owner,unsigned(n.victim_flag),unsigned(n.priority),n.paired_source,prev.paired_source,key);
        }
        if (busy || prior_busy || captured || prev.victim_flag || prev.priority || ambiguous) {
            if (key || entry || request || enter || leave || ambiguous)
                log("[99S REJECT] tick=%llu actor=%llX reason=%s key=%u native_enter=%d native_leave=%d "
                    "pair=%llX busy=%u elapsed_ms=%llu",
                    tick,owner,ambiguous?"input_conflict":(busy||prior_busy)?"occupied":"capture",
                    key,int(enter),int(leave),n.paired_source,busy|prior_busy,elapsed);
            End(); armed=false; return;
        }
        const bool stage=n.action==0xc51 || in_row;
        if (key==1 && !prev.gauge.Active()) {
            request=tick; request_rank=verified_rank?rank:-1;
            waiting=!stage && !enter;
            log("[99S REQUEST] tick=%llu actor=%llX rank=%d ac=%04X stage=%u input_only=1",
                tick,owner,request_rank,unsigned(n.action),unsigned(stage));
        }
        // Before dispatch, require current held evidence every sample. After C51 or the
        // actual entry row, 505 can play ten frames without retaining the key.
        if (request) {
            if ((waiting && (!input_seen || !(level&1u))) || (!waiting && !stage && !enter)) {
                log("[99S REJECT] tick=%llu actor=%llX reason=no_dispatch request=%llu ac=%04X",
                    tick,owner,request,unsigned(n.action));
                request=0; request_rank=-1; waiting=false;
            } else if (stage || enter) waiting=false;
        }
        if (!active && !leave) {
            if (key==2 && !stage) { request=0; request_rank=-1; waiting=false; }
            return;
        }
        if (!enter && !entry) return; // already active at baseline or a previously rejected gap
        living::Frame f{};
        f.valid=f.offline=f.alive=f.loaded=f.playing=true;
        Calculator calc{};
        // The capabilities below describe the hypothetical four-second rule, never engine privileges.
        constexpr style99::Capabilities hypothetical{true,true,true,true,true,true,false,true,true};
        if (enter) {
            const auto& p=prev.gauge;
            const char* why=!request?"no_ae":!in_row?"unknown_enter_row":
                request_rank!=6?"request_not_sss":!verified_rank||rank!=6?"entry_not_sss":
                !p.Full()?"not_full":!(p.flags&1) || p.blocked?"native_gate":
                g.full!=p.full || g.ceiling!=p.ceiling?"scale_changed":
                g.amrita!=0.f || g.remaining<=0.f?"no_balance_transfer":"trial_only";
            entry=tick; start_amrita=p.amrita; start_left=g.remaining; start_capacity=g.capacity;
            f.full=p.Full(); f.key=request!=0; f.can_enter=std::strcmp(why,"trial_only")==0;
            calc.observed_entry=f.can_enter;
            const auto d=rules.sample(f,meter,verified_rank,hypothetical,calc);
            projected=d.result.entered && d.hold;
            fees.Account(n);
            log("[99S ENTER] tick=%llu actor=%llX request=%llu request_rank=%d rank=%d row=%u "
                "ac=%04X mot=%d event_key=%u prior_a=%.9g full=%d charge=%.9g left=%.9g capacity=%.9g "
                "eligible=%u reason=%s waived=0",
                tick,owner,request,request_rank,rank,unsigned(in_row),unsigned(n.action),n.motion,
                unsigned(n.event_key),double(p.amrita),p.full,double(g.amrita),double(g.remaining),
                double(g.capacity),unsigned(projected),why);
            request=0; request_rank=-1;
            return;
        }
        if (active && (g.capacity!=start_capacity || g.full!=prev.gauge.full || g.ceiling!=prev.gauge.ceiling)) {
            log("[99S REJECT] tick=%llu actor=%llX reason=scale_changed entry=%llu",tick,owner,entry);
            End(); return;
        }
        // Sum the actual single-precision game deltas before converting to the integer-ms Session.
        // Entry is t=0. On a leave edge, the transition lies somewhere in the last sampled interval.
        const auto prior=elapsed;
        frames60+=static_cast<double>(dt60);
        elapsed=static_cast<Count>(frames60*1000./60.);
        f.combat_ms=elapsed-prior;
        if (f.combat_ms>=250) { Gap(tick,4,log); return; }
        f.key=key==1 || level==1;
        f.dismiss=key==2 || level==2;
        f.safe_exit=key==2;
        if (key==2) sheathe=tick;
        fees.Intent(prev,n,key==2);
        if (active) fees.Account(n);
        const auto d=rules.sample(f,meter,verified_rank,hypothetical,calc);
        if (active) {
            if (g.remaining<prev.gauge.remaining) ++down_steps;
            else if (g.remaining>prev.gauge.remaining) ++up_steps;
            else ++unchanged_steps;
        }
        if (key || (n.action==0xc5f && n.action!=prev.action)) {
            log("[99S INTENT] tick=%llu actor=%llX entry=%llu key=%u active=%u repeat_dispatch=%u "
                "dismiss_row=%u trial_dismiss=%u elapsed_ms=%llu remaining_ms=%llu refund=0",
                tick,owner,entry,key,unsigned(active),unsigned(n.action==0xc5f),unsigned(out_row),
                unsigned(calc.dismiss_attempt),elapsed,rules.remaining());
        }
        if (elapsed>=trial.window && prior<trial.window) {
            log("[99S CROSS] tick=%llu actor=%llX entry=%llu eligible=%u still_active=%u "
                "before_ms=%llu elapsed_ms=%llu trial_free_step=%llu trial_normal_step=%llu "
                "started_normal=%u balance_before=%.9g balance_now=%.9g",
                tick,owner,entry,unsigned(projected),unsigned(active),prior,elapsed,d.result.free_ms,
                d.result.normal_ms,unsigned(d.result.begin_normal),double(prev.gauge.remaining),double(g.remaining));
        }
        if (active && elapsed>=next_report) {
            log("[99S CLOCK] tick=%llu actor=%llX entry=%llu elapsed_ms=%llu df60=%.9g held=%u "
                "input_seen=%u remaining_ms=%llu left=%.9g drops=%u gains=%u flat=%u",
                tick,owner,entry,elapsed,double(dt60),level,unsigned(input_seen),rules.remaining(),
                double(g.remaining),down_steps,up_steps,unchanged_steps);
            next_report+=1000;
        }
        if (leave) {
            fees.Report(tick,n,prev,entry,projected,sheathe,elapsed,trial.window,start_amrita,log);
            log("[99S LEAVE] tick=%llu actor=%llX entry=%llu eligible=%u sheathe=%llu dismiss_row=%u "
                "lower_ms=%llu upper_ms=%llu prior_a=%.9g charge=%.9g first_left=%.9g last_left=%.9g "
                "drops=%u gains=%u flat=%u refund=0 cause=unconfirmed",
                tick,owner,entry,unsigned(projected),sheathe,unsigned(out_row),prior,elapsed,
                double(start_amrita),double(g.amrita),double(start_left),double(prev.gauge.remaining),
                down_steps,up_steps,unchanged_steps);
            End();
        }
    }
};
} // namespace c1living
