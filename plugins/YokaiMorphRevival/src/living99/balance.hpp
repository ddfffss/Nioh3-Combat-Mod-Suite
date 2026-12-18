#pragma once
// Local-player observation only. The callback never changes a register, gauge or input.
#include "manual_rows.hpp"
#include "fee_layout.hpp"
namespace c1living {
enum class FeePoint { Start, Debit, Leave };

struct FeeRecord {
    bool started{}, ended{}, directed{};
    float first{}, left{}, cap{};
    double timed{}, hurt{};
    unsigned ticks{}, hits{}, other_hits{}, paired{};
    int original=-1;
    const char* invalid{};
    Native source{};
    Native endrow{};
    bool armed{};

    void Reject(const char* why) noexcept { if (!invalid) invalid=why; }

    void See(FeePoint point,const SafetyHookContext& c,Id base,Id player,Id data) noexcept {
        __try {
            const Id form=data+0x178;
            if (At<Id>(form,8)!=data || At<Id>(player,0x3a0)!=data || At<Id>(data)!=player ||
                At<int>(player,0xab94)!=0) { Reject("owner"); return; }
            const auto flags=At<std::uint8_t>(form,0x10);
            const float capacity=At<float>(form,0x24);
            const float next=c.xmm0.f32[0];
            if (point==FeePoint::Start) {
                if (started || ended || !(flags&2) ||
                    At<Id>(c.rsp,0x208)!=base+0x71a0ad || At<Id>(c.rsp,0x238)!=base+0x3eba58 ||
                    !std::isfinite(next) || !std::isfinite(capacity) || !(next>0.f && next<=capacity) ||
                    At<float>(data,0x15c)!=0.f) { Reject("start_origin"); return; }
                first=left=next;
                cap=capacity;
                started=true;
                return;
            }
            if (!started || ended) { Reject("sequence"); return; }
            if (At<float>(form,0x20)!=left || capacity!=cap) { Reject("unobserved_change"); return; }
            if (point==FeePoint::Debit) {
                if (!(flags&2) || !std::isfinite(next) || next<0.f || next>left) { Reject("debit"); return; }
                // Identify the final clamped amount, including the native shared multiplier.
                const Id call=At<Id>(c.rsp,0x28)-base;
                const double loss=double(left)-double(next);
                if (call==0x71ab8e) {
                    timed+=loss; ++ticks;
                } else if (call==0xb0a211) {
                    hurt+=loss; ++other_hits;
                } else if (call==0x1cbb2c1 || call==0x1cbb381) {
                    const Id caller=At<Id>(c.rsp,0x58)-base;
                    if (call==0x1cbb2c1 && caller==0xb0a21b) ++hits;
                    else if ((call==0x1cbb2c1 && caller==0x93139c) ||
                             (call==0x1cbb381 && caller==0x9313ce)) ++paired;
                    else { Reject("hit_origin"); return; }
                    hurt+=loss;
                } else { Reject("debit_origin"); return; }
                left=next;
                if (left==0.f) Reject("empty");
                return;
            }
            ended=true;
            original=static_cast<int>(c.rdx&0xffffffffull);
            // The common settlement routine already cleared active. Neither
            // this flag nor the refund amount can distinguish a scripted exit.
            directed=At<Id>(c.rsp,0xc8)==base+0xb0a678 && At<Id>(c.rsp,0x178)==base+0x3eba72;
            if (!directed) { Reject("forced_or_other"); return; }
            const auto event=c.r12;
            const auto bundle=At<Id>(player,0x3b0);
            if (!event || !bundle || At<Id>(bundle,8)!=c.r14 ||
                At<Id>(c.rsp,0x3dd8)!=base+0x3dc415 ||
                At<Id>(c.rsp,0x3cc0)!=event || At<Id>(c.rsp,0x1f8)!=At<Id>(event,8) ||
                At<std::uint16_t>(At<Id>(event,8),0x54)!=0x12a) { Reject("event_origin"); return; }
            if ((flags&0x12) || !(left>0.f) || original<0 ||
                !ReadGauge(player,endrow) || endrow.data!=data || endrow.victim_flag ||
                At<std::uint32_t>(event,0x58)!=endrow.event_key ||
                endrow.priority || endrow.gauge.blocked) { Reject("exit_state"); return; }
        } __except(EXCEPTION_EXECUTE_HANDLER) { Reject("unreadable"); }
    }

    void Intent(const Native& previous,const Native& current,bool press) noexcept {
        if (press) { source=previous; armed=previous.gauge.Active(); }
        if (!armed || !current.gauge.Active()) return;
        // A 10-frame sheathe may cross several samples. Never transfer its
        // press through an unrelated action, even if a later row is identical.
        if (current.action==source.action && current.motion==source.motion &&
            current.event_key==source.event_key) return;
        if (!Dedicated(source,current)) armed=false;
    }

    void Account(const Native& n) noexcept {
        if (!started || ended || !n.gauge.Active() || n.gauge.capacity!=cap ||
            n.gauge.remaining!=left) Reject("sample_mismatch");
    }

    int Trial(int stake) const noexcept {
        if (stake<=0 || !(first>0.f) || !std::isfinite(first) ||
            !std::isfinite(hurt) || hurt<0. || hurt>=double(first)) return -1;
        return static_cast<int>(double(stake)*((double(first)-hurt)/double(first)));
    }

    void Report(std::uint64_t tick,const Native& n,const Native& prev,std::uint64_t entry,
                bool eligible,std::uint64_t request,std::uint64_t age,std::uint64_t limit,
                float prior,Log log) noexcept {
        const auto& g=n.gauge;
        // A player can fall below SSS when hit. Eligibility was fixed at activation.
        if (!eligible) Reject("not_sss_entry");
        if (!started || !ended || !directed) Reject("no_exit_receipt");
        if (!armed || !request || request<=entry || !Dedicated(source,endrow)) Reject("no_manual_route");
        if (age>=limit) Reject("late");
        if (n.player!=source.player || n.data!=source.data || g.full!=prev.gauge.full ||
            g.ceiling!=prev.gauge.ceiling || g.Active() || g.remaining!=0.f ||
            g.amrita!=static_cast<float>(original) || !(prior>0.f) ||
            prior>static_cast<float>(g.ceiling) || double(prior)>2147483647.) Reject("native_mismatch");
        const int projected=invalid ? -1 : Trial(static_cast<int>(prior));
        if (projected<0) Reject("invalid_basis");
        log("[99R RESULT] tick=%llu actor=%llX entry=%llu request=%llu elapsed_ms=%llu "
            "input_ac=%04X exit_ac=%04X directed=%u active_start=%.9g last=%.9g "
            "time_loss=%.12g hit_loss=%.12g time_n=%u hit_n=%u alternate_n=%u pair_n=%u "
            "stake=%.9g native_arg=%d observed=%.9g trial=%d reason=%s writes=0",
            tick,n.player,entry,request,age,unsigned(source.action),unsigned(endrow.action),
            unsigned(directed),double(first),double(left),timed,hurt,ticks,hits,other_hits,paired,
            double(prior),original,double(g.amrita),projected,invalid?invalid:"manual_early");
    }
};
} // namespace c1living
