#pragma once
#include "RelayClock.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
extern "C" __declspec(dllimport) void* __stdcall GetCurrentThread(void);
extern "C" __declspec(dllimport) int __stdcall QueryThreadCycleTime(void*,unsigned long long*);
namespace GuestProbe {
using U=unsigned long long;
inline U now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline bool enabled(){static bool on=[](){auto v=std::getenv("FUSION_GUEST_PROBE");return v&&*v=='1';}();return on;}
inline std::atomic<unsigned> frames{};
inline bool active(){auto f=frames.load(std::memory_order_relaxed);return f>=1200&&f<=2700;}
inline U tid(){return GetCurrentThreadId();}
inline U cycles(){U n=0;QueryThreadCycleTime(GetCurrentThread(),&n);return n;}
inline U key(const volatile void* p){U v=reinterpret_cast<uintptr_t>(p);return ((v^(v>>19))*0xe9846af9b1a615dULL)>>24;}
inline U key(long long v){return (static_cast<U>(v)*0xe9846af9b1a615dULL)>>24;}
inline void row(U a,U b,U code,U token=0,U extra=0,U cpu=0) {
    static auto* file=[](){auto* f=std::fopen("guest-events.bin","wbx");if(f)std::setvbuf(f,nullptr,_IOFBF,262144);return f;}();
    if(!file)return;
    static std::atomic<unsigned> n{};
    const auto idx=n.fetch_add(1,std::memory_order_relaxed);
    if(idx>=2500000){if(idx==2500000)std::fprintf(stderr,"[guest-probe] cap reached\n");return;}
    const U entry[]={a,b,tid(),code,token,extra,cpu};
    std::fwrite(entry,sizeof(entry),1,file);
}
inline void name(const char* text,U guest){
    if(!enabled())return;
    RelayClock::owner=static_cast<unsigned>(tid());
    U words[3]={};if(text)std::memcpy(words,text,std::strlen(text)<23?std::strlen(text):23);
    U t=now();row(t,guest,1,words[0],words[1],words[2]);
}
inline void point(U code,U token,U extra=0){
    if(active()){U t=now();row(t,t,code,token,extra,cycles());}
}
inline void frame(U id){
    if(enabled()){auto n=frames.fetch_add(1,std::memory_order_relaxed)+1;point(13,id,n);
        RelayClock::recording.store(active(),std::memory_order_relaxed);
        static unsigned readpos=0;
        const U before=now(), ticks=__builtin_readcyclecounter(),after=now();
        if(n>=1198&&n<2710)row(before,after,70,ticks,n);
        while(readpos<65536){
            auto& record=RelayClock::notes[readpos];
            if(!record.ready.load(std::memory_order_acquire))break;
            row(before,after,70+record.site,record.stamp,record.tid,readpos);
            ++readpos;
        }}
}
struct Wait {
    U start,code,token;
    Wait(U k,U id=0):start(active()?now():0),code(k),token(id){}
    ~Wait(){if(start){auto t=now();if(t-start>=30000)row(start,t,code,token,0,cycles());}}
    Wait(const Wait&)=delete;
};
}

namespace FiveGuestProbe {
using U=GuestProbe::U;
inline std::atomic<U> caller{};
inline std::atomic<U> ends[64]{};
inline std::atomic<unsigned> published{};
inline U hash(U v){return GuestProbe::key(reinterpret_cast<const void*>(v));}
inline void observe(U a,U b,U ip,U base,U count){
    const U x=caller.load(std::memory_order_relaxed);
    if(!x||ip<x-19||ip>=x+25||!base||!count||count>(1ull<<28)||base>~U(0)-count*4)return;
    const U end=base+count*4-4;
    GuestProbe::row(a,b,73,hash(base),count*4,hash(end));
    // Single writer is the registered guest-main sampling thread.
    for(auto& slot:ends){
        const auto known=slot.load(std::memory_order_relaxed);
        if(known==end)return;
        if(!known){slot.store(end,std::memory_order_release);return;}
    }
}
inline void range(U begin,U bytes,unsigned code){
    if(!bytes||!GuestProbe::active())return;
    for(auto& slot:ends){
        const U at=slot.load(std::memory_order_acquire);
        if(!at)return;
        if(at>=begin&&at-begin<bytes&&bytes-(at-begin)>=4){
            const auto stamp=GuestProbe::now();
            if(published.fetch_add(1,std::memory_order_relaxed)<50000)
                GuestProbe::row(stamp,stamp,code,hash(begin),bytes,hash(at));
        }
    }
}
}
