// Test-only adapter between synthetic Unicorn state and the same C++ callbacks.
// All buffers belong to this unit test. The game plug-in does not contain this file.
#include "staff_ui.hpp"
namespace ui=uss::staff_ui;
using ui::Word;
extern "C" __declspec(dllexport) unsigned RunFixture(unsigned site,Word* r,unsigned char* data,Word result,unsigned enabled){
    ui::Ctx c{};
    c.rax=r[0];c.rbx=r[1];c.rcx=r[2];c.rdx=r[3];c.rsi=r[4];c.rdi=r[5];c.r8=r[6];c.r9=r[7];
    c.r12=r[8];c.r13=r[9];c.rip=r[10];c.rflags=r[11];
    std::memcpy(&c.xmm0,r+12,16);
    const auto temp=reinterpret_cast<Word>(data);
    const bool capture=site==0x02186F94 || site==0x021874C8;
    const bool flags=site==0x02186DFA || site==0x02187129;
    const bool lookup=site==0x00311A97;
    if(capture && c.r9)c.r9=temp;
    if(flags && c.rbx)c.rbx=temp;
    if(lookup && c.rax)c.rax=temp;
    ui::ready=enabled!=0;
    for(const auto& item : ui::sites)if(item.offset==site){
        if (site==0x01E5752A) {
            // The test passes two *values* from the offline fixture. No game address is read.
            Word pair[2]{};
            std::memcpy(pair,data,sizeof(pair));
            Word svc=reinterpret_cast<Word>(&pair[0])-0x3F96A0;
            const Word saved=ui::base;
            ui::base=reinterpret_cast<Word>(&svc)-0x04E36620;
            item.run(c);
            ui::base=saved;
        } else item.run(c);
        if(capture)c.r9=r[7];
        unsigned count=0;
        if(flags){
            if(c.rbx && c.rbx!=temp) {
                count=128; std::memcpy(data,reinterpret_cast<const void*>(c.rbx),count); c.rbx=result;
            }else c.rbx=r[1];
        }
        if(lookup){
            if(c.rax==reinterpret_cast<Word>(ui::active.data())){
                count=128; std::memcpy(data,ui::active.data(),count);c.rax=result;
            }else c.rax=r[0];
        }
        if(site==0x02557514 && c.rdx!=r[3]){
            if(c.rdx!=reinterpret_cast<Word>(ui::custom.tabs.data()) &&
               c.rdx!=reinterpret_cast<Word>(ui::learning.tabs.data()))return 0xFFFFFFFF;
            count=240;std::memcpy(data,reinterpret_cast<void*>(c.rdx),count);c.rdx=result;
        }
        r[0]=c.rax;r[1]=c.rbx;r[2]=c.rcx;r[3]=c.rdx;r[4]=c.rsi;r[5]=c.rdi;r[6]=c.r8;r[7]=c.r9;
        r[8]=c.r12;r[9]=c.r13;r[10]=c.rip;r[11]=c.rflags;
        std::memcpy(r+12,&c.xmm0,16);
        return count;
    }
    return 0xFFFFFFFF;
}

// Dedicated synthetic overview fixture. The production plugin never calls this.
extern "C" __declspec(dllexport) unsigned RunOverview(unsigned site,Word* r,unsigned char* data,Word result,unsigned enabled){
    ui::Ctx c{};
    c.rax=r[0];c.rbx=r[1];c.rcx=r[2];c.rdx=r[3];c.rsi=r[4];c.rdi=r[5];c.r8=r[6];c.r9=r[7];
    c.r12=r[8];c.r13=r[9];c.rip=r[10];c.rflags=r[11];c.r14=r[12];c.r15=r[13];
    ui::ready=enabled!=0;
    for(const auto& item:ui::sites) if(item.offset==site) {
        const bool activeRow=(site==0x02182127 || site==0x0211533B) && c.rax &&
            std::memcmp(data,ui::active.data(),128)==0;
        if(activeRow)c.rax=reinterpret_cast<Word>(ui::active.data());
        item.run(c);
        unsigned count=0;
        if(activeRow){
            if(c.rax==reinterpret_cast<Word>(ui::visible.data())){
                count=128; std::memcpy(data,ui::visible.data(),count); c.rax=result;
            }else c.rax=r[0];
        }
        r[0]=c.rax;r[1]=c.rbx;r[2]=c.rcx;r[3]=c.rdx;r[4]=c.rsi;r[5]=c.rdi;r[6]=c.r8;r[7]=c.r9;
        r[8]=c.r12;r[9]=c.r13;r[10]=c.rip;r[11]=c.rflags;r[12]=c.r14;r[13]=c.r15;
        return count;
    }
    return 0xFFFFFFFF;
}
