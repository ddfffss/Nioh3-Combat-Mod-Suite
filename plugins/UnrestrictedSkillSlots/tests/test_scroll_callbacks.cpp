// Exercise the private callbacks in a standalone test translation unit.
// Renderer substitutes for the game. Only local structs and arrays are used.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "skill_scroll.cpp"
#include <cassert>
#include <cstdio>
namespace uss {
int draws=0;
void __fastcall Renderer(uintptr_t menu, int, int, uint16_t) {
    ++draws;
    assert(state.phase == Phase::Requested);
    SafetyHookContext nested{};
    nested.rcx=menu; nested.r14=menu+kBegin;
    ScrollRender(nested);
    assert(nested.r13 == menu);
    assert(nested.r14 == reinterpret_cast<uintptr_t>(&state.view.begin));
    assert(nested.rip == g_base+kDrawRows.rva && state.phase == Phase::Drawing);
    SafetyHookContext reentry{};
    reentry.rdx=31; reentry.rbx=reentry.rcx=menu;
    ScrollHighlight(reentry); assert(reentry.rbx==menu && state.phase==Phase::Drawing);
    auto* a=reinterpret_cast<const scroll::Row* const*>(nested.r14);
    assert(a[1]-a[0]==kRows);
    nested.rdx=kRows;
    nested.r9=reinterpret_cast<uintptr_t>(a[0]); nested.r8=reinterpret_cast<uintptr_t>(a[1]);
    for (unsigned i=1;i<=kRows;++i){
        nested.rbx=i;
        ScrollPreserveCursor(nested);
        if(i<kRows) assert(nested.r8-nested.r9==kRows*sizeof(scroll::Row));
    }
    assert(nested.r8==nested.r9 && state.phase==Phase::Complete);
}
void Check() {
    g_base=reinterpret_cast<uintptr_t>(Renderer)-kBuildRows.rva;
    g_installed.store(true);
    HighlightView owner{};
    const auto menu=reinterpret_cast<uintptr_t>(&owner);
    std::array<scroll::Row,31> data{};
    owner.begin=data.data(); owner.end=data.data()+data.size();
    for(unsigned path=0;path!=2;++path){
        for (unsigned i=1;i<data.size();++i)
            data[i]=scroll::Row{static_cast<uint16_t>(i+path*100u), static_cast<uint16_t>(path+1u), static_cast<uint16_t>(i*3u)};
        auto initial=data;
        SafetyHookContext orig{};
        orig.rcx=orig.r13=orig.rsi=menu; orig.r14=orig.r15=menu+kBegin;
        orig.rdx=data.size(); orig.r9=orig.r10=reinterpret_cast<uintptr_t>(owner.begin);
        orig.r8=reinterpret_cast<uintptr_t>(owner.end);
        ScrollRender(orig); assert(!orig.rip);
        for(unsigned i=1;i<=kRows;++i){
            orig.rbx=orig.r11=i;
            if(path) ScrollAlternateLimit(orig); else ScrollPreserveCursor(orig);
            assert(orig.rdx==(i<kRows?data.size():kRows));
            assert(orig.r8-orig.r9==sizeof(scroll::Row)*data.size() && orig.r9==orig.r10);
        }
        assert(state.window.owner==0);
        for (uint32_t selected : {18u,19u,23u,30u,0u,10u,9u,3u,1u,0u,30u}) {
            owner.selected=selected;
            SafetyHookContext event{};
            event.rcx=event.rbx=menu; event.rdx=data.size();
            int prev=draws; ScrollHighlight(event);
            assert(event.rcx==menu && event.rbx==reinterpret_cast<uintptr_t>(&state.view));
            assert(state.phase==Phase::Idle && draws==prev+1);
            assert(data==initial && owner.begin==data.data() && owner.selected==selected);
            assert(owner.end==owner.begin+data.size());
            const auto* mirror=reinterpret_cast<const HighlightView*>(event.rbx);
            assert(mirror->begin[mirror->selected]==data[selected]);
            for(unsigned i=0;i<kRows;++i) {
                SafetyHookContext mouse{};
                mouse.rdi=i; mouse.rbx=menu; ScrollMouse(mouse);
                assert(data[mouse.rdi]==mirror->begin[i]);
                if(mouse.rdi==selected) assert(mirror->selected==i);
            }
        }
    }
    g_installed.store(false);
    SafetyHookContext off{};
    off.rdx=31; off.rcx=off.rbx=menu; ScrollHighlight(off);
    assert(off.rbx==menu);
    std::printf("callback simulation passed: two paths, %d redraws, nested guard, marker ID, 220 mouse targets, original cursor/%s intact\n", draws, "vector");
}
}
int main(){uss::Check();}
