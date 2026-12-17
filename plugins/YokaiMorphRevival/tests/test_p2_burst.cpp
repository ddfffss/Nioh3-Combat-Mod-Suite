// Standalone offline tests. Only call mock-backed routines below.
// Never run the legacy main, its live configuration or its plugin smoke test.
#ifdef YMR_P2_BURST_STANDALONE
#include "p2_burst_fixture.hpp"
#else
#ifndef YMR_TEST_SOURCE
#define YMR_TEST_SOURCE L"."
#endif
#ifndef YMR_TEST_TEMP
#define YMR_TEST_TEMP L"."
#endif
#define main unused_legacy_burst_entry
#include "test_yokai_morph.cpp"
#undef main
#endif
#include <limits>

namespace {
using namespace yokai;
using Phase1213 = BurstCounterPhase;
struct Form1213 { BurstForm form; uint16_t entry; uint32_t motion; uint16_t hit; uint32_t second; };
constexpr Form1213 brute1213{BurstForm::Brute,kActionBruteMaul,99700u,0,0};
constexpr Form1213 feral1213{BurstForm::Feral,kActionFeralDash,25010u,kActionFeralCounterHit,25011u};
constexpr Form1213 phantom1213{BurstForm::Phantom,kActionPhantomGuard,25020u,kActionPhantomShockwave,8140u};

#pragma warning(push)
#pragma warning(disable:4324)
struct BurstRig1213 {
    MockCharacter player{}, enemy{};
    MockModel body{};
    MockPlayerData pd{};
    MockOnmyoBox box{};
    MockActionComp pac{}, eac{};
    MockActionFSM pfsm{}, efsm{};
    MockActionObj obj{};
    MockSec1 sec{};
    PluginConfig cfg{};
    MorphEngineApi api=BuildMockApiV2();
    BurstCounterApi bapi{};
    SoulCoreCatalog catalog{};
    InputAimGateway gw{};
    ProxyMorphController morph{};
    BurstCounterController burst{};
    bool request = false;
    bool accepted = false;
    uint64_t ticks=0;
    float sample=0;
    static inline void* enemy_node=nullptr;
    static inline int rewards=0;
    static inline int reactions=0;
    static inline bool red=true;
    uint8_t player_effects[256]{},enemy_effects[256]{};
    uint8_t root[16]{};
    void* root_ptr=root;
    explicit BurstRig1213(Form1213 f,bool reader=true,bool effects=true) {
        ActionArbiter::Reset();
        g_w.reset();
        body.set_default_visible();
        pd.init(&box,500.f,500.f,100.f);
        pac.set_owner(&player); pac.set_fsm(&pfsm);
        eac.set_owner(&enemy);  eac.set_fsm(&efsm);
        player.init(0,&body,effects?player_effects:nullptr,&pd,&pac);
        enemy.init(-1,nullptr,effects?enemy_effects:nullptr,nullptr,&eac);
        player.set_pos({0.f,0.f,0.f,1.f}); enemy.set_pos({0.f,0.f,220.f,1.f});
        g_w.local_player=&player;
        obj.set_sec1(&sec);
        pfsm.set_action_obj(&obj);
        void* sample_ptr=&sample;
        std::memcpy(player.raw+0x40,&sample_ptr,sizeof(sample_ptr));
        api.fn_motion_get_frame=reader ? +[](void* p,uint8_t,uint8_t) {return *static_cast<float*>(p);} : nullptr;
        enemy_node=enemy.raw+0xE0u;
        reactions=rewards=0;
        red=true;
        bapi.p_g_actor_root=&root_ptr;
        bapi.fn_test_action_state=+[](void*,uint32_t id){return id==kActionStateRedBurst && red;};
        bapi.fn_burst_break_on_defender=+[](void*,void*,bool){++reactions;};
        bapi.fn_burst_break_on_attacker=+[](void*,void*){++rewards;};
        bapi.fn_get_enemy_list=+[](void*,void* o)->void* {
            auto out=static_cast<void**>(o);out[0]=enemy_node;out[1]=nullptr;return o;
        };
        bapi.fn_enemy_iter_begin=+[](void* t,void* begin,void*){*static_cast<void**>(t)=begin;};
        bapi.fn_enemy_iter_next=+[](void* t){*static_cast<void**>(t)=nullptr;};
        morph.Configure(cfg,&catalog);
        burst.Configure(cfg);
        burst.SetActiveForm(f.form);
        action(0u,0u);
    }
    ~BurstRig1213() { ActionArbiter::Reset();enemy_node=nullptr; }
    void action(uint16_t code,uint32_t motion) {
        sec.set_code(code);
        std::memcpy(sec.raw+0x20,&motion,sizeof(motion));
    }
    void keys(bool press,bool hold, bool physical=true) {
        PhysicalInputSnapshot k{};
        k.resolved=true;k.active_device=kRawDeviceKbm;
        k.kbm_mod_held=k.kbm_burst_held=hold;
        k.kbm_mod_pressed=k.kbm_burst_pressed=k.kbm_any_edge=press;
        uint64_t held[4]{},pressed[4]{};
        if(!physical && hold) SetInputBit(held,kInputCodeB);
        gw.ProcessPlayerInputFrame(held,pressed,false,false,cfg,physical?&k:nullptr,GsTriggerMode::DedicatedLtRt,1000u+ticks*8u);
    }
    void step(float frame,float dt=1.f) {
        sample=frame;
        ActionArbiter::BeginFrame(++ticks);
        // The shipping gateway and actual controller, with only the Burst
        // part of TickV4Systems. Accepted requests do not age on this tick.
        request=gw.ConsumeQueuedBurstCounter();
        accepted=request && burst.TryTriggerBurstCounter(bapi,api,morph,gw,&player);
        if(!accepted)burst.TickFrame(bapi,api,gw,&player,dt);
    }
    void start(Form1213 f,bool held=false) {
        keys(true,true);
        step(45.f);
        EXPECT_TRUE(request && accepted && burst.IsActive() && !burst.HasActiveSuperArmor(&player) && burst.TotalCasts()==0,
                    "KBM chord reserves an input only, no early protection");
        EXPECT_NEAR(pd.get_reiryoku(),500.f,.001,"dispatch alone does not debit");
        keys(false,held,!held);
        action(f.entry,f.motion);
        step(0.f);
        EXPECT_TRUE(burst.TotalCasts()==1 && burst.HasActiveSuperArmor(&player),"the new motion confirms once");
        EXPECT_NEAR(pd.get_reiryoku(),425.f,.001,"entry charges exactly once");
    }
    bool intercept(bool secondary,bool red_flag=true) {
        alignas(16) uint8_t hr[0x300]{};
        void* atk=&enemy;void* def=&player;
        const uint32_t flags=red_flag?kHitResultRedBurstBitMask:0u;
        std::memcpy(hr+0x13Cu,&flags,sizeof(flags));
        std::memcpy(hr+0x198u,&atk,sizeof(atk));
        std::memcpy(hr+0x1C8u,&def,sizeof(def));
        SafetyHookContext context{};
        context.rax=1u;
        context.rbx=context.rdi=reinterpret_cast<uintptr_t>(hr);
        return secondary?burst.HandleAfterBurstBreakCheck_327432(context,bapi,api):
                         burst.HandleHitResultCanHitGate_78A7FE(context,bapi);
    }
    void maul() {
        start(brute1213);
        for(int i=1;i<=16;++i) step(static_cast<float>(i));
        EXPECT_TRUE(burst.TotalCounterSuccesses()==1 && burst.Phase()==Phase1213::CounterSuccess,
                    "Brute entered via the scan at frame 16");
    }
};
#pragma warning(pop)

static int debitCalls=0;
static int debitMode=0;
static void P2MockDebit(void* manager,float cost) {
    ++debitCalls;
    if(debitMode==1) return;
    if(debitMode==2) cost*=0.5f;
    if(debitMode==3) RaiseException(0xE0000001u,0u,0u,nullptr);
    MockSubReiryoku(manager,cost);
}
static size_t ForcedCount(uint16_t code) {
    return static_cast<size_t>(std::count(g_w.cancel_trace.begin(),g_w.cancel_trace.end(),
                                         "ForceChange:"+std::to_string(code)));
}
void CheckP2Failures() {
    // A respawn idle may select 70800 without changing the source sec1 motion.
    // The old action/number pair must not confirm a new cast either.
    for (uint16_t idle : {uint16_t(0x05dc), uint16_t(0x28c9), uint16_t(0x28ec)}) {
        BurstRig1213 r(brute1213);
        r.keys(false,false);
        for (uint32_t m : {70000u,70800u}) {
            r.action(idle,m);
            for (float tick : {0.f,20.f,46.f,64.f,0.f,3.f}) r.step(tick);
            EXPECT_TRUE(!r.request && !r.burst.IsActive() && !r.burst.TotalCasts() &&
                        !ForcedCount(0u) && !ForcedCount(kActionBruteMaul) &&
                        g_w.played_vfx_ids.empty() && r.pd.get_reiryoku()==500.f,
                        "respawn variants never start Brute or force a neutral action");
        }
    }
    {
        BurstRig1213 r(brute1213);
        r.keys(true,true); r.step(45.f);
        r.keys(false,false); r.action(kActionBruteMaul,70800u);
        for (int i=0;i<8;++i) r.step(static_cast<float>(i));
        EXPECT_TRUE(!r.burst.IsActive() && !r.burst.TotalCasts() &&
                    !r.burst.HasActiveSuperArmor(&r.player) && g_w.played_vfx_ids.empty() &&
                    r.pd.get_reiryoku()==500.f, "split08 action with the stock motion must not charge");
    }
    for(auto f:{brute1213,feral1213,phantom1213}) {
        for(int mode=0;mode<9;++mode) {
            BurstRig1213 r(f);
            debitCalls=debitMode=0;
            r.api.summon.fn_sub_reiryoku=&P2MockDebit;
            if(mode==0)r.api.fn_fsm_force_change_action=nullptr;
            if(mode==1)r.api.fn_fsm_force_change_action=+[](void*,uint32_t,uint32_t,float) {
                RaiseException(0xE0000001u,0u,0u,nullptr);
            };
            if(mode==2)r.pd.set_reiryoku(74.9995f);
            if(mode==3) {r.pfsm.set_action_obj(nullptr); r.api.fn_motion_get_frame=nullptr;}
            if(mode==4)r.api.summon.fn_sub_reiryoku=nullptr;
            r.keys(true,true);r.step(45.f);
            EXPECT_TRUE(r.request,"shipping Alt + physical burst reaches controller");
            if(mode==5)r.action(f.entry,f.motion+1);
            if(mode==6)r.action(f.entry,f.motion);
            if(mode==7) {r.pd.set_reiryoku(5.f);r.action(f.entry,f.motion);}
            if(mode==8) {r.action(f.entry,f.motion);r.burst.Reset();}
            r.keys(false,false);
            for(int i=1;i<=5;++i) r.step(mode==6?45.f+i:0.f);
            EXPECT_TRUE(!r.burst.IsActive() && !r.burst.TotalCasts() &&
                        !r.burst.TotalCounterSuccesses() && !r.burst.HasActiveSuperArmor(&r.player),
                        "missing/rejected/stale/mismatched/interrupted actions do not succeed");
            EXPECT_TRUE(!debitCalls && g_w.played_vfx_ids.empty(),"failure never charges or flashes");
            if(mode==2 || mode==4)EXPECT_EQ(ForcedCount(f.entry),0u,"unaffordable or missing debit does not start");
            if(mode==7)EXPECT_EQ(ForcedCount(0),1u,"late affordability failure releases only the owned clip");
        }
        for(debitMode=0;debitMode<4;++debitMode) {
            BurstRig1213 r(f);
            debitCalls=0;r.api.summon.fn_sub_reiryoku=&P2MockDebit;
            r.pd.set_reiryoku(75.f);
            r.keys(true,true);r.step(45.f);r.keys(false,false);
            EXPECT_EQ(debitCalls,0,"debit waits for actual entry");
            r.action(f.entry,f.motion);
            for(int i=0;i<5;++i)r.step(static_cast<float>(i));
            EXPECT_EQ(debitCalls,1,"even silent or partial debits are attempted once only");
            EXPECT_EQ(r.burst.TotalCasts(),debitMode==0?1u:0u,"debit must match before a cast is counted");
            EXPECT_EQ(ForcedCount(0u),debitMode==0?0u:1u,"an unconfirmed debit does not leave mod control behind");
            EXPECT_NEAR(r.pd.get_reiryoku(),debitMode==0?0.f:debitMode==2?37.5f:75.f,.001,
                        "no duplicate charge and no invented refund");
        }
        {
            BurstRig1213 r(f);
            ActionArbiter::BeginFrame(++r.ticks);
            EXPECT_TRUE(ActionArbiter::ForceChangeAction(r.api,&r.player,0u,0u,0.f,ActionCaller::GuardOrCancel),
                        "existing higher-priority claim");
            EXPECT_TRUE(!r.burst.TryTriggerBurstCounter(r.bapi,r.api,r.morph,r.gw,&r.player),
                        "arbitration rejection is not accepted");
            EXPECT_TRUE(!r.burst.IsActive() && r.pd.get_reiryoku()==500.f,"rejected action remains unpaid");
        }
        for(int cause=0;cause<4;++cause) {
            BurstRig1213 r(f);
            r.start(f);
            if(cause==0)r.action(0x07d0u,0u);
            if(cause==1)r.action(f.entry,f.motion+1u);
            if(cause==2)r.api.fn_is_player_grabbed_override=+[](void*){return true;};
            if(cause==3)r.burst.TickFrame(r.bapi,r.api,r.gw,&r.enemy,1.f);
            else r.step(1.f);
            EXPECT_TRUE(!r.burst.IsActive() && !r.burst.IsBurstPromotionActive() &&
                        r.burst.GetIncomingDamageMultiplier(&r.player)==1.f &&
                        !r.burst.HasActiveGrabImmunity(&r.player),"interruption drops cached defenses");
            EXPECT_EQ(ForcedCount(0u),0u,"do not overwrite grab, hit reaction, other motion or another actor");
        }
        {
            BurstRig1213 r(f);
            r.bapi.fn_burst_break_on_defender=nullptr;
            r.start(f);
            if(f.form==BurstForm::Brute)r.step(16.f);
            else {
                (void)r.intercept(false);
                r.step(1.f);
                r.action(f.hit,f.second);r.step(0.f);
            }
            EXPECT_TRUE(!r.burst.TotalCounterSuccesses() && !r.rewards && !r.reactions,
                        "without any hit or defender dispatch, do not claim a counter");
        }
    }
}
void CheckP2Animation() {
    for(auto f:{brute1213,feral1213,phantom1213}) {
        for(auto dt:{2.f,1.f,0.5f}) {
            BurstRig1213 r(f);r.start(f);
            r.step(0.f,0.f); r.step(0.f,std::numeric_limits<float>::quiet_NaN());
            EXPECT_EQ(r.burst.ElapsedFrames(),0u,"invalid delta or pause cannot move a window");
            for(int i=0;i<10;++i)r.step(0.f,dt);
            EXPECT_TRUE(!r.burst.TotalCounterSuccesses(),"hitstop is not contact");
            if(f.form==BurstForm::Brute) {
                r.step(15.99f,dt);
                EXPECT_EQ(r.burst.TotalCounterSuccesses(),0u,"do not scan early before animation 16");
                r.step(16.f,dt);
                EXPECT_EQ(r.burst.TotalCounterSuccesses(),1u,"strike starts at 16");
            } else if(f.form==BurstForm::Feral) {
                r.step(23.99f,dt);
                EXPECT_TRUE(r.burst.IsFeralActiveWindow(),"dash before forward close");
                r.step(24.f,dt);
                EXPECT_TRUE(!r.burst.IsFeralActiveWindow() && r.burst.HasActiveGrabImmunity(&r.player),
                            "counter closes before dodge");
                r.step(25.f,dt);
                EXPECT_TRUE(!r.burst.HasActiveGrabImmunity(&r.player),"dodge closes at 25");
                r.step(44.f,dt); EXPECT_TRUE(!r.burst.IsActive(),"forward dash completes");
            } else {
                r.step(18.99f,dt);EXPECT_TRUE(r.burst.IsPhantomParryWindow(),"parry remains open through 18");
                r.step(19.f,dt);EXPECT_TRUE(r.burst.Phase()==BurstCounterPhase::PhantomGuard &&
                    r.burst.IsPhantomParryWindow() &&
                    r.burst.GetIncomingDamageMultiplier(&r.player)==0.f,"Wave 7 guard replaces parry at 19 with full Red Burst window");
                r.step(30.f,dt);EXPECT_TRUE(!r.burst.IsActive(),"tap completes at 30");
            }
        }
        {
            BurstRig1213 r(f);r.start(f);
            for(int i=0;i<120;++i)r.step(0.f);
            EXPECT_TRUE(!r.burst.IsActive() && !r.burst.TotalCounterSuccesses(),"persistent freeze releases defenses");
        }
        {
            BurstRig1213 r(f);r.start(f);
            for(int i=1;i<=3;++i) r.step(-1.f);
            EXPECT_TRUE(!r.burst.IsActive(),"missing clock expires after grace");
        }
        {
            BurstRig1213 r(f);r.start(f);
            if(f.form==BurstForm::Brute) {
                r.step(42.f);EXPECT_EQ(r.burst.TotalCounterSuccesses(),0u,"do not scan past end");
            } else {
                r.red=false;
                EXPECT_TRUE(!r.intercept(false,false) && !r.burst.TotalCounterSuccesses(),"non-red hit cannot count");
            }
        }
    }
}
static std::vector<std::string> formEvents;
static void P2Capture(const char* line) noexcept {
    if(std::strstr(line,"[BURST FORM]"))formEvents.emplace_back(line);
}
template<class Snapshot>
constexpr bool PhysicalHoldAvailable = requires(Snapshot raw) { raw.burst_held; raw.burst_held_valid; };

void P2InputAndOwnership() {
    UiSharedBridge bridge{};
    OwnedSoulCoreInventory inventory{};
    LoadoutStore loadout{};
    for(auto f:{brute1213,feral1213,phantom1213}) for(auto dev:{kRawDeviceKbm,kRawDevicePS,kRawDeviceXbox}) {
        const auto initial=f.form==BurstForm::Brute?feral1213:brute1213;
        BurstRig1213 r(initial);
        formEvents.clear();
        r.burst.Configure(r.cfg,&P2Capture);
        ShrineMenuAction menu{};
        menu.kind=ShrineMenuAction::Kind::SetBurstForm;
        menu.burst_form=f.form;
        bridge.PushMenuAction(menu);
        for(const auto& update:bridge.DrainMenuActions())
            EXPECT_TRUE(loadout.ApplyShrineAction(update,inventory),"shrine accepts each form");
        LoadoutStore loaded{};
        EXPECT_TRUE(loaded.LoadFromText(loadout.SerializeToJson()),"in-memory loadout round trip");
        r.burst.SetActiveForm(loaded.State().burst_form);
        r.burst.SetActiveForm(loaded.State().burst_form);
        EXPECT_TRUE(r.burst.ActiveForm()==f.form && formEvents.size()==1u,
                    "effective form changes log once even when loadout refresh repeats");
        auto key=[&](bool pressed,bool held,bool logical_b=false) {
            PhysicalInputSnapshot k{};
            k.active_device=dev;k.resolved=true;
            if(dev==kRawDeviceKbm) {
                k.kbm_mod_held=k.kbm_burst_held=held;
                k.kbm_mod_pressed=k.kbm_burst_pressed=k.kbm_any_edge=pressed;
            } else {
                k.gp_lt_held=k.gp_b_held=held;
                k.gp_lt_pressed=k.gp_b_pressed=k.gp_any_edge=pressed;
            }
            uint64_t down[4]{},tap[4]{};
            if(logical_b)SetInputBit(down,kInputCodeB);
            r.gw.ProcessPlayerInputFrame(down,tap,false,false,r.cfg,&k,GsTriggerMode::DedicatedLtRt,1100u+r.ticks*8u);
        };
        key(true,true);r.step(30.f);
        EXPECT_TRUE(r.request && r.accepted && ForcedCount(f.entry)==1u,"physical input selects the saved action");
        r.burst.SetActiveForm(initial.form);
        key(false,true);r.action(f.entry,f.motion);r.step(0.f);
        EXPECT_TRUE(!r.request && r.burst.TotalCasts()==1u && r.burst.LastForcedActionCode()==f.entry,
                    "refresh does not change the in-flight form");
        EXPECT_TRUE(!r.burst.TryTriggerBurstCounter(r.bapi,r.api,r.morph,r.gw,&r.player),
                    "repeated edge cannot restart entry");
        if(f.form==BurstForm::Phantom && PhysicalHoldAvailable<LiveRawInputSnapshot>) {
            r.step(29.f);r.action(0u,0u);r.step(0.f);
            EXPECT_TRUE(r.burst.Phase()==BurstCounterPhase::PhantomHold,"physical hold survives native guard exit");
            key(false,false,true);r.step(0.f);
            EXPECT_TRUE(r.burst.Phase()==BurstCounterPhase::PhantomRelease,
                        "physical release wins over an unrelated logical B");
        }
        EXPECT_EQ(ForcedCount(f.entry),1u,"held input never issues a second request");
        EXPECT_NEAR(r.pd.get_reiryoku(),425.f,.001,"selection plus hold charged exactly once");
    }
    std::printf("Physical hold snapshot in gateway: %s\n",
        PhysicalHoldAvailable<LiveRawInputSnapshot>?"available, tested":"absent, logical fallback only");
    for(auto f:{feral1213,phantom1213}) {
        BurstRig1213 r(f);
        r.start(f);
        r.red=false;
        EXPECT_TRUE(!r.intercept(false,false) && !r.intercept(true,false) && !r.burst.HasPendingRetaliation(),
                    "non-red contact must not intercept on either route");
        r.red=true;
        EXPECT_TRUE(r.intercept(false) && r.intercept(true),"same contact can reach both original callbacks");
        r.step(1.f);r.action(f.hit,f.second);r.step(0.f);
        EXPECT_TRUE(r.burst.TotalCounterSuccesses()==1 && r.reactions==1 && r.rewards==1 && ForcedCount(f.hit)==1,
                    "both callbacks together still confirm one reaction and one reward");
        r.burst.Reset();r.step(2.f);
        EXPECT_TRUE(!r.burst.HasPendingRetaliation() && !r.burst.IsActive(),"reset clears paid and pending state");
    }
    for(auto f:{brute1213,feral1213,phantom1213}) {
        BurstRig1213 r(f);
        r.keys(true,true);r.step(30.f,2.f);
        r.keys(false,false);r.action(f.entry,f.motion);
        r.step(30.f,2.f);
        EXPECT_TRUE(r.burst.IsActive() && !r.burst.HasActiveSuperArmor(&r.player),"old sample on slow host still waits");
        r.step(0.f,2.f);
        EXPECT_TRUE(r.burst.TotalCasts()==1 && ForcedCount(f.entry)==1,"sample checked before slow-tick expiry");
    }
    {
        BurstRig1213 r(brute1213);
        r.action(brute1213.entry,brute1213.motion);
        for(int i=1;i<=80;++i)r.step(static_cast<float>(i));
        r.step(2.f);
        EXPECT_TRUE(g_w.cancel_trace.empty(),"idle observer does not claim an unrelated action");
    }
}
void TestBurstDescriptor1213() {
    for (auto f:{feral1213,phantom1213}) for(bool reader:{false,true}) for(bool secondary:{false,true}) {
        for(int outcome=0;outcome<4;++outcome) {
            BurstRig1213 r(f,reader);
            r.start(f);
            EXPECT_TRUE(r.intercept(secondary),"red contact accepted at startup");
            EXPECT_TRUE(r.burst.HasPendingRetaliation() && r.burst.TotalCounterSuccesses()==0 &&
                        !r.rewards && !r.reactions,"observed descriptor always requires a real follow-up");
            if(outcome==2)r.action(1u,0u);
            if(outcome==3)r.enemy_node=nullptr;
            r.step(1.f);
            if(outcome<2) {
                EXPECT_EQ(r.burst.LastForcedActionCode(),f.hit,"counter-specific action was requested");
                EXPECT_TRUE(r.burst.IsActive() && !r.burst.HasActiveSuperArmor(&r.player),
                            "pending follow-up gives no reward");
                r.action(f.hit,outcome==0?f.second:f.motion);
                for(int i=0;i<3;++i)r.step(0.f);
            }
            EXPECT_EQ(r.burst.TotalCounterSuccesses(),outcome==0?1u:0u,"only the correct live follow-up counts");
            EXPECT_EQ(r.rewards,outcome==0?1:0,"native fallback award is not duplicated");
            EXPECT_EQ(r.reactions,outcome==0?1:0,"invalid follow-ups do not call reaction");
            EXPECT_NEAR(r.pd.get_reiryoku(),425.f,.001,"one original cost even after expiry or interruption");
        }
    }
}

void TestReplayEdge1213() {
    for(int mode=0;mode<5;++mode) {
        BurstRig1213 r(brute1213);
        if(mode==0) {
            // Complete the same Brute action without a red contact.
            r.red=false; r.start(brute1213); r.red=false;
            for(int i=1;i<=90;++i)r.step(static_cast<float>(i));
        } else {
            r.maul();
            for(int i=1;i<=24;++i)r.step(12.f+static_cast<float>(i));
            // Advance playback past 41f so replay detection threshold (previous >= 41) is armed cleanly.
            r.step(45.f);
        }
        EXPECT_TRUE(!r.burst.IsActive(),"timed phase ended");
        g_w.cancel_trace.clear();
        if(mode==2)r.burst.Reset();
        if(mode==3) {r.action(1u,0u);r.step(0.f);r.action(brute1213.entry,brute1213.motion);}
        if(mode==4) {r.keys(true,true);r.step(67.f);r.keys(false,false);g_w.cancel_trace.clear();}
        r.step(2.f);
        EXPECT_TRUE(g_w.cancel_trace.size()==(mode<2?1u:0u),"unpaid rewind across natural expiry only");
        if(mode<2) {
            EXPECT_TRUE(!g_w.cancel_trace.empty() && g_w.cancel_trace[0]=="ForceChange:0",
                        "unpaid rewind releases only the same Brute motion");
            for(int i=1;i<=130;++i)r.step(static_cast<float>(i%65));
            EXPECT_EQ(g_w.cancel_trace.size(),1u,"one neutral request per continuous replay");
        }
        EXPECT_EQ(r.burst.TotalCasts(),mode==4?2u:1u,"paid restart is distinguished from free replay");
    }
}

void TestIndependentTimers1213() {
    for(float dt:{2.f,1.f,.5f}) {
        BurstRig1213 r(brute1213);
        r.maul();
        const int steps=static_cast<int>(24.f/dt);
        for(int i=1;i<steps;++i)r.step(i==3?-1.f:12.f+i*dt,dt);
        EXPECT_TRUE(r.burst.Phase()==Phase1213::CounterSuccess,"real-time success not shortened by a missing sample");
        r.step(36.f,dt);
        EXPECT_TRUE(!r.burst.IsActive() && !r.burst.HasActiveSuperArmor(&r.player),
                    "one missing animation sample never prolongs 24 real frames");
    }
    BurstRig1213 p(phantom1213);
    p.start(phantom1213,true);
    p.step(29.f); p.step(30.f);
    EXPECT_TRUE(p.burst.Phase()==Phase1213::PhantomHold,"Phantom is holding at entry to the independent clock");
    p.keys(false,false); p.step(-1.f);
    EXPECT_TRUE(p.burst.Phase()==Phase1213::PhantomRelease && !p.burst.HasActiveSuperArmor(&p.player),
                "release observed immediately despite missing frame data");
    for(int i=1;i<=12;++i)p.step(i==5?-1.f:30.f);
    EXPECT_TRUE(!p.burst.IsActive(),"twelve release frames are measured in real time");
}

static std::vector<std::string> observations1213;

void capture1213(const char* line) noexcept {
    if(std::strstr(line,"[BURST MOTION]") || std::strstr(line,"[BURST VFX]")) observations1213.emplace_back(line);
}
int occurrences1213(const char* a,const char* b="",const char* c="") {
    return static_cast<int>(std::count_if(observations1213.begin(),observations1213.end(),[&](const auto& line){
        return line.find(a)!=std::string::npos && line.find(b)!=std::string::npos && line.find(c)!=std::string::npos;
    }));
}

void TestObservations1213() {
    for(bool enabled:{false,true}) for(auto f:{brute1213,feral1213,phantom1213}) for(bool jump:{false,true}) {
        observations1213.clear();
        BurstRig1213 r(f);
        static uint8_t s_obs_em[16]{};
        static void* s_obs_em_ptr = s_obs_em;
        if (enabled) {
            r.api.p_g_effect_manager = &s_obs_em_ptr;
            r.api.fn_effect_spawn_param_init = +[](void* p) noexcept -> void* { std::memset(p, 0, 0x60u); return p; };
            r.api.fn_effect_mgr_spawn_on_char = +[](void*, uint32_t* out_h, uint32_t, const void*, void*, void*) noexcept -> uint32_t* {
                if (out_h) *out_h = 0x42u;
                return out_h;
            };
        }
        r.cfg.enable_debug_log=enabled;
        r.burst.Configure(r.cfg,&capture1213);
        r.start(f);
        const bool brute=f.form==BurstForm::Brute;
        if(!brute) {
            EXPECT_TRUE(r.intercept(false),"request the form-specific motion");
            r.step(1.f); // the entry advances, then requests the follow-up
            r.action(f.hit,f.second);
            r.step(0.f);
            EXPECT_EQ(r.burst.TotalCounterSuccesses(),1u,"follow-up accepted by first sample");
        } else r.red=false;
        const char* id=brute?"motion=99700":f.form==BurstForm::Feral?"motion=25011":"motion=8140";
        const float window=brute?18.f:f.form==BurstForm::Feral?8.f:6.f;
        const float end=brute?40.f:f.form==BurstForm::Feral?26.f:22.f;
        r.step(0.f,.5f);r.step(-1.f,.5f);r.step(0.f,.5f);r.step(1.f,.5f);r.step(1.f,.5f);
        r.step(window-.25f);
        r.step(jump?end:window);r.step(jump?end:window);
        r.step(end);
        EXPECT_NEAR(r.pd.get_reiryoku(),425.f,.001,"observations cannot spend again");
        EXPECT_EQ(r.burst.TotalCounterSuccesses(),brute?0u:1u,"a window observation is not a contact");
        if(enabled) {
            EXPECT_EQ(occurrences1213(id,"event=observed","request60=1.000"),1,"request-to-observation measured per clip");
            EXPECT_EQ(occurrences1213(id,"event=first_advance","request60=3.000"),1,"no first advance during pause, held or missing samples");
            EXPECT_EQ(occurrences1213(id,"event=window_sample","cast=1 "),jump?0:1,"one observed window maximum");
            EXPECT_EQ(occurrences1213(id,"event=window_skipped","cast=1 "),jump?1:0,"skip is not a sampled hit window");
            EXPECT_TRUE(occurrences1213("[BURST VFX]","cast=1 ","dispatched=1")>0,"VFX requests trace the originating cast");
            EXPECT_EQ(occurrences1213("event=observed"),brute?1:2,"entry and counter clips are distinct");
            EXPECT_EQ(occurrences1213("event=first_advance"),brute?1:2,"each active clip advances once in the trace");
        } else {
            EXPECT_TRUE(observations1213.empty(),"no motion stream with diagnostics disabled");
        }
    }
    observations1213.clear();
    for (int reason=0;reason<4;++reason) {
        BurstRig1213 probe(brute1213,true,reason!=0);
        observations1213.clear();
        static uint8_t s_pr_em[16]{};
        static void* s_pr_em_ptr = s_pr_em;
        static int s_pr_raw_spawns = 0;
        s_pr_raw_spawns = 0;
        probe.cfg.enable_debug_log = true;
        probe.burst.Configure(probe.cfg,&capture1213);
        if (reason != 0) {
            probe.api.p_g_effect_manager = &s_pr_em_ptr;
            probe.api.fn_effect_spawn_param_init = +[](void* p) noexcept -> void* { std::memset(p, 0, 0x60u); return p; };
        }
        if (reason == 2) {
            probe.api.fn_effect_mgr_spawn_on_char = +[](void*, uint32_t*, uint32_t, const void*, void*, void*) noexcept -> uint32_t* {
                RaiseException(0xE0000001u, 0u, 0u, nullptr);
                return nullptr;
            };
        } else if (reason == 3) {
            probe.api.fn_effect_mgr_spawn_on_char = +[](void*, uint32_t* out_h, uint32_t, const void*, void*, void*) noexcept -> uint32_t* {
                ++s_pr_raw_spawns;
                if (out_h) *out_h = 0x77u;
                return out_h;
            };
        }
        probe.start(brute1213);
        EXPECT_EQ(occurrences1213("[BURST VFX]","stage=cast",reason==3?"dispatched=1":"dispatched=0"),1,
                  "Wave 7 Brute cast G1E request explains its own dispatch status");
        EXPECT_EQ(s_pr_raw_spawns,reason==3?1:0,"no substitute effect on dispatch failure");
        EXPECT_TRUE(g_w.played_vfx_ids.empty(),"Wave 7 Brute never fires blinding vanilla PlayBurstVfx");
    }
    observations1213.clear();
    BurstRig1213 no_clock(feral1213,false);
    no_clock.cfg.enable_debug_log=true;
    no_clock.burst.Configure(no_clock.cfg,&capture1213);
    no_clock.start(feral1213);
    no_clock.step(1.f);no_clock.step(4.f);
    EXPECT_TRUE(occurrences1213("[BURST MOTION]")==0,"no animation observation fabricated from a fallback timer");
    observations1213.clear();
    BurstRig1213 stale(brute1213);
    stale.cfg.enable_debug_log=true;
    stale.burst.Configure(stale.cfg,&capture1213);
    stale.keys(true,true);stale.step(45.f);
    stale.keys(false,false);stale.action(brute1213.entry,brute1213.motion);
    stale.step(46.f);stale.step(47.f);stale.step(48.f);
    EXPECT_TRUE(observations1213.empty() && !stale.burst.IsActive(),"unconfirmed moving old clock never produces a new clip or VFX");
}
} // namespace

int main(int argc,char** argv) {
    P2InputAndOwnership();
    CheckP2Failures();
    CheckP2Animation();
    TestBurstDescriptor1213();
    TestReplayEdge1213();
    TestIndependentTimers1213();
    TestObservations1213();
    std::printf("P2 counter regressions: %d/%d (%d failed)\n",g_tests_passed,g_tests_run,g_tests_failed);
#ifdef YMR_P2_RELATED
    if(argc==2 && std::strcmp(argv[1],"--related")==0) {
        TestV3BurstCounterEngine();
        TestV4AnimatedBurstCounterAndIntercept();
        TestP2LegacyDispatchCases();
        std::printf("with related counter checks: %d/%d (%d failed)\n",g_tests_passed,g_tests_run,g_tests_failed);
    }
#else
    (void)argc; (void)argv;
#endif
    return g_tests_failed?1:0;
}
