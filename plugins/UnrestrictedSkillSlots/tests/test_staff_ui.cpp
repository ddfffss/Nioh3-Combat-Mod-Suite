#include "staff_ui.hpp"
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <string>
#include <fstream>
#include <vector>
namespace ui=uss::staff_ui;
using ui::Tab;
using ui::Word;
using ui::U32;
using ui::Ctx;
namespace {
int tests=0;
#define CHECK(x) do { ++tests; if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::exit(2); } } while(0)
Ctx run(U32 offset,Ctx ctx) {
    for (const auto& target:ui::sites)if(target.offset==offset){ target.run(ctx); return ctx; }
    std::abort();
}
bool same(const Ctx& a,const Ctx& b) {return std::memcmp(&a,&b,sizeof(a))==0;}
template<class T> Word addr(T& val) {return reinterpret_cast<Word>(&val);}

std::vector<std::string> menuLines;
void overviewSink(const char* fmt,...) {
    char buf[192];
    std::va_list ap;
    va_start(ap,fmt);
    std::vsnprintf(buf,sizeof buf,fmt,ap);
    va_end(ap);
    menuLines.emplace_back(buf);
}
void overview_trace() {
    ui::logger=overviewSink;
    ui::ready=true;
    ui::seen=0;
    alignas(16) unsigned char rows[19*48]{};
    alignas(16) unsigned char menu[0x3C4]{};
    Word vector[2]={addr(rows),addr(rows)+sizeof rows};
    const U32 tree=ui::Tree;
    float anchor[]{0,0,0,1};
    float world[]{14,-28,0,1};
    std::memcpy(rows+18*48,&tree,sizeof tree);
    std::memcpy(rows+18*48+16,anchor,sizeof anchor);
    Ctx icon{},append{},miss{},highlight{},hreset{};
    icon.rsi=18;icon.r15=tree;icon.rax=0x100;
    append.r13=append.rsi=19;append.r12=addr(vector);
    miss.rbx=19;miss.rax=addr(world);
    highlight.rdx=0;highlight.rbx=addr(menu);
    Ctx high=highlight;high.rsi=19;high.rdi=1;high.rip=ui::base+0x021A7A58;
    CHECK(same(high,run(0x021A7A52,highlight)));
    hreset.rbx=0;
    Ctx hr1=hreset;hr1.rsi=19;hr1.rdi=1;hr1.rip=ui::base+0x021A78B6;
    CHECK(same(hr1,run(0x021A78B0,hreset)));
    Ctx hr2=hreset;hr2.rsi=19;hr2.rdi=1;hr2.rip=ui::base+0x021A7993;
    CHECK(same(hr2,run(0x021A798D,hreset)));
    CHECK(menuLines.empty());
    std::memcpy(menu+0x3C0,&tree,sizeof tree);
    for (unsigned success=0;success<2;++success) {
        menuLines.clear();
        ui::seen=0;
        rows[18*48+36]=success ? 0 : 1;
        icon.rax=0x100+success;
        world[3]=float(success);
        for (int repeat=0;repeat<2;++repeat) {
            CHECK(same(icon,run(0x02183624,icon)));
            CHECK(same(append,run(0x02183EDC,append)));
            CHECK(same(miss,run(0x020E9BA1,miss)));
            CHECK(same(high,run(0x021A7A52,highlight)));
        }
        CHECK(menuLines.size()==4);
        CHECK(menuLines[0].find(success?"icon assigned":"icon assignment failed")!=std::string::npos);
        CHECK(menuLines[1].find(success?"row=F17E locked=0":"row=F17E locked=1")!=std::string::npos);
        CHECK(menuLines[1].find("anchor=0.0,0.0 w=1")!=std::string::npos);
        CHECK(menuLines[2].find(success?"target=14.0,-28.0 w=1":"target=14.0,-28.0 w=0")!=std::string::npos);
        CHECK(menuLines[3].find("F17E selected")!=std::string::npos);
    }
    ui::seen=0;
    vector[1]-=48;
    CHECK(same(append,run(0x02183EDC,append)));
    CHECK(menuLines.back().find("count mismatch")!=std::string::npos);
    ui::Reset();
    std::puts("PASS overview logging: native results 0/1, row lock, anchor, live-node W, select once, no extra register edits.");
}

void preload() {
    const auto saved=ui::base;
    Word pair[2]={0x15000000,0x16000000};
    Word service=addr(pair[0])-0x3F96A0;
    ui::base=addr(service)-0x04E37620;
    Ctx c{}; c.r8=pair[1]; c.rdx=0x6000001EBull; c.rax=c.r8; c.rip=0x01E587AA;
    constexpr U32 site=0x01E587AA;
    ui::ready=false;
    CHECK(same(c,run(site,c)));
    ui::ready=true;
    for (U32 code=0; code<=0xffff; ++code) {
        c.rdx=0x600000000ull+code;
        Ctx expected=c;
        if (code==0x1EB) expected.r8=pair[0];
        CHECK(same(expected,run(site,c)));
    }
    for (U32 type=0;type<16;++type) {
        if (type==6) continue;
        c.rdx=(static_cast<Word>(type)<<32)+0x1EB;
        CHECK(same(c,run(site,c)));
    }
    c.rdx=0x6000001EBull;
    c.r8=0x17000000;
    CHECK(same(c,run(site,c)));
    c.r8=pair[1];pair[0]=0;
    CHECK(same(c,run(site,c)));
    pair[0]=pair[1];
    CHECK(same(c,run(site,c)));
    service=0;
    CHECK(same(c,run(site,c)));
    ui::base=saved;
    std::puts("PASS 65536 form keys, 15 other types, service and allocator controls. Only 1EB changes the requested heap.");
}
void mappings() {
    struct Case {U32 site, first, second, result, destination;};
    const Case checks[]={
        {0x0031ACF8,ui::Group,0,16,0x0031AD0D},{0x020DCEB4,0,ui::Group,16,0x020DCEBF},
        {0x020EDBB4,ui::Group,0,16,0x020EDC04},{0x020EAD48,ui::Tree,0,ui::Group,0x020EAD95},
        {0x020EEA88,ui::Group,0,ui::Tree,0x020EEAD8},{0x01184ED0,0,16,ui::Group,0x01184EF0},
        {0x006833EC,16,0,1,0x00683400},{0x0121AE00,ui::Group,0,ui::FormKey,0x0121B335}
    };
    for (const auto& t:checks) {
        Ctx c{}; c.rcx=0x9ABCDEF000000000ull|t.first; c.rdx=0xA123000000000000ull|t.second;
        ui::ready=false;
        CHECK(same(c,run(t.site,c)));
        ui::ready=true;
        Ctx wanted=c;wanted.rax=t.result;wanted.rip=ui::base+t.destination;
        CHECK(same(wanted,run(t.site,c)));
        for (U32 value=0;value<=0xFFFF;++value) {
            if (t.second) { if(value==t.second)continue;c.rdx=value; }
            else { if(value==t.first)continue;c.rcx=value; }
            CHECK(same(c,run(t.site,c)));
        }
    }
    Ctx ninja{};ninja.rcx=1;ninja.rdx=ui::Group;
    CHECK(same(ninja,run(0x020DCEB4,ninja)));
    for (U32 toff:{0x020EBF14u,0x020EC034u}) {
        Ctx tree{};tree.rcx=ui::Tree;CHECK(run(toff,tree).rcx==0x9564);
        ui::ready=false;
        CHECK(same(tree,run(toff,tree)));
        ui::ready=true;
        tree.rcx=0x13CF;CHECK(same(tree,run(toff,tree)));
    }
    for (U32 offset:{0x020EED20u,0x020EEE0Cu}) {
        Ctx c{}; c.rcx=ui::Group;CHECK(run(offset,c).rcx==ui::Ninja);
        c.rcx=0x1302;CHECK(same(c,run(offset,c)));
    }
    for (U32 offset:{0x020EAEE8u,0x020EB038u}) {
        Ctx c{}; c.rdx=ui::Group;CHECK(run(offset,c).rdx==ui::Ninja);
        c.rdx=0x33C9;CHECK(same(c,run(offset,c)));
    }
    for (U32 i=0;i<23;++i) {
        Ctx c{};c.rbx=i;
        CHECK(run(0x0104D5B4,c).rip==(i==16?ui::base+0x0104D5CF:0));
        c.rsi=1;CHECK(same(c,run(0x0104D5B4,c)));
    }
    CHECK(0x600000000ull+ui::FormKey==0x6000001EBull);
    std::puts("PASS staff form, owner, tree, icon, samurai membership, inverse and only exact dispatch keys");
}

void category() {
    auto bytes=ui::cold;
    Ctx c{};c.rbx=addr(bytes);c.rax=c.rbx;c.rsi=0x220;
    CHECK(bytes[32]==0x20 && ui::active[32]==0x23);
    ui::ready=false;
    for (U32 off:{0x02188326u,0x02188655u,0x00311A97u})CHECK(same(c,run(off,c)));
    ui::ready=true;
    CHECK(run(0x00311A97,c).rax==addr(ui::active));
    auto expected=bytes;
    expected[0]=0x31;
    expected[1]=1;
    expected[32]=3;
    expected[33]=0;
    for (U32 off:{0x02188326u,0x02188655u}) {
        auto changed=run(off,c);
        CHECK(changed.rbx && changed.rbx!=c.rbx && changed.rbx!=addr(ui::active));
        CHECK(std::memcmp(reinterpret_cast<const void*>(changed.rbx),expected.data(),128)==0);
        auto want=c;
        want.rsi=3;
        want.rbx=changed.rbx;
        CHECK(same(changed,want));
        auto other=c;
        other.rsi=0x223;
        CHECK(same(other,run(off,other)));
        other=c;
        other.rbx=0;
        CHECK(same(other,run(off,other)));
    }
    CHECK(run(0x00311A97,c).rax==addr(ui::active) && ui::active[33]==2);
    CHECK(bytes==ui::cold);
    for (auto& b:bytes) {
        b^=1;
        for(U32 off:{0x02188326u,0x02188655u,0x00311A97u})CHECK(same(c,run(off,c)));
        b^=1;
    }
    bytes[0]=0x31;
    bytes[1]=0x01;
    CHECK(run(0x00311A97,c).rax==addr(ui::active));
    for (U32 off:{0x02188326u,0x02188655u}) {
        auto changed=run(off,c);
        CHECK(changed.rbx==addr(ui::visible) && changed.rsi==3);
        CHECK(std::memcmp(reinterpret_cast<const void*>(changed.rbx),expected.data(),128)==0);
    }
    for (U32 off:{0x02183653u,0x02116867u}) {
        auto preview=run(off,run(0x00311A97,c));
        CHECK(preview.rax==addr(ui::visible));
        CHECK(same(c,run(off,c)));
    }
    for (const auto* row:{ui::active.data(),ui::visible.data()}) {
        U32 relative{};
        std::memcpy(&relative,row,sizeof(relative));
        CHECK(relative==0x131 && std::memcmp(row+relative,"CTG_TK_SAMURAI",15)==0);
        CHECK(std::memcmp(row+4,bytes.data()+4,28)==0);
        CHECK(std::memcmp(row+36,bytes.data()+36,92)==0);
    }
    for (auto& b:bytes) {
        b^=1;
        for(U32 off:{0x02188326u,0x02188655u,0x00311A97u})CHECK(same(c,run(off,c)));
        b^=1;
    }
    ui::ready=false;
    for(U32 off:{0x02188326u,0x02188655u,0x00311A97u})CHECK(same(c,run(off,c)));
    ui::ready=true;
    std::puts("PASS exact disk B1 and relocated 131 row, owned strings, both overview sites, 256 one-byte negative cases");
}

void tabs(bool learn) {
    constexpr Word widget0=ui::CustomWidget,store0=ui::CustomStore;
    const auto widget=learn?ui::LearnWidget:widget0,store=learn?ui::LearnStore:store0;
    const U32 point=learn?0x021889F4u:0x021884C0u;
    alignas(16) std::array<unsigned char,0x7560> object{};
    std::array<Tab,10> list{};
    const std::array<U32,10> ids{0x1909,0x6E73,0x5095,0x1C17,0x72B1,0x0D2F,0x04E6,0x1302,ui::Group,0};
    for(size_t i=0;i<list.size();++i) {
        list[i].group=ids[i];list[i].icon=unsigned(i+100);list[i].name=unsigned(i+200);
        list[i].equipped=static_cast<unsigned char>(i<2);
    }
    const auto owner=addr(object);
    for(U32 n=1;n<=9;++n) {
        Ctx c{};c.rdi=owner;c.r9=addr(list);c.rdx=n;CHECK(same(c,run(point,c)));
    }
    for (int order=0;order<9;++order) {
        std::rotate(list.begin(),list.begin()+1,list.begin()+9);
        const auto initial=list;
        object.fill(0xDD);
        Ctx capture{};capture.rdi=owner;capture.r9=addr(list);capture.rdx=list.size();
        auto result=run(point,capture);
        CHECK(result.rdx==9);
        std::memcpy(object.data()+store,list.data(),sizeof(Tab)*result.rdx);
        CHECK(object[store+9*sizeof(Tab)]==0xDD && object[store+9*sizeof(Tab)+1]==0xDD);
        CHECK(std::memcmp(initial.data(),list.data(),sizeof(list))==0);
        Ctx req{};req.rcx=owner+widget;req.rdx=owner+store;req.r8=9;
        auto view=run(0x02558A40,req);
        CHECK(view.r8==10 && view.rdx!=req.rdx);
        CHECK(std::memcmp(reinterpret_cast<const void*>(view.rdx),list.data(),sizeof(list))==0);
        auto copy=req;copy.rcx++;CHECK(same(copy,run(0x02558A40,copy)));
        copy=req;copy.rdx++;CHECK(same(copy,run(0x02558A40,copy)));
        copy=req;copy.r8=8;CHECK(same(copy,run(0x02558A40,copy)));
        Ctx c{};c.rbx=owner;c.rdi=owner;c.rsi=owner;c.r9=9;c.r10=9;
        if (learn)CHECK(run(0x02124FB5,c).r9==10);
        else {
            CHECK(run(0x021233FB,c).r10==10);
            for(U32 off:{0x02123517u,0x0212468Eu,0x0212498Au,0x0219A88Au})CHECK(run(off,c).r9==10);
        }
        for (U32 i=0;i<10;++i) {
            c.rcx=i*3;c.rdx=i*3;
            if(learn) {
                auto learnread=run(0x02124FCE,c);
                if (i<9)CHECK(same(c,learnread));
                else CHECK(learnread.rip==ui::base+0x02124FD5 && learnread.rcx==0);
            } else if (i<9) {
                for(U32 off:{0x020D2A40u,0x021A2852u,0x02123420u,0x0212352Eu,0x021246A0u,0x021249A1u,0x0219A8A1u,
                             0x020D8EE3u,0x021C22D8u}) CHECK(same(c,run(off,c)));
            } else {
                for(U32 off:{0x0212352Eu,0x021246A0u,0x021249A1u,0x0219A8A1u}) {
                    auto got=run(off,c);CHECK(got.rdx==0 && got.rip==ui::base+off+7);
                }
                auto current=run(0x020D8EE3,c);CHECK(current.rcx==0 && current.rip==ui::base+0x020D8EEA);
                auto xmm=run(0x021C22D8,c);
                CHECK(xmm.rip==ui::base+0x021C22E0 && std::memcmp(&xmm.xmm0,&list.back(),16)==0);
                for(U32 off:{0x020D2A40u,0x021A2852u,0x02123420u}) {
                    c.r15=c.r13=c.rdx=0; c.rflags=0x202;
                    CHECK(run(off,c).rflags==0x242);
                    c.r15=c.r13=c.rdx=ui::Group; c.rflags=0x242;
                    CHECK(run(off,c).rflags==0x202);
                }
            }
        }
        capture.rdx=9;CHECK(same(capture,run(point,capture)));
        CHECK(same(req,run(0x02558A40,req)));
    }
    std::puts(learn?"PASS Learn: 9 physical, 10 displayed, common restored, adjacent flags intact":
                    "PASS Custom: 9 physical, 10 displayed, all search, current, compare and restore sites");
}
} // namespace
int main(int argc,char** argv) {
    CHECK(argc==2);
    std::ifstream in(argv[1],std::ios::binary|std::ios::ate); CHECK(in.good());
    const auto n=static_cast<size_t>(in.tellg());in.seekg(0);
    std::vector<unsigned char> code(4096+n);
    in.read(reinterpret_cast<char*>(code.data()+4096),static_cast<std::streamsize>(n));CHECK(in.good());
    ui::base=addr(code[0]);
    uss::ModuleSectionInfo mod{ui::base,0x567B000,0x1000,static_cast<U32>(n),true};
    CHECK(ui::Layout(mod));
    for (const auto& s:ui::sites) {
        code[s.offset]^=1;CHECK(!ui::Layout(mod));code[s.offset]^=1;
    }
    CHECK(ui::Layout(mod));mod.valid=false;CHECK(!ui::Layout(mod));
    overview_trace();
    preload(); mappings(); category(); tabs(false); tabs(true);
    ui::Reset();
    std::printf("PASS %d checks, %zu compiled callback sites, offline code + synthetic UI. No live process.\n",tests,std::size(ui::sites));
}
