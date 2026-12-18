// Offline fixture only. Calls the actual compiled C1 callback functions in their own translation unit.
// No game process, linked hooks, input injection, on-disk configuration or real session.
#include "plugin_main.cpp"
#include "combat_hud_renderer.hpp"
#include "rows.hpp"
#include <thread>
#include <memory>

namespace {
using c1style::Id;
int tests=0;
#define REQUIRE(cond) do { if (!(cond)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#cond); std::exit(1); } } while (0)
void passed(const char* label) { std::printf("PASS %s\n",label); ++tests; }
template<std::size_t N> struct alignas(16) Block {
    std::array<unsigned char,N> bytes{};
    Id id() const { return reinterpret_cast<Id>(bytes.data()); }
    template<class T> void put(std::size_t i,T v) {
        REQUIRE(i+sizeof(T)<=N);
        std::memcpy(bytes.data()+i,&v,sizeof(T));
    }
};
struct Actor {
    Block<0xb100> actor{};
    Block<0x2e00> status{};
    Block<0x100> logic{}, object{}, coll{}, team{};
    Block<0x1800> ctrl{};
    Block<0x150> row{};
    void act(RowSample r) {
        object.put(0,static_cast<std::uint32_t>(r.code));
        row.put(0x0c,r.code); row.put(0x20,r.motion);
        row.put(0xdc,r.skill); row.put(2,r.flags); row.put(0xf8,r.flags_f8);
    }
    void init(float x) {
        *this=Actor{};
        actor.put(0x3b0,logic.id()); actor.put(0x3a0,status.id()); actor.put(0x110,x);
        actor.put(0xc0,coll.id()); actor.put(0xb0,team.id()); logic.put(8,ctrl.id()); ctrl.put(0xe8,object.id());
        object.put(0x20,row.id()); status.put(0x58,1000000ll); status.put(0x50,1000000ll);
        act(idle);
    }
    void setHp(std::int64_t hp) { status.put(0x58,hp); }
    std::int64_t hp() const { return c1style::native::At<std::int64_t>(status.id(),0x58); }
    Id hpObj() const { return status.id()+0x38; }
    Id id() const { return actor.id(); }
};
Actor player0,enemy,ally;
Block<0x300> hit;
Block<0x80> session;
Id session_id{};
void* root=&enemy;
bool menu=false, grabbed=false, present=true;
void* __fastcall GetPlayer(std::uint32_t n) { return !n && present ? player0.actor.bytes.data() : nullptr; }
void* __fastcall Sources(void* actor) { return actor; }
void* __fastcall Enemies(void* actor_root,void* range) {
    REQUIRE(actor_root==root);
    auto** slots=static_cast<void**>(range); slots[0]=enemy.actor.bytes.data()+0xe0; return range;
}
void __fastcall Begin(void* it,void* first,void*) { *static_cast<void**>(it)=first; }
void __fastcall Next(void* it) { *static_cast<void**>(it)=nullptr; }
bool __fastcall Menu() { return menu; }
bool Grabbed(void*) { return grabbed; }

void clear() {
    g_style.Clear(); g_style_rank={}; g_style_view={};
    player0.init(0.f); enemy.init(115.f); ally.init(80.f);
    enemy.team.put(0x10,1);
    player0.ctrl.put(0xe0,player0.id());
    player0.status.put(0x15c,100.f);
    player0.status.put(0x160,100);
    player0.status.put(0x164,120);
    hit={}; session={}; session_id=session.id(); g_style_session_slot=reinterpret_cast<Id>(&session_id);
    g_living99.Bind(g_style_session_slot);
    g_api.summon.fn_get_local_player=&GetPlayer;
    g_api.fn_ui_is_open_main_menu=&Menu;
    g_api.fn_is_player_grabbed_override=&Grabbed;
    menu=grabbed=false; present=true;
    g_burst_api.p_g_actor_root=&root;
    g_burst_api.fn_get_enemy_list=&Enemies;
    g_burst_api.fn_enemy_iter_begin=&Begin;
    g_burst_api.fn_enemy_iter_next=&Next;
    g_burst_api.fn_hit_result_resolve_owner=&Sources;
    g_style_ready.store(true);
    g_config.enable_combat_hud=true;
    g_arbiter_tick_id=0;
}
void tick(float dt=1.f) {
    g_last_inv_fp=1; g_inv_poll_counter=1;
    g_active_combat_style=yokai::ProxyMorphController::ReadPlayerCombatStyle(GetPlayer(0));
    g_has_synced_combat_style=true;
    std::uint32_t playing=1;
    SafetyHookContext context{};
    context.rsi=reinterpret_cast<Id>(&playing);
    context.xmm6.f32[0]=dt;
    OnGameMainTickMidHook(context);
}
void initial() {
    clear(); tick();
    REQUIRE(g_style_rank.frame==1 && g_style_rank.player==player0.id());
    REQUIRE(g_style_rank.For(g_arbiter_tick_id,player0.id())==-1);
}
SafetyHookContext slot(Actor& a,Actor& target,int raw) {
    hit.put(0x150,static_cast<unsigned char>(1));
    hit.put(0x198,a.id()); hit.put(0x1c8,target.id());
    SafetyHookContext c{};
    c.rbx=hit.id(); c.r13=hit.id(); c.rsi=target.hpObj(); c.rdx=static_cast<Id>(raw);
    return c;
}
void debit(Actor& a,Actor& target,int hp,int raw=100) {
    auto c=slot(a,target,raw);
    const auto copy=c;
    BeforeCombatHp(c);
    REQUIRE(!std::memcmp(&copy,&c,sizeof(c)));
    target.setHp(target.hp()-hp); // synthetic game-side settlement
    AfterCombatHp(c);
    REQUIRE(!std::memcmp(&copy,&c,sizeof(c)));
}
void witness(SafetyHookContext& c,unsigned int category=1,int wrong=0) {
    auto base=g_style_session_slot-0x4A3CB80;
    Block<0x80> stack{};
    stack.put(0x28,base+0x68283a+(wrong==1)); stack.put(0x58,base+0x92b8d2+(wrong==2));
    c.rsp=stack.id(); c.rdi=c.rbx+(wrong==3); c.r10=player0.ctrl.id()+(wrong==4); c.r11=category;
    const auto copy=c;
    OnEa1Reason(c);
    REQUIRE(!std::memcmp(&copy,&c,sizeof(c)));
}
void reject(bool accepted=false,Actor* source=&enemy,unsigned int category=1,int wrong=0) {
    auto c=slot(*source,player0,0);
    if (wrong!=5) witness(c,category,wrong);
    c.rax=accepted ? 1u : 0u;
    const auto copy=c;
    OnHitResultCanHitGateMidHook(c);
    REQUIRE(!std::memcmp(&copy,&c,sizeof(c)));
}
const auto& state() { return g_style.state(); }
void noDodge() { REQUIRE(!state().dodges && !state().perfectEvades && !state().lastSecDodges && !state().counterAvoids); }
void prepare(RowSample row=sam_dodge, bool ninja=false, float distance=115.f) {
    clear(); enemy.actor.put(0x110,distance); enemy.act(slash); enemy.coll.put(0x10,1ull);
    player0.status.put(0x2470,ninja ? 1u : 0u); tick();
    player0.act(row); player0.ctrl.put(0xea5,static_cast<unsigned char>(1));
}
void close_window() {
    enemy.coll.put(0x10,0ull);
    player0.ctrl.put(0xea5,static_cast<unsigned char>(0)); player0.act(idle); tick();
}

void layout() {
    const std::uint32_t size=0x567b000u;
    std::vector<unsigned char> image(size);
    std::ifstream text(std::filesystem::path(LR"(<REPO_ROOT>\DLC2_v301\runtime_code_v302\text.bin)"),std::ios::binary);
    REQUIRE(text.is_open());
    for (const Id n : {0x322480u,0x32be50u,0x931470u,0xa97408u,0x682820u,0x68284cu,0x682831u,0x92b8c7u,0x68288cu,
                       0xa0e003u,0x262c6a1u,0x71a169u,0x71acbdu,0x71a61fu,0x71a0a8u,0x3eba53u,0x71ab89u,
                       0x1cbb2bcu,0x1cbb37cu,0xb0a216u,0x931397u,0x9313c9u,0xb0a20cu,0xb0a673u,0x3eba6du,
                       0x1cbb354u,0x71a594u,0xb0a644u,0x3dc410u,0x3dd9b8u}) {
        text.seekg(static_cast<std::streamoff>(n-0x1000)); text.read(reinterpret_cast<char*>(image.data()+n),48);
        REQUIRE(text.good());
    }
    const Id base=reinterpret_cast<Id>(image.data());
    REQUIRE(c1style::native::SettlementLayout(base,0x4A3CB88u));
    REQUIRE(!c1style::native::SettlementLayout(base,0x4A3CB87u));
    for (const Id n : {0x322480u,0x32be50u,0x93147fu,0x931486u,0x93148bu,0xa97408u,0x682820u,0x68284cu,0x682831u,0x92b8c7u,0x682896u}) {
        image[n]^=1; REQUIRE(!c1style::native::SettlementLayout(base,0x4A3CB88u)); image[n]^=1;
    }
    REQUIRE(c1living::MatchesBuild(base,size));
    REQUIRE(!c1living::MatchesBuild(base,0x52fb000u));
    REQUIRE(c1living::FeeLayout(base,size));
    for (const Id n : {0xa0e003u,0x262c6a1u,0x322484u,0x32be50u,0x71a169u,0x71acbdu,0x71a61fu,0x71a0a8u,0x3eba53u,0x71ab89u,
                       0x1cbb2bcu,0x1cbb37cu,0xb0a216u,0x931397u,0x9313c9u,0xb0a20cu,0xb0a673u,0x3eba6du,
                       0x1cbb354u,0x71a594u,0xb0a644u,0x3dc410u,0x3dd9b8u}) {
        image[n]^=1; REQUIRE(!c1living::FeeLayout(base,size)); image[n]^=1;
    }
    passed("v3.0.2.0 style99 + living99 snapshots and 34 modified-site negatives");
}
void hits() {
    initial(); player0.act(slash); tick(); tick();
    REQUIRE(!state().active && !state().hits); passed("idle and a whiff");
    auto c=slot(player0,enemy,70); BeforeCombatHp(c); AfterCombatHp(c); tick();
    REQUIRE(!state().hits); passed("positive quoted damage, HP unchanged");
    debit(ally,enemy,90); tick(); REQUIRE(!state().hits); passed("companion hit");
    debit(player0,ally,90); tick(); REQUIRE(!state().hits); passed("friendly target");
    debit(player0,enemy,90); tick(); REQUIRE(state().hits==1 && state().countedHits==1);
    REQUIRE(g_style_rank.For(g_arbiter_tick_id,player0.id())==0);
    REQUIRE(g_style_view.feedback.hits==1 && g_style_view.rank==0 && g_style_view.bar>0);
    REQUIRE(enemy.hp()==999820); passed("direct C1 hit, exact receipt and rank D");
    AfterCombatHp(c); tick(); REQUIRE(state().hits==1); passed("duplicate callback without an opening");
    initial(); player0.act(slash); enemy.team.put(0x10,0); debit(player0,enemy,5); tick();
    REQUIRE(!state().hits); passed("roster actor changed to same team between ticks");
    initial(); player0.act(slash); enemy.team.put(0x10,-1); debit(player0,enemy,5); tick();
    REQUIRE(!state().hits); passed("unknown target team");
    initial(); player0.act(slash); const auto before=enemy.hp(); debit(player0,enemy,30);
    enemy.setHp(before); debit(player0,enemy,30); tick();
    REQUIRE(state().hits==1); passed("same hit serial and original HP range replayed");
    initial(); player0.act(slash); debit(player0,enemy,40); debit(player0,enemy,40); tick();
    REQUIRE(state().hits==2 && g_style_view.feedback.hits==2); passed("two same-frame distinct HP ranges");
    initial(); player0.act(blade); tick(); REQUIRE(!state().maHits && !state().hits);
    debit(player0,enemy,80); debit(player0,enemy,80); tick();
    REQUIRE(state().hits==2 && state().maHits==1 && g_style_view.martial_bonus==SM_MA_PTS);
    passed("D12 Zantetsuken, one martial bonus on two paid contacts");
    initial(); player0.act(staff); tick(); debit(player0,enemy,15); tick();
    player0.act(staff2); tick(); debit(player0,enemy,40); tick();
    REQUIRE(state().hits==2); passed("splitstaff action pair 6298 and 6299");
    initial(); player0.act(slash); debit(player0,enemy,90); player0.act(blade); tick();
    REQUIRE(state().hits==1 && !state().maHits); passed("switching action cannot steal a prior hit");
    initial(); player0.act(slash); auto wrong=slot(player0,enemy,40); wrong.rsi=ally.hpObj();
    BeforeCombatHp(wrong); AfterCombatHp(wrong); tick(); REQUIRE(!state().hits && !g_style_rank.trusted);
    passed("mismatched target and HP object");
    initial(); player0.act(slash); c=slot(player0,enemy,40);
    BeforeCombatHp(c); enemy.setHp(enemy.hp()-40); ++c.r13; AfterCombatHp(c); tick();
    REQUIRE(!state().hits && !g_style_rank.trusted); passed("mismatched closing contact");
    initial(); player0.act(slash); debit(player0,enemy,40,15); tick(); REQUIRE(!state().hits);
    passed("actual debit exceeds raw quote");
    initial(); player0.act(slash); debit(player0,enemy,90); debit(enemy,player0,10); debit(enemy,player0,10); tick();
    REQUIRE(state().hits==1 && state().damaged==1); passed("two incoming settlements, one damage penalty");
    initial(); player0.act(slash); for (int i=0;i<65;++i) debit(player0,enemy,1); tick();
    REQUIRE(!state().hits && !g_style_rank.trusted); passed("batch overflow cannot partially advance");
    initial(); player0.act(slash); debit(player0,enemy,85); tick(); REQUIRE(state().hits==1);
    std::thread other([]{ debit(player0,enemy,30); }); other.join(); tick();
    REQUIRE(!g_style_rank.trusted && !state().hits); passed("foreign callback suppresses ambiguous frame");
}
void defense() {
    prepare(); reject(false,&enemy,4); tick(); close_window(); noDodge();
    passed("EA1 bypass category 4");
    for (int i=1;i<=5;i++) {
        prepare(); reject(false,&enemy,1,i); tick(); close_window(); noDodge();
        passed(i==1?"wrong immediate caller":i==2?"wrong outer caller":i==3?"wrong hit":
               i==4?"wrong defender":"merged CanHit refusal without EA1 witness");
    }
    prepare(); tick(); close_window(); noDodge(); passed("dodge row and nearby open hitbox without contact");
    prepare(); reject(); reject(); tick(); noDodge(); tick(); noDodge(); close_window();
    REQUIRE(state().dodges==1 && state().perfectEvades==0 && g_style_view.feedback.defense==c1style::DefenseLabel::IFrame);
    tick(); REQUIRE(state().dodges==1); passed("Samurai, close once after repeated rejections");
    prepare(ninja_evade,true); reject(); tick(); close_window();
    REQUIRE(state().perfectEvades==1 && state().dodges==0); passed("Ninja Evade row");
    prepare(staff_evade,true); reject(); tick(); close_window();
    REQUIRE(state().perfectEvades==1); passed("Ninja splitstaff Evade row");
    prepare(ninja_dodge,true); reject(); tick(); close_window(); noDodge(); passed("Ninja normal step is not Perfect Evade");
    prepare(); reject(true); tick(); close_window(); noDodge(); passed("engine accepted contact");
    prepare(); reject(false,&ally); tick(); close_window(); noDodge(); passed("non-enemy declined contact");
    prepare(); enemy.team.put(0x10,0); reject(); tick(); close_window(); noDodge();
    passed("friendly actor left in roster");
    prepare(); enemy.actor.put(0x110,175.f); reject(); tick(); close_window(); noDodge();
    passed("distance at rejected contact overrides previous-frame position");
    prepare(); enemy.coll.put(0x10,0ull); reject(); tick(); close_window(); noDodge();
    passed("rejected contact with no open enemy collider");
    prepare(); reject(); tick(); enemy.setHp(0); close_window(); noDodge();
    passed("lost enemy cannot close a window successfully");
    prepare(); enemy.act(blade); reject(); tick(); tick(); noDodge(); close_window();
    REQUIRE(state().dodges==1); passed("attacker changed move before declined contact");
    prepare(); player0.ctrl.put(0xea5,static_cast<unsigned char>(0)); reject(); tick(); close_window(); noDodge();
    passed("no native avoidance bit");
    prepare(); player0.ctrl.put(0xea9,static_cast<unsigned char>(1)); reject(); tick(); close_window(); noDodge();
    passed("guard in the dodge window");
    prepare(); reject(); tick(); player0.ctrl.put(0xea9,static_cast<unsigned char>(1)); close_window(); noDodge();
    passed("guard on closing frame");
    prepare(); reject(); tick(); debit(enemy,player0,15); close_window(); noDodge();
    REQUIRE(state().damaged==1); passed("real debit on closing frame");
    prepare(); reject(); tick(); player0.setHp(player0.hp()-10); close_window(); noDodge();
    REQUIRE(state().damaged==0); passed("unattributed HP loss vetoes dodge but gives no damage penalty");
    prepare(); reject(); tick(); grabbed=true; close_window(); noDodge(); passed("native grab veto");
    prepare(); reject(); tick(); menu=true; close_window(); noDodge(); REQUIRE(!g_style_rank.trusted);
    passed("menu during window");
    prepare(); player0.actor.put(0xabd0,static_cast<unsigned char>(1)); reject(); tick(); close_window(); noDodge();
    passed("no-hit mode");
    prepare(sam_dodge,false,150.5f); reject(); tick(); close_window(); noDodge(); passed("outside native scoring radius");
    prepare(slash); reject(); tick(); close_window(); noDodge(); passed("attack action with immunity bit");
    prepare(); auto gate=slot(enemy,player0,0); witness(gate);
    g_style.Gate(g_burst_api,gate.rbx,false,true); tick(); close_window();
    noDodge(); passed("C1 burst or morph owns the defense");
    initial(); debit(enemy,player0,50); tick(); tick(); player0.act(sam_dodge);
    enemy.act(slash); enemy.coll.put(0x10,1ull);
    player0.ctrl.put(0xea5,static_cast<unsigned char>(1)); reject(); tick(); close_window(); noDodge();
    passed("hurt chain and immediate get-up");
}

void ranks_and_hud() {
    initial(); player0.act(blade); debit(player0,enemy,55); tick();
    yokai::UiSharedBridge bridge; yokai::UiDrawList draw; yokai::CombatHudRenderer hud;
    auto snap=g_ui_bridge.CopyFrameSnapshot();
    REQUIRE(snap.in_gameplay && snap.hud_enabled && snap.style.rank==0 && snap.style.feedback.hits==1);
    auto rendered=[&](int rank) {
        draw.Clear(1920.f,1080.f);
        (void)hud.Render(draw,bridge,snap,1920.f,1080.f,1.f/60.f);
        unsigned meters=0;
        for (const auto& cmd:draw.Commands()) {
            REQUIRE(cmd.text.find("华丽度评分")==std::string::npos);
            if (cmd.texture_key!=yokai::UiDrawList::kMeter) continue;
            ++meters;
            REQUIRE(cmd.kind==yokai::UiDrawCommand::Kind::Quad);
            REQUIRE(cmd.rect.w==702.f && cmd.rect.h==581.f);
        }
        REQUIRE(meters<=1);
        const auto& img=draw.style_image;
        return meters==1 && img.serial && img.rgba && img.rank==rank;
    };
    REQUIRE(rendered(0));
    REQUIRE(snap.style.fx.pops.n==1 && !std::strcmp(snap.style.fx.pops.p[0].label,"Martial Art"));
    REQUIRE(snap.style.fx.pops.p[0].bonus==SM_MA_PTS && snap.style.fx.pops.p[0].pts>0.f);
    // v2: EnableCombatHud=0 (hud_enabled=false) hides orbs but keeps Style Meter visible when style_meter_enabled=true;
    // disabling both hud_enabled and style_meter_enabled hides everything cleanly.
    snap.hud_enabled=false; snap.style_meter_enabled=true;
    REQUIRE(rendered(0));
    for (const auto& cmd : draw.Commands()) {
        REQUIRE(cmd.kind!=yokai::UiDrawCommand::Kind::Quad || cmd.texture_key==yokai::UiDrawList::kMeter);
    }
    snap.hud_enabled=false; snap.style_meter_enabled=false;
    REQUIRE(!rendered(0) && draw.Commands().empty() && !draw.style_image.rgba);
    snap.hud_enabled=true; snap.style_meter_enabled=true; snap.style={};
    REQUIRE(!rendered(0) && !draw.Commands().empty() && !draw.style_image.rgba);
    passed("Original atlas and martial receipt in C1 draw list, inactive meter, hidden HUD");
    initial(); std::uint32_t n=0;
    for (;n<400 && g_style_rank.rank<6;) {
        player0.act(attacks[n%std::size(attacks)]); debit(player0,enemy,20); ++n; tick();
    }
    REQUIRE(g_style_rank.rank==6 && g_style_rank.trusted);
    REQUIRE(g_style_rank.For(g_arbiter_tick_id,player0.id())==6);
    REQUIRE(g_style_rank.For(g_arbiter_tick_id+1,player0.id())==-1);
    REQUIRE(g_style_rank.For(g_arbiter_tick_id,ally.id())==-1);
    REQUIRE(state().hits==n);
    std::printf("SSS reached through %u synthetic settled hits, last bar=%d/1000\n",n,g_style_view.bar);
    snap=g_ui_bridge.CopyFrameSnapshot(); REQUIRE(rendered(6));
    passed("natural climb through original scoring formula, same-frame and same-player SSS");
    // Rank is computed by C1. Form changes here are solely writes to the synthetic actor.
    REQUIRE(c1living::At<float>(player0.status.id(),0x15c)==100.f);
    REQUIRE(!c1living::At<unsigned char>(player0.status.id(),0x188));
    std::printf("Joint SSS tick=%llu\n",static_cast<unsigned long long>(g_arbiter_tick_id));
    player0.status.put(0x15c,0.f); player0.status.put(0x188,static_cast<unsigned char>(2));
    player0.status.put(0x198,80.f); player0.status.put(0x19c,80.f);
    tick();
    REQUIRE(c1living::At<float>(player0.status.id(),0x15c)==0.f);
    REQUIRE(c1living::At<float>(player0.status.id(),0x198)==80.f);
    player0.status.put(0x198,62.f); tick();
    REQUIRE(c1living::At<float>(player0.status.id(),0x198)==62.f);
    player0.status.put(0x188,static_cast<unsigned char>(0)); player0.status.put(0x15c,29.f);
    tick(); REQUIRE(c1living::At<float>(player0.status.id(),0x15c)==29.f);
    passed("same-tick form observer, native gauge transition and no automatic refund");
    for (int i=0;i<360;++i) tick();
    REQUIRE(g_style_rank.rank<6 && g_style_view.feedback.hits==0); passed("original idle decay and feedback expiry");
    for (const std::uint32_t mode:{1u,2u,3u}) {
        initial(); player0.act(slash); debit(player0,enemy,85); session.put(0x34,mode); tick();
        REQUIRE(!g_style_rank.trusted && !state().hits && g_style_view.rank<0);
    }
    initial(); player0.act(slash); debit(player0,enemy,85); session_id=0; tick();
    REQUIRE(!g_style_rank.trusted && !state().hits); passed("online, co-op, unknown and null session");
    initial(); player0.act(slash); debit(player0,enemy,85); tick();
    present=false; tick(); REQUIRE(g_style_rank.rank==-1 && !g_style_rank.trusted);
    present=true; player0.act(idle); tick(); REQUIRE(!state().hits);
    passed("player invalidation and no stale publication");
    initial(); g_style_ready.store(false); player0.act(slash); debit(player0,enemy,85); tick();
    REQUIRE(!g_style_rank.trusted && !state().hits); passed("observation disabled");

    // v2.0.0-beta1 runtime toggle checks:
    // (a) EnableStyleMeter=0 suppresses style scoring & hides style_meter_enabled in UI snapshot
    initial();
    g_config.enable_style_meter = false;
    player0.act(blade); debit(player0,enemy,85); tick();
    REQUIRE(!state().hits && g_style_rank.rank < 0);
    snap = g_ui_bridge.CopyFrameSnapshot();
    REQUIRE(!snap.style_meter_enabled);
    g_config.enable_style_meter = true;
    passed("v2 EnableStyleMeter=0 suppresses style capture & snapshot");

    // (b) Standalone Style Meter (all Yokai combat toggles OFF, Style Meter ON) renders ONLY meter quad
    initial();
    g_config.enable_yokai_morph        = false;
    g_config.enable_burst_counter      = false;
    g_config.enable_classic_gs_revival = false;
    g_config.enable_style_meter        = true;
    player0.act(blade); debit(player0,enemy,55); tick();
    snap = g_ui_bridge.CopyFrameSnapshot();
    REQUIRE(!snap.show_yokai_orbs && !snap.show_gs_orb && !snap.shrine_menu_enabled && snap.style_meter_enabled);
    REQUIRE(rendered(0));
    {
        unsigned non_meter_imgs = 0;
        for (const auto& cmd : draw.Commands()) {
            if (cmd.kind == yokai::UiDrawCommand::Kind::Quad && cmd.texture_key != yokai::UiDrawList::kMeter) {
                ++non_meter_imgs;
            }
        }
        REQUIRE(non_meter_imgs == 0);
    }
    g_config.enable_yokai_morph        = true;
    g_config.enable_burst_counter      = true;
    g_config.enable_classic_gs_revival = true;
    passed("v2 standalone Style Meter emits meter quad with zero Yokai/GS orbs");

    // (c) EnableLiving99Observe default OFF -> 0 [99] ticks; ON -> observes cleanly without mutating gauge
    initial();
    REQUIRE(!g_config.enable_living99_observe);
    g_config.enable_living99_observe = true;
    player0.status.put(0x15c,0.f); player0.status.put(0x188,static_cast<unsigned char>(2));
    player0.status.put(0x198,80.f); player0.status.put(0x19c,80.f);
    tick();
    REQUIRE(c1living::At<float>(player0.status.id(),0x198)==80.f);
    g_config.enable_living99_observe = false;
    passed("v2 EnableLiving99Observe default OFF & opt-in ON observe cleanly");
}
}
int main() {
    g_log_file.open("synthetic_style.log",std::ios::out|std::ios::trunc|std::ios::binary);
    REQUIRE(g_log_file.is_open());
    layout(); hits(); defense(); ranks_and_hud();
    initial();
    player0.ctrl.put(0xa8,0x100000ull); player0.ctrl.put(0xae0,enemy.id());
    player0.ctrl.put(0xb18,enemy.id()); enemy.ctrl.put(0xe0,enemy.id());
    enemy.ctrl.put(0xae0,player0.id()); grabbed=true; tick();
    REQUIRE(c1living::PairedSource(player0.ctrl.id(),player0.id())==enemy.id());
    enemy.ctrl.put(0xae0,ally.id()); tick();
    REQUIRE(c1living::PairedSource(player0.ctrl.id(),player0.id())==0);
    REQUIRE(c1living::At<Id>(player0.ctrl.id(),0xae0)==enemy.id());
    REQUIRE(c1living::At<Id>(enemy.ctrl.id(),0xae0)==ally.id());
    passed("bidirectional grab attribution without releasing the actors");
    CloseLogFile();
    std::ifstream log("synthetic_style.log",std::ios::binary);
    const std::string s((std::istreambuf_iterator<char>(log)),std::istreambuf_iterator<char>());
    REQUIRE(s.find("direction=player_to_enemy player_act=0x620A raw=100 before=999910 after=999820")!=std::string::npos);
    REQUIRE(s.find("direction=enemy_to_player")!=std::string::npos);
    REQUIRE(s.find("dodge=1 evade=0")!=std::string::npos && s.find("dodge=0 evade=1")!=std::string::npos);
    passed("receipt logs inside C1, synthetic data");
    std::printf("PASS %d offline scenarios. Direct C1 callbacks, synthetic objects and events, no live game.\n",tests);
}
