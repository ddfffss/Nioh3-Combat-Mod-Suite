#pragma once
#include "aob_scanner.hpp"
#include "skill_menu.hpp"
#include "staff.hpp"
#include "safetyhook.hpp"
#include <algorithm>
#include <atomic>
#include <array>
#include <cstdint>
#include <cstring>

// Nioh 3 v3.0.2.0. No save writer, item grant, menu shortcut or synthetic input.
// Only active for the paired one-point staff table. A missing adapter leaves
// +20 without either style bit so neither 9-element UI array can overrun.
namespace uss::staff_ui {
using Ctx=SafetyHookContext;
using Word=std::uintptr_t;
using U32=std::uint32_t;
using Handler=void(*)(Ctx&);
struct Site { U32 offset; Handler run; std::array<unsigned char,12> expected; };
inline constexpr U32 Group=staff::Group, Owner=staff::Owner, Tree=0xF17E, Ninja=0x17D6;
inline std::atomic<bool> ready=false;
inline Word base=0;
inline MenuLog logger=nullptr;
inline std::atomic<unsigned> seen=0;
inline void Once(unsigned bit, const char* message) {
    if (logger && !(seen.fetch_or(1u<<bit)&(1u<<bit))) logger("[SamuraiStaff] %s",message);
}

struct Tab {
    U32 group, container, icon, name;
    unsigned char equipped,pad[7];
};
static_assert(sizeof(Tab)==24);
inline constexpr Word CustomStore=0x7468, LearnStore=0x1334, CustomWidget=0x7060, LearnWidget=0x950;
static_assert(CustomStore+9*sizeof(Tab)==0x7540 && LearnStore+9*sizeof(Tab)==0x140C);
struct View {
    Word owner{};
    std::array<Tab,10> tabs{};
    // At this instruction RDX is a positive vector length, R9 is the start.
    // The following native loop materializes only its nine in-object rows.
    void Capture(Ctx& c, bool learn) {
        owner=0;
        if (!ready) return;
        if (c.r9 && c.rdx<=10) {
            const auto first=reinterpret_cast<const Tab*>(c.r9);
            if (std::any_of(first,first+c.rdx,[](const Tab& t){return t.group==Group;})) {
                if (!learn) Once(9,"custom tab list includes F174");
                else Once(10,"learn tab list includes F174");
            }
        }
        if (c.rdx<=9) return;
        const Word count=c.rdx;
        c.rdx=9;
        if (count!=10 || !c.r9 || !c.rdi) return;
        std::memcpy(tabs.data(),reinterpret_cast<const void*>(c.r9),sizeof(tabs));
        if (tabs.back().group!=0 || std::count_if(tabs.begin(),tabs.end(),
                [](const Tab& t){return t.group==Group;})!=1) return;
        owner=c.rdi;
    }
    bool Match(Word ptr) const {return owner && ptr==owner && ready;}
    bool Bind(Ctx& c,Word widget,Word store) {
        if (!ready || !owner || c.rcx!=owner+widget || c.rdx!=owner+store || c.r8!=9) return false;
        // The native variable-size list retains this pointer. Its selection getter
        // 1138E60 checks the published length and uses a stride of 24 bytes.
        c.rdx=reinterpret_cast<Word>(tabs.data());
        c.r8=tabs.size();
        return true;
    }
};
inline View custom,learning;

inline void CaptureCustom(Ctx& c) {
    custom.Capture(c,false);
    if (custom.owner) Once(1,"custom 9 weapons + General, 9 physical slots");
}
inline void CaptureLearn(Ctx& c) {
    learning.Capture(c,true);
    if (learning.owner) Once(2,"learn 9 weapons + General, 9 physical slots");
}
inline void Present(Ctx& c) {
    if (!custom.Bind(c,CustomWidget,CustomStore)) learning.Bind(c,LearnWidget,LearnStore);
}
// Searches for a saved cursor or a specified skill also inspect the General tab.
// The physical counts remain 9. Only these native search loops use 10.
// v3.0.1.0: func 0x021216BC holds menu in RDI (SC1 count in R10, SC2..SC4 count in R9);
// func 0x02197074 holds menu in RSI (SC5 count in R9).
inline void SearchCustomRdiR10(Ctx& c) {if (custom.Match(c.rdi) && c.r10==9)c.r10=10;}
inline void SearchCustomRdiR9(Ctx& c)  {if (custom.Match(c.rdi) && c.r9==9)c.r9=10;}
inline void SearchCustomRsiR9(Ctx& c)  {if (custom.Match(c.rsi) && c.r9==9)c.r9=10;}
inline void SearchLearn(Ctx& c) {if (learning.Match(c.rdi) && c.r9==9)c.r9=10;}
inline void ReadLearn(Ctx& c) {
    if (learning.Match(c.rdi) && c.rcx==27) {c.rcx=learning.tabs.back().group;c.rip=base+0x02124FD5;}
}
template<U32 next> inline void ReadGroupRdi(Ctx& c) {
    if (custom.Match(c.rdi) && c.rcx==27) {c.rdx=custom.tabs.back().group;c.rip=base+next;}
}
template<U32 next> inline void ReadGroupRsi(Ctx& c) {
    if (custom.Match(c.rsi) && c.rcx==27) {c.rdx=custom.tabs.back().group;c.rip=base+next;}
}
inline void CurrentGroup(Ctx& c) {
    if (custom.Match(c.rdi) && c.rcx==27) {c.rcx=custom.tabs.back().group;c.rip=base+0x020D8EEA;}
}
inline void CurrentTab(Ctx& c) {
    if (custom.Match(c.rbx) && c.rdx==27) {
        std::memcpy(&c.xmm0,&custom.tabs.back(),16);
        c.rip=base+0x021C22E0;
    }
}
// At these three sites only JE consumes the result. LEA, if present, must still run.
// v3.0.1.0: all three sites hold menu in RDI; compared values are R15 (EG1), R13 (EG2), RDX (EG3).
template<U32 next> inline void EqualGroup(Ctx& c) {
    if (!custom.Match(c.rdi) || c.rcx!=27) return;
    const auto value=static_cast<U32>(next==0x02123427?c.rdx:(next==0x020D2A48?c.r15:c.r13));
    constexpr Word zf=Word{1}<<6;
    c.rflags=(c.rflags&~zf) | (value==custom.tabs.back().group?zf:0);
    c.rip=base+next;
}

// Category 992 has one physical row; +20 is projected for the paired staff only.
// Both enumeration loops also read the 128-byte row directly.
namespace disk {
#include "staff_category.inc"
}
using disk::cold;
using disk::FormKey;
// 03[992] slot 0x300. D77971 adds pool - row to the first dword.
// F174 is last, so 0xB1 becomes 0x131. Keep the pointed-to token with
// each immutable copy: the engine resolves it relative to the row itself.
inline constexpr auto LoadedCategory(unsigned flags) {
    constexpr char token[]="CTG_TK_SAMURAI";
    constexpr unsigned offset=0x131;
    std::array<unsigned char,offset+sizeof(token)> row{};
    for (unsigned i=0;i<cold.size();++i) row[i]=cold[i];
    row[0]=offset&255;
    row[1]=offset>>8;
    row[32]=flags&255;
    row[33]=static_cast<unsigned char>(flags>>8);
    for (unsigned i=0;i<sizeof(token);++i) row[offset+i]=token[i];
    return row;
}
alignas(16) inline constexpr auto active=LoadedCategory(0x223);
alignas(16) inline constexpr auto visible=LoadedCategory(3);
inline bool IsCold(Word ptr) {
    if (!ptr) return false;
    const auto p=reinterpret_cast<const unsigned char*>(ptr);
    U32 offset;
    std::memcpy(&offset,p,sizeof(offset));
    return (offset==0x131 || offset==0xB1) && std::memcmp(p+4,cold.data()+4,cold.size()-4)==0;
}
inline void GetCategory(Ctx& c) {
    if (ready && IsCold(c.rax)) {
        c.rax=reinterpret_cast<Word>(active.data());
        Once(0,"F174 category found, Samurai flag projected");
    }
}
inline void Enumerate(Ctx& c) {
    if (!ready || c.rsi!=0x220 || !IsCold(c.rbx)) return;
    // 55044C checks the row itself (bit 5 or 9), not the style register.
    // These two tab loops reload RBX from the real table for each category.
    // Keep the item, skill and equipment lookups on the normal 0x223 row.
    c.rbx=reinterpret_cast<Word>(visible.data());
    c.rsi=3;
}

// The mapped functions have no side effects on the handled keys. Each callback
// runs at the entry before any stack adjustment, returning through the function's
// own normal RET. A non-match always follows the unmodified path.
inline void Form(Ctx& c) {
    if (ready && static_cast<U32>(c.rcx)==Group) {
        c.rax=FormKey; c.rip=base+0x0121B335;
        Once(3,"F174 form lookup reached");
    }
}
inline void WeaponOwner(Ctx& c) {
    if (ready && static_cast<U32>(c.rcx)==Group) {
        c.rax=Owner; c.rip=base+0x0031AD0D;
        Once(4,"F174 owner 16");
    }
}
inline void MenuOwner(Ctx& c) {
    if (ready && static_cast<U32>(c.rdx)==Group && static_cast<U32>(c.rcx)==0) {
        c.rax=Owner; c.rip=base+0x020DCEBF;
        Once(5,"custom F174 owner 16");
    }
}
inline void LearnOwner(Ctx& c) {
    if (ready && static_cast<U32>(c.rcx)==Group) {
        c.rax=Owner; c.rip=base+0x020EDC04;
        Once(6,"learn F174 owner 16");
    }
}
inline void FromOwner(Ctx& c) {
    if (ready && static_cast<U32>(c.rdx)==Owner) {c.rax=Group;c.rip=base+0x01184EF0;}
}
inline void TreeOf(Ctx& c) {
    if (ready && static_cast<U32>(c.rcx)==Group) {
        c.rax=Tree; c.rip=base+0x020EEAD8;
        Once(7,"learn F174 tree F17E");
    }
}
inline void GroupOf(Ctx& c) {
    if (ready && static_cast<U32>(c.rcx)==Tree) {c.rax=Group;c.rip=base+0x020EAD95;}
}
inline void Samurai(Ctx& c) {
    if (ready && static_cast<U32>(c.rcx)==Owner) {c.rax=1;c.rip=base+0x00683400;}
}
inline void StyleResetMember(Ctx& c) {
    // Inside the existing, user-initiated Samurai reset only. The native loop
    // ranges over 23 owners but the original inline mask stops at owner 14.
    if (ready && static_cast<U32>(c.rsi)==0 && static_cast<U32>(c.rbx)==Owner) c.rip=base+0x0104D5CF;
}
inline void Icon(Ctx& c) {
    if (ready && static_cast<U32>(c.rcx)==Group)c.rcx=Ninja;
}
inline void Token(Ctx& c) {
    if (ready && static_cast<U32>(c.rdx)==Group)c.rdx=Ninja;
}
inline void TreeIcon(Ctx& c) {
    // The title of the active skill tree uses a tree ID rather than a group ID.
    if (ready && static_cast<U32>(c.rcx)==Tree)c.rcx=0x9564;
}
// The engine passes an allocator with each controller preload. The extra Samurai
// bank has its own files. Reuse the game's resident general allocator for 1EB,
// leaving the 30 MiB preload pool and all other controllers untouched.
inline void StaffPreload(Ctx& c) {
    if (!ready || c.rdx!=0x600000000ull+FormKey || !c.r8) return;
    const auto service=*reinterpret_cast<const Word*>(base+0x04E37620);
    if (!service) return;
    const auto common=*reinterpret_cast<const Word*>(service+0x3F96A0);
    const auto dedicated=*reinterpret_cast<const Word*>(service+0x3F96A8);
    if (!common || common==dedicated || c.r8!=dedicated) return;
    c.r8=common;
    Once(8,"1EB preload uses general resource allocator");
}
// Optional native category on the 10_bugi_skilltree_category_base overview.
// A new instance of 0x94 uses Null_pos_all (#12), the empty centre of the
// existing layout. No original position, weapon, category or skill is replaced.
inline constexpr Word OverviewCentre = 12;
inline constexpr Word OriginalCount = 18;

inline void OverviewAttach(Ctx& c) {
    // At the comparison after each attachment, RSI points at the next
    // element. The extra pass supplies its own index, never reading [18].
    if (!ready) return;
    const auto end = base + 0x03C94428;
    if (c.rsi == end) {
        c.r8 = OverviewCentre;
        c.rip = base + 0x0212560F;
    } else if (c.rsi == end + 4) {
        c.rip = base + 0x02125627;
    }
}
inline void OverviewArrow(Ctx& c) {
    if (ready && c.rdi == OriginalCount) c.rip = base + 0x02125627;
}
inline void OverviewSetup(Ctx& c) {
    if (ready && c.r15 == OriginalCount && !c.rdi) ++c.r15;
}
inline void OverviewAppend(Ctx& c) {
    if (ready && c.r13 == OriginalCount && c.rsi == OriginalCount)
        c.rip = base + 0x021834DD;
    // R12 is the 48-byte entry vector at self+3F0. Read after push_back.
    if (ready && logger && c.r13 == OriginalCount+1 && c.rsi == c.r13 &&
        !(seen.fetch_or(1u<<20)&(1u<<20))) {
        Word bounds[2];
        std::memcpy(bounds,reinterpret_cast<const void*>(c.r12),sizeof bounds);
        if (!bounds[0] || bounds[1]-bounds[0] != (OriginalCount+1)*48) {
            logger("[SamuraiStaff] overview row count mismatch");
            return;
        }
        auto row=reinterpret_cast<const unsigned char*>(bounds[1]-48);
        U32 tree;
        float pos[4];
        std::memcpy(&tree,row,sizeof tree);
        std::memcpy(pos,row+16,sizeof pos);
        logger("[SamuraiStaff] overview row=%04X locked=%u anchor=%.1f,%.1f w=%.0f",
               tree,unsigned(row[36]),pos[0],pos[1],pos[3]);
    }
}
inline void OverviewIconApplied(Ctx& c) {
    // AL is the texture assignment result before the acquisition check.
    if (ready && c.r15==Tree && c.rsi==OriginalCount)
        Once(21,(c.rax&255) ? "overview F17E icon assigned" : "overview F17E icon assignment failed");
}
inline void OverviewTree(Ctx& c) {
    // Confine the extra tree to this menu. Native index 18 normally
    // returns the fallback katana. Never publish that result.
    if (ready && c.r13 == OriginalCount && c.rsi == OriginalCount) c.rax = Tree;
}
inline void OverviewPosition(Ctx& c) {
    if (ready && c.r13 == OriginalCount && c.r15 == Tree) {
        c.rax = OverviewCentre;
        c.rip = base + 0x02183568;
        Once(11,"overview F17E requested at centre (19th category)");
    }
}
inline void OverviewCategory(Ctx& c) {
    // Only the two overview callers of 311A70 may see the same preview
    // category as the weapon tabs. Inventory and learning checks stay intact.
    if (ready && c.rax == reinterpret_cast<Word>(active.data()))
        c.rax = reinterpret_cast<Word>(visible.data());
}
inline void OverviewRefresh(Ctx& c) {
    if (ready && c.r14 == OriginalCount && c.rdi == OriginalCount) {
        c.rax = Tree;
        c.rip = base + 0x0211683B;
    }
}
inline void OverviewHit(Ctx& c) {
    if (ready && c.rbx == OriginalCount) c.rip = base + 0x020E9B17;
    // After the first cursor miss on row 19, RAX still points to the
    // resolved category node's world position. 35A244 returns W=0 on failure.
    if (ready && logger && c.rbx==OriginalCount+1 && !(seen.load()&(1u<<22)) &&
        !(seen.fetch_or(1u<<22)&(1u<<22))) {
        float pos[4];
        std::memcpy(pos,reinterpret_cast<const void*>(c.rax),sizeof pos);
        logger("[SamuraiStaff] overview F17E cursor target=%.1f,%.1f w=%.0f",pos[0],pos[1],pos[3]);
    }
}
// v3.0.1.0 split OverviewHighlight (0x021A6330) into three independent 0x12-count loops
// (0x021A6384 deselected, 0x021A6461 DLC lock reset, 0x021A6526 selected highlight).
// Each hook spans 6 bytes (lea esi, [reg+0x12]; lea edi, [reg+1]) strictly before the loop head.
template<U32 loop_head> inline void OverviewHighlightReset(Ctx& c) {
    if (ready && c.rbx == 0) {
        c.rsi = OriginalCount + 1;
        c.rdi = 1;
        c.rip = base + loop_head;
    }
}
inline void OverviewHighlightSelected(Ctx& c) {
    if (ready && c.rdx == 0) {
        c.rsi = OriginalCount + 1;
        c.rdi = 1;
        c.rip = base + 0x021A7A58;
        if (logger && !(seen.load()&(1u<<23))) {
            U32 selected;
            std::memcpy(&selected,reinterpret_cast<const void*>(c.rbx+0x3C0),sizeof selected);
            if (selected==Tree) Once(23,"overview F17E selected");
        }
    }
}
inline void OverviewConfirm(Ctx& c) {
    if (ready && c.r8 == Tree) Once(12,"overview confirmed F17E, entering learn page");
}

#include "staff_sites.inc"
inline std::array<SafetyHookMid,std::size(sites)> hooks{};
inline bool Layout(const ModuleSectionInfo& mod) {
    if (!mod.valid || mod.image_size!=0x567B000 || !mod.module_base || mod.text_rva!=0x1000) return false;
    for (const auto& point:sites) {
        if (point.offset<mod.text_rva || point.offset+point.expected.size()>mod.text_rva+mod.text_size ||
            std::memcmp(reinterpret_cast<const void*>(mod.module_base+point.offset),
                        point.expected.data(),point.expected.size())) return false;
    }
    for (U32 rva:{0x0121B335,0x0031AD0D,0x020DCEBF,0x020EDC04,0x01184EF0,0x020EEAD8,0x020EAD95,0x00683400}) {
        if (rva>=mod.text_rva+mod.text_size || *reinterpret_cast<const unsigned char*>(mod.module_base+rva)!=0xC3) return false;
    }
    return true;
}
inline void Reset() {
    ready=false;
    for(auto i=hooks.rbegin();i!=hooks.rend();++i)i->reset();
    logger=nullptr;custom.owner=0;learning.owner=0;seen=0;
}
inline bool Install(const ModuleSectionInfo& mod,MenuLog log) {
    if (!katana22::StaffEnabled() || !Layout(mod))return false;
    base=mod.module_base;logger=log;
    for (size_t i=0;i<std::size(sites);++i) {
        const auto& point=sites[i];
        auto h=safetyhook::MidHook::create(base+point.offset,point.run);
        if (!h) {
            if (log)log("[SamuraiStaff] unavailable at %08X, leaving new category inactive",point.offset);
            Reset();return false;
        }
        hooks[i]=std::move(*h);
    }
    ready=true;
    if (log)log("[SamuraiStaff] paired 03, F174, owner 16, F17E, F17A, form %X, ready",FormKey);
    return true;
}
} // namespace uss::staff_ui
