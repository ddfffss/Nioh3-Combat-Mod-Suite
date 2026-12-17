// Included inside gp12. Observe the existing local player's main timing track
// at the same end-of-hit-queue callback. No new hooks, no calls to spawn or stop.
namespace fx12 {
using Frame = float(__fastcall*)(void*,uint8_t,uint8_t);
using Resolve = Ptr(__fastcall*)(void*,uint32_t);
Frame frame_of{};
Resolve instance{};
constexpr unsigned names[]={401145,402535,80206,402920};
enum class Stage : unsigned { absent, zero_handle, gone, resolved, group, mesh, occupied };
const char* label(Stage t) noexcept {
    constexpr const char* text[]={"absent","zero","gone","resolved","group","mesh","occupied"};
    return text[static_cast<unsigned>(t)];
}
struct Item {
    unsigned handle{};
    uint16_t serial{},channel{};
    Stage stage{};
    bool operator==(const Item&) const = default;
};
// Vertical slice of one existing instance. Positions use animation units.
// Retain values only. Parent and draw may be one engine update apart.
struct Basis { float z[3], origin[3]; };
struct Pose { unsigned count{}; bool linked{}; Basis draw{},parent{}; };
Basis axis(Ptr matrix) noexcept {
    Basis a{};
    std::memcpy(a.z,reinterpret_cast<const void*>(matrix+0x20),sizeof(a.z));
    std::memcpy(a.origin,reinterpret_cast<const void*>(matrix+0x30),sizeof(a.origin));
    return a;
}
struct View {
    Pose pose{};
    unsigned motion{};
    unsigned code{};
    float frame{-1.f};
    bool track{};
    Item items[4]{};
};
View last{};
bool failed{};

// 39D5FC() is the game's handle lookup at 2C7B7E. C8 is the group
// count. Check only the first matching block of our own four 0xA90 files.
// 11DAF2..11DB51 checks the non-empty list at layer+168 -> +E.
// A nonempty list does not imply a rendered pixel.
Stage inspect(void* mgr, unsigned handle, unsigned index,Pose& pose) noexcept {
    if (!handle) return Stage::zero_handle;
    const auto obj=instance(mgr,handle);
    if (!obj) return Stage::gone;
    if (field<unsigned>(obj,0xC8)!=1 || field<unsigned>(obj,0xD0+0x80)!=1) return Stage::resolved;
    const auto roots=field<Ptr>(obj,0xD0+0x78);
    const auto root=roots?field<Ptr>(roots,0):0;
    const auto data=root?field<Ptr>(root,0x90):0;
    if (!data || field<unsigned>(data,0)!=0x9D0) return Stage::resolved;
    const auto layer=data+0x4C0;
    if (field<unsigned>(layer,4)!=7 || field<unsigned>(layer,0x8C)!=0x100 ||
        field<unsigned>(layer,0x25C)!=index) return Stage::group;
    const auto first=field<Ptr>(layer,0x168);
    const unsigned occupied=first ? field<uint16_t>(first,0x0E) : 0;
    if (!occupied) return Stage::mesh;
    if (!index) {
        // C8991/C89C4 and 3DAA91: head of this direct mesh layer.
        pose.count=occupied;
        const auto part=field<Ptr>(first,0x28);
        if (part && field<unsigned>(layer,0x34)==0x50) {
            const auto parent=field<Ptr>(part,0x100);
            if (parent) {
                pose.linked=true;
                pose.draw=axis(part+0x50);
                pose.parent=axis(parent+0x10);
            }
        }
    }
    return Stage::occupied;
}

// Same sentinel and successor as 2C7334 / 2C9AC4. Walk only the current
// map's entries, retaining neither actor pointers nor game-owned iterators.
Ptr next_node(Ptr p,Ptr head,size_t size) noexcept {
    auto q=field<Ptr>(p,0x10);
    if(q!=head) {
        while(size--) {
            p=q; q=field<Ptr>(p,0);
            if(q==head) return p;
        }
    } else {
        while(size--) {
            q=field<Ptr>(p,8);
            if(q==head || field<Ptr>(q,0x10)!=p) return q;
            p=q;
        }
    }
    return head;
}
View sample() noexcept {
    View s{};
    const auto actor=reinterpret_cast<Ptr>(api.player(0));
    Settlement a{};
    if (!actor || !action(actor,a) || a.owner!=0xF181) return s;
    switch(a.motion){
        case 99680: case 99682: case 99683: case 99684: case 99688: break;
        default:return s;
    }
    s.motion=a.motion;
    s.code=a.action;
    const auto anim=field<Ptr>(actor,0x40);
    if(anim) s.frame=frame_of(reinterpret_cast<void*>(anim),0,0);
    const auto ctl=field<Ptr>(actor,0x70);
    if(!ctl || !field<uint8_t>(ctl,0x130)) return s;
    const auto track=field<Ptr>(ctl,0xA8);
    if(!track || field<Ptr>(track,8)!=actor) return s;
    const auto head=field<Ptr>(track,0x68);
    auto* mgr=*api.manager;
    if(!mgr || !head || !field<uint8_t>(head,0x19)) return s;
    s.track=true;
    const auto size=field<size_t>(track,0x70);
    auto node=field<Ptr>(head,0);
    for(size_t n=0;n<size && node!=head;++n) {
        const auto raw=field<unsigned>(node,0x20);
        for(unsigned j=0;j<_countof(names);++j) {
            if(names[j]!=raw) continue;
            const auto num=field<unsigned>(node,0x28);
            s.items[j]={num,field<uint16_t>(node,0x24),field<uint16_t>(node,0x26),inspect(mgr,num,j,s.pose)};
            break;
        }
        node=next_node(node,head,size);
    }
    return s;
}
void record(const View& v) noexcept {
    char line[384]{};
    const bool begin=v.motion!=last.motion || v.code!=last.code || (v.frame>=0 && last.frame>v.frame+1.f);
    if(begin && last.motion) {
        std::snprintf(line,sizeof(line),"Z12 end mot=%u action=%04X frame=%.2f\r\n",last.motion,last.code,last.frame);
        log(line);
    }
    if(v.motion && (begin || v.track!=last.track)) {
        std::snprintf(line,sizeof(line),"Z12 %s mot=%u action=%04X frame=%.2f track=%d\r\n",
                      begin?"begin":"track",v.motion,v.code,v.frame,int(v.track));
        log(line);
    }
    for(unsigned j=0;v.motion && j<_countof(names);++j) {
        const auto& it=v.items[j];
        if(begin ? it.stage==Stage::absent : it==last.items[j]) continue;
        const auto& key=it.stage==Stage::absent?last.items[j]:it;
        std::snprintf(line,sizeof(line),"Z12 fx mot=%u frame=%.2f raw=%u serial=%u channel=%04X handle=%08X state=%s\r\n",
                      v.motion,v.frame,names[j],unsigned(key.serial),unsigned(key.channel),key.handle,label(it.stage));
        log(line);
    }
    const auto& p=v.pose;
    if (p.count && (begin || p.count!=last.pose.count || p.linked!=last.pose.linked ||
                    v.items[0]!=last.items[0] || int(v.frame)/3!=int(last.frame)/3)) {
        const auto& d=p.draw;
        const auto& a=p.parent;
        std::snprintf(line,sizeof(line),"Z12 pose mot=%u frame=%.2f handle=%08X count=%u link=%u "
            "draw=%.2f,%.2f,%.2f,%.4f,%.4f,%.4f src=%.2f,%.2f,%.2f,%.4f,%.4f,%.4f ms=%llu\r\n",
            v.motion,v.frame,v.items[0].handle,p.count,unsigned(p.linked),
            d.origin[0],d.origin[1],d.origin[2],d.z[0],d.z[1],d.z[2],
            a.origin[0],a.origin[1],a.origin[2],a.z[0],a.z[1],a.z[2],
            static_cast<unsigned long long>(GetTickCount64()));
        log(line);
    }
    last=v;
}
void tick() noexcept {
    if (failed || !frame_of || !instance) return;
    __try {record(sample());}
    __except(EXCEPTION_EXECUTE_HANDLER) {
        failed=true;
        log("Z12 read failed. FX observation stopped.\r\n");
    }
}
} // namespace fx12
