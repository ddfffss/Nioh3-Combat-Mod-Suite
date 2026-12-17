// Called through the same fixture as the GP tests. All buffers are local.
namespace fx_test {
Buf<0x40> head{},left{},middle{},right{};
Buf<0x1C0> engine{},root{};
Buf<0x9D0> group{};
Buf<0x40> list{};
Ptr root_slot{};
float when{};
unsigned queries{};
float anim(void* who,uint8_t l,uint8_t i) {
    assert(who==&when && !l && !i);
    return when;
}
Ptr resolve(void* m,uint32_t h) {
    assert(m==manager && (h==11 || h==12 || h==13));
    queries++;
    return h==12?0:reinterpret_cast<Ptr>(engine.data());
}
void link(Buf<0x40>& n,Buf<0x40>& l,Buf<0x40>& parent,Buf<0x40>& r,uint32_t raw,uint16_t tag,uint32_t id) {
    put(n,0,l.data());put(n,8,parent.data());put(n,16,r.data());
    put(n,0x20,raw);put(n,0x24,tag);put(n,0x26,uint16_t(0xFFFF));put(n,0x28,id);
}
}
void check_fx(){
    using namespace fx_test;
    using fx12::Stage;
    reset();
    fx12::frame_of=anim;fx12::instance=resolve;
    assert(!fx12::last.motion && !fx12::failed);
    put(player,0x40,&when);
    put(track,0x68,head.data());put(track,0x70,size_t{3});
    link(head,left,middle,right,0,0,0);head[0x19]=1;
    link(left,head,middle,head,1000,0,12);
    link(middle,head,head,right,402535,0,12);
    link(right,head,middle,head,401145,2,11);
    put(engine,0xC8,1u);put(engine,0xD0+0x80,1u);
    put(engine,0xD0+0x78,&root_slot);root_slot=reinterpret_cast<Ptr>(root.data());
    put(root,0x90,group.data());put(group,0,0x9d0u);
    put(group,0x4C0+0x34,0x50u);put(group,0x4C0+0x8C,0x100u);put(group,0x4C4,7u);put(group,0x4C0+0x25C,0u);
    put(group,0x4C0+0x168,list.data());
    when=12.25f;
    move(0x7042,99682);tick();
    assert(!queries && !fx12::last.motion); // Wrong owner
    put(sec,0xDC,0xF181u);
    move(0x7042,99681);tick();assert(!queries && !fx12::last.motion);
    move(0x7042,99682);
    const auto p=player;const auto s=sec;const auto a=track;const auto b=group;const auto c=engine;
    tick();
    const auto& v=fx12::last;
    assert(queries==2 && !fx12::failed && v.track && v.motion==99682 && v.frame==when);
    assert(v.items[0].serial==2 && v.items[0].channel==0xFFFF && v.items[0].handle==11);
    assert(v.items[0].stage==Stage::mesh && v.items[1].stage==Stage::gone && v.items[2].stage==Stage::absent);
    assert(p==player && s==sec && a==track && b==group && c==engine);
    put(list,14,uint16_t(1));put(middle,0x28,0u);tick();
    assert(v.items[0].stage==Stage::occupied && v.items[1].stage==Stage::zero_handle);
    assert(v.pose.count==1 && !v.pose.linked);
    Buf<0x110> part{};
    Buf<0x50> basis{};
    put(list,0x28,part.data());tick();assert(!v.pose.linked);
    put(part,0x100,basis.data());
    put(part,0x70,.79f);put(part,0x84,74.f);put(basis,0x30,.5f);put(basis,0x44,-84.f);
    const auto copy=part;const auto old_basis=basis;
    when=16.f;tick();
    assert(v.pose.count==1 && v.pose.linked && v.pose.draw.z[0]==.79f && v.pose.draw.origin[1]==74.f);
    assert(v.pose.parent.z[0]==.5f && v.pose.parent.origin[1]==-84.f);
    assert(copy==part && old_basis==basis && b==group && c==engine);
    put(group,0,0x10F0u);tick();assert(v.items[0].stage==Stage::resolved && !v.pose.linked);
    put(group,0,0x9D0u);put(group,0x4C0+0x8C,0xFFFFFFFFu);
    tick();assert(v.items[0].stage==Stage::group && !v.pose.linked);
    put(group,0x4C0+0x8C,0x100u);
    put(group,0x4C4,6u);tick();assert(v.items[0].stage==Stage::group);
    put(engine,0xC8,0u);tick();assert(v.items[0].stage==Stage::resolved);
    put(track,8,&source);tick();assert(!v.track && v.items[0].stage==Stage::absent);
    put(track,8,current);put(group,0x4C4,7u);put(engine,0xC8,1u);
    link(left,head,middle,head,80206,1,13);
    put(group,0x4C0+0x25C,2u);
    move(0x7041,99680);when=8.f;tick();assert(v.items[2].stage==Stage::occupied);
    link(left,head,middle,head,402920,0,13);put(group,0x4C0+0x25C,3u);
    when=41.f;tick();assert(v.items[3].stage==Stage::occupied);
    put(head,0,head.data());put(track,0x70,size_t{0});tick();
    for(const auto& item:v.items) assert(item.stage==Stage::absent);
    move(0x7045,99688);when=58.f;tick();when=0.f;tick();assert(v.frame==0.f);
    move(0x7043,99683);tick();assert(v.motion==99683);
    move(0x7044,99684);tick();assert(v.motion==99684);
    current=nullptr;tick();
    assert(!fx12::failed && !v.motion && seen.empty() && stopped.empty() && !count && calls==0);
    fx12::instance=nullptr;fx12::frame_of=nullptr;
    std::puts("PASS private direct mesh, draw/parent axis and position, old layout refusal. F181 5 motions, 4 IDs, slot/channel/handle and 7 states, unrelated owner/track, loop and cleanup. No writes or spawns from observer.");
}
