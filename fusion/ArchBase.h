#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>

// Private command-thread wall-clock samples. No stack walking, secondary thread,
// added device calls or capture lock. Close changes the active code before returning.
namespace ArchBase {
using U=std::uint64_t;
using Byte=unsigned char;
enum Code:Byte { Queue=1, NoWork, Blocked, Callback, Gc, Flip, Flush, Pm4, Submit, Begin, Backlog,
    WaitSent, Priority, Device, Secondary, Readback, OtherDraw, OtherCompute, Draw=32, Compute=64 };
inline U now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count();}
struct Trace {
    std::FILE* file{};
    std::FILE* ticks{};
    static constexpr U step=25300;
    U next{},seen{};
    Byte code=Queue,base{};
    Byte bytes[32768]{};
    unsigned count{};
    void advance(U t){
        if(t<next)return;
        U remaining=1+(t-next)/step;
        next+=remaining*step;
        while(remaining){
            auto n=sizeof(bytes)-count;
            if(n>remaining)n=static_cast<unsigned>(remaining);
            std::memset(bytes+count, code,n);
            remaining-=n;
            count+=static_cast<unsigned>(n);
            if(count==sizeof(bytes)){
                std::fwrite(bytes,1,count,file);
                count=0;
            }
        }
    }
    void set(Byte c){
        if(c==code)return;
        advance(now());code=c;
    }
    void completed(U k){
        if(k>seen && ticks){
            const U record[]={k,now()};
            std::fwrite(record,sizeof(U),2,ticks);
            seen=k;
        }
    }
};
inline thread_local Trace* active=nullptr;
struct Session {
    Trace samples{};
    Session(){
        const auto* flag=std::getenv("FUSION_ARCH_BASE");
        if(!flag || *flag!='1')return;
        samples.file=std::fopen("arch-phases.bin","wbx");
        if(!samples.file)return;
        samples.ticks=std::fopen("arch-known.bin","wbx");
        samples.next=now();
        const U h[]={samples.next,Trace::step};
        std::fwrite(h,sizeof(U),2,samples.file);
        active=&samples;
    }
    ~Session(){
        if(!samples.file)return;
        active=nullptr;
        samples.advance(now());
        std::fwrite(samples.bytes,1,samples.count,samples.file);
        std::fclose(samples.file);
        if(samples.ticks)std::fclose(samples.ticks);
    }
};
struct Scope {
    Trace* trace=active;
    Byte old{},old_base{};
    explicit Scope(Byte c){
        if(!trace)return;
        old=trace->code;old_base=trace->base;trace->set(c);
        if(c==Draw||c==Compute)trace->base=c;
    }
    ~Scope(){if(trace){trace->set(old);trace->base=old_base;}}
    Scope(const Scope&)=delete;
};
inline void mark(unsigned i){if(active&&active->base)active->set(static_cast<Byte>(active->base+i));}
inline Byte phase(unsigned i){return static_cast<Byte>((active?active->base:0)+i);}
}

