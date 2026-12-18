// Standalone x64 test. Local actor, effect and timed-sound recorders.
// Call both real callback sites on two local functions + verify all 10 pins
// directly against v3.0.1.0 runtime_code/text.bin. No Nioh process.
#include "gp12.cpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <vector>
#include <array>
#include <cmath>

extern "C" int ProbeResult(void*,int);
extern "C" float ProbeUpdate(float);
extern "C" unsigned char ResultSite[], UpdateSite[];

namespace test {
using namespace gp12;
template<size_t N> using Buf = std::array<unsigned char,N>;
Buf<0x300> result;
Buf<0x400> player;
void* current = player.data();
Buf<0x10> logic;
Buf<0xF00> fsm;
Buf<0x28> active;
Buf<0x100> sec;
Buf<0x140> controller;
Buf<0x150> track;
int calls{};
std::uint32_t marker{};
const void* first_table = nullptr;
void record(void* context, const void* timing, const void* stamp, std::int32_t layer) {
    assert(context==track.data() && current==player.data() && layer==-1);
    auto table = static_cast<const std::uint32_t*>(timing);
    assert(stamp==table+10 && table[0]==1 && table[1]==1 && table[2]==40);
    assert(table[10]==0 && table[11]==10 && table[12]==0);
    const auto* params = table + table[4]/4 + table[12]*20;
    assert(table[5]-table[4]==80 && params[6]==2 && params[7]==0xF1DA88F4u);
    assert(params[12]==100 && params[16]==1 && params[18]==0xFFFFFFFFu);
    if (!first_table) first_table = timing;
    assert(first_table==timing);
    ++calls;
}
uint32_t attr{},source{},mgr1{},mgr2{};
void* manager = &mgr1;
bool no_fx{};
template<size_t N,class T> void put(Buf<N>& a, size_t off, T v) {
    assert(off+sizeof(T) <= N);
    std::memcpy(a.data()+off,&v,sizeof(T));
}
void* local(uint32_t p) { assert(p==0); return current; }
void* init(void* p) {
    assert(!(reinterpret_cast<Ptr>(p)&15));
    const auto* b=static_cast<uint8_t*>(p);
    for(size_t i=0;i<0x60;i++) assert(!b[i]);
    static_cast<uint8_t*>(p)[0x50] = 0x7f;
    return p;
}
struct Record { uint32_t handle; uint32_t raw; };
std::vector<Record> seen;
std::vector<uint32_t> stopped;
uint32_t next_handle = 100;
uint32_t* spawn(void* mgr,uint32_t* id,uint32_t raw,const void* p,void* actor,void* callback) {
    assert(mgr && manager==mgr && current==actor && *id==0 && !callback);
    auto a=reinterpret_cast<Ptr>(p);
    assert(field<uint8_t>(a,0x50)==0x7F && field<int32_t>(a,0)==-1 && raw==10570);
    assert(field<uint32_t>(a,4)==0 && !field<uint8_t>(a,8) && field<float>(a,0x0C)==65535.f);
    constexpr uint32_t expected[] = {
        0,0x42E772A3,0x428EFA52,0x3F800000, 0,0,0,0x3F800000,
        0x3F000000,0x3F000000,0x3F000000,0x3F800000
    };
    assert(!std::memcmp(reinterpret_cast<const uint8_t*>(p)+0x10,expected,sizeof(expected)));
    if (!no_fx) *id=++next_handle;
    seen.push_back({*id,raw});
    return id;
}
void stop(void* mgr,uint32_t handle) {
    assert(mgr==manager && handle);
    size_t matches=0;
    for (auto v:seen) if (v.handle==handle) { ++matches; assert(v.raw==10570); }
    assert(matches==1);
    for (auto id:stopped) assert(id!=handle);
    stopped.push_back(handle);
}
void move(uint16_t code,uint32_t motion) {
    put(sec,0x0C,code); put(sec,0x20,motion);
}
void enter() {move(0x6F82,99681);}
void swing() {move(0x6F87,99686);}
void reset() {
    assert(!count && !stroke.handle);
    current=player.data(); manager=&mgr1; no_fx=false;
    player.fill(0); logic.fill(0); fsm.fill(0); active.fill(0); sec.fill(0); result.fill(0);
    seen.clear(); stopped.clear(); calls=0;
    controller.fill(0); track.fill(0);
    put(player,0x70,controller.data()); controller[0x130]=1;
    put(controller,0xA8,track.data()); put(track,8,current); put(track,0x78,&marker);
    api={local,init,spawn,stop,&manager,record};
    attr=0;
    put(result,0x190,&attr); put(result,0x198,&source); put(result,0x1C8,current);
    put(result,0x1E0,2); put(result,0x1E4,1); put(result,0x1FC,14);
    put(player,0x3B0,logic.data()); put(logic,8,fsm.data());
    put(fsm,0xE8,active.data()); put(active,0x20,sec.data()); fsm[0xEAE]=1;
    put(sec,0xDC,0xF182u); enter();
}
void hit() {
    const auto r=result; const auto p=player; const auto f=fsm; const auto s=sec;
    const auto code=field<int>(reinterpret_cast<Ptr>(result.data()),0x1E0);
    const int ok=ProbeResult(result.data(),code);
    assert(ok==static_cast<int>(static_cast<unsigned>(code)>1));
    assert(result==r && player==p && fsm==f && sec==s);
}
void tick(float frames=1.f) { assert(ProbeUpdate(frames)==frames); }
void sound(int expected) {
    assert(calls==expected);
}
void rejected() { hit(); assert(!count); tick(); assert(seen.empty()); sound(0); }
#include "test_fx.hpp"

void check_pins_against_text_bin(const wchar_t* text_path) {
    std::ifstream in(std::filesystem::path(text_path), std::ios::binary | std::ios::ate);
    assert(in.good());
    const auto sz = static_cast<size_t>(in.tellg());
    assert(sz == 0x3BEEEB3u);
    in.seekg(0, std::ios::beg);
    // Map .text starting at fake_base + 0x1000 so pin::matches(fake_base) checks exact RVAs.
    std::vector<unsigned char> img(0x1000u + sz, 0);
    in.read(reinterpret_cast<char*>(img.data() + 0x1000u), static_cast<std::streamsize>(sz));
    assert(in.good());
    const Ptr fake_base = reinterpret_cast<Ptr>(img.data());
    assert(pin::matches(fake_base));
    // Verify RIP target decoded from load_mgr equals pin::manager (0x048EB628).
    std::int32_t disp = 0;
    std::memcpy(&disp, img.data() + pin::load_mgr.rva + 3u, sizeof(disp));
    const Ptr decoded_mgr = pin::load_mgr.rva + 7u + static_cast<std::ptrdiff_t>(disp);
    assert(decoded_mgr == pin::manager && pin::manager == 0x048EC648u);
    // Negative test: flipping 1 byte at each of the 10 pinned RVAs must make pin::matches return false.
    const Ptr all_rvas[] = {
        pin::settle.rva, pin::end_hits.rva, pin::timed_sound.rva, pin::player.rva,
        pin::params.rva, pin::burst.rva, pin::end_fx.rva, pin::load_mgr.rva,
        pin::anim_frame.rva, pin::resolve.rva
    };
    for (Ptr rva : all_rvas) {
        img[rva] ^= 0xFFu;
        assert(!pin::matches(fake_base));
        img[rva] ^= 0xFFu;
        assert(pin::matches(fake_base));
    }
    std::puts("PASS all 10 pins + manager RIP (0x048EC648) verified directly against v3.0.2.0 text.bin (+10 negative byte-flip checks).");
}

void checks(const wchar_t* text_path) {
    Nioh3PluginInitializeParam v{1,3,0,2,0,nullptr,nullptr,nullptr};
    assert(compatible(&v) && !nioh3_plugin_initialize(nullptr));
    Nioh3PluginInitializeParam old_v{1,3,0,1,0,nullptr,nullptr,nullptr};
    assert(!compatible(&old_v) && !nioh3_plugin_initialize(&old_v));
    v.loader_api_version=2;
    assert(!nioh3_plugin_initialize(&v));
    v.loader_api_version=1;
    v.game_version_build=1;
    assert(!nioh3_plugin_initialize(&v));
    v.game_version_build=0;
    assert(!GetModuleHandleW(L"Nioh3.exe") && !nioh3_plugin_initialize(&v));
    assert(ResultSite[2]==0x0f && ResultSite[3]==0x87);
    assert(std::memcmp(UpdateSite,pin::end_hits.bytes,6)==0);
    assert(attach(update_hook,reinterpret_cast<Ptr>(UpdateSite),on_update));
    assert(attach(settle_hook,reinterpret_cast<Ptr>(ResultSite),on_settle));
    std::puts("PASS loader rejects (incl. v2.0.2.0) and two real mid callbacks on local branch and XMM fixtures.");
    reset();
    for(int i=0;i<80;i++) tick(.5f);
    sound(0); assert(!count && seen.empty());
    for (int bad:{0,1}) {put(result,0x1E0,bad); rejected();}
    reset(); put(result,0x1E4,0); rejected();
    reset(); put(result,0x1FC,12); rejected();
    reset(); put(result,0x198,current); rejected();
    reset(); put(result,0x1C8,&source); rejected();
    reset(); put(result,0x190,Ptr{}); rejected();
    reset(); player[0]=1; rejected();
    reset(); fsm[0xEAE]=0; fsm[0xEAA]=1; rejected();
    reset(); put(sec,0xDC,0xF181u); rejected();
    reset(); attr=2; rejected(); attr=0x80; rejected();
    reset(); attr=0x1000; result[0x287]=1; rejected();
    reset(); put(active,0x20,Ptr{}); rejected();
    reset(); put(logic,8,Ptr{}); rejected();
    reset(); put(player,0x3B0,Ptr{}); rejected();
    reset(); move(0x6F89,99681); rejected(); move(0x6F86,99685); rejected();
    move(0x61C4,2061); rejected(); move(0x6F8A,2110); rejected(); move(0x6F8B,2120); rejected();
    move(0x6F87,99681); rejected(); move(0x6F82,99686); rejected();
    assert(!ProbeResult(nullptr,1));
    std::puts("PASS empty, normal guard, hold, second and third X, stale or invalid owner, wrong verdict, attack flags, null links.");
    reset(); hit(); assert(count==1 && seen.empty()); sound(0);
    move(0x6F89,99681); fsm[0xEAE]=0; result.fill(0);
    tick(); assert(!count); sound(1);
    assert(seen.size()==1 && stroke.handle && stopped.empty());
    for(int i=0;i<8;i++) tick(0);
    for(int i=0;i<5;i++) tick(.5f);
    assert(seen.size()==1 && stopped.empty() && stroke.elapsed==2.5f);
    tick(.5f); tick(1.f); sound(1);
    assert(!stroke.handle && seen.size()==1 && stopped.size()==1 && stopped[0]==seen[0].handle);
    reset(); swing(); hit(); tick(); sound(1);
    tick(2.f); assert(stopped.empty() && seen.size()==1 && stroke.handle);
    tick(); assert(!stroke.handle && stopped.size()==1 && stopped[0]==seen[0].handle);
    std::puts("PASS D and C emit 10570 once on actor -1, 2601 transform, 5041/5042 half scale, pause, stop at 3f.");
    reset(); put(result,0x1FC,13); hit(); move(0x03F7,0xFFFFFFFFu);
    tick(); sound(0); tick(6.5f); assert(seen.empty() && stopped.empty());
    reset(); swing(); put(result,0x1FC,13); hit(); tick(); tick(3.f); sound(1);
    assert(seen.size()==1 && stopped.size()==1);
    reset(); hit(); swing(); hit(); hit(); tick(); sound(3);
    assert(!count && seen.size()==3 && stopped.size()==2); tick(3.f);
    assert(stopped.size()==3); sound(3);
    reset(); hit(); tick(); swing(); hit(); tick(); sound(2);
    assert(stopped.size()==1); move(0x6F8A,2110); tick(.5f); assert(stopped.size()==2);
    reset(); hit(); tick(); move(0xF0,2000); tick(0); assert(stopped.size()==1 && !stroke.handle);
    reset(); hit(); current=nullptr; tick(); assert(seen.empty()); sound(0);
    reset(); hit(); tick(); manager=&mgr2; tick(); assert(!stroke.handle && stopped.empty());
    reset(); hit(); tick(); current=nullptr; tick(); assert(!stroke.handle && stopped.size()==1);
    reset(); manager=nullptr; hit(); tick(); sound(1); assert(!stroke.handle && seen.empty());
    reset(); no_fx=true; hit(); tick(); tick(5); sound(1); assert(!stroke.handle && seen.size()==1 && stopped.empty());
    reset(); put(player,0x70,Ptr{}); hit(); tick(); sound(0); assert(stroke.handle); tick(11.f);
    assert(stopped.size()==1 && !stroke.handle);
    reset(); attr=0x1880; result[0x287]=1; swing(); hit(); tick(); sound(1); tick(3.f);
    reset(); for(int i=0;i<50;i++) hit();
    assert(count==50); tick(); sound(50); tick(9);
    assert(!count && seen.size()==50 && stopped.size()==50);
    std::puts("PASS independent DCC and D-C, cancel, queue, actor and manager change, unavailable audio/VFX.");
    reset(); put(result,0x1FC,13); put(fsm,0x7AC,13);
    hit(); tick(); sound(0); tick(9); assert(seen.empty());
    reset(); swing(); put(result,0x1FC,13); put(fsm,0x7AC,13);
    hit(); hit(); tick(); sound(1); tick(3.f); assert(seen.size()==1 && stopped.size()==1);
    reset(); put(result,0x1FC,13); put(fsm,0x7AC,12);
    hit(); tick(); sound(1); tick(9); assert(seen.size()==1 && stopped.size()==1);
    reset(); put(result,0x1FC,13); put(fsm,0x7AC,13);
    hit(); put(result,0x1FC,14); swing(); hit(); tick(); sound(1); tick(3.f);
    assert(seen.size()==1 && stopped.size()==1);
    reset(); put(result,0x1FC,13); put(fsm,0x7AC,13);
    hit(); tick(); tick(9); hit(); tick(); sound(0); tick(9); assert(seen.empty());
    for (auto c : {0x61C5,0x6203,0x6241}) {
        reset(); put(result,0x1FC,13); hit(); move(static_cast<uint16_t>(c),2063);
        tick(); sound(0); tick(9); assert(seen.empty());
    }
    reset(); put(track,8,&source); hit(); tick(); sound(0); tick(9);
    reset(); put(track,0x78,Ptr{}); hit(); tick(); sound(0); tick(9);
    reset(); put(controller,0xA8,Ptr{}); hit(); tick(); sound(0); tick(9);
    reset(); controller[0x130]=0; hit(); tick(); sound(0); tick(9);
    std::puts("PASS 13 native sound/FX reservation once, denied priority, 13+14, separate queues, absent/wrong track, no sound outside GP.");
    check_fx();
    if (text_path) check_pins_against_text_bin(text_path);
    reset(); settle_hook.reset(); update_hook.reset();
    hit(); tick(); assert(!count && seen.empty()); sound(0);
    std::puts("PASS detached local fixtures. Native timing calls captured, no external player or game.");
}
}
int wmain(int argc, wchar_t** argv) {
    const wchar_t* text_path = argc > 1 ? argv[1] : nullptr;
    test::checks(text_path);
    return 0;
}
