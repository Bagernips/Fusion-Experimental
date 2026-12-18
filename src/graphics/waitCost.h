#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <mutex>
namespace Libs::Graphics::WaitCost {
using Clock=std::chrono::steady_clock;
enum Reason{Other,Release,Query,Read,EarlyRead,Reclaim,Count};
inline thread_local Reason reason=Other;
inline bool Enabled(){static const bool on=[] {auto* f=std::getenv("FUSION_WAIT_COST");return f && *f=='1';}();return on;}
struct Scope{
    Reason last;
    explicit Scope(Reason v):last(reason){reason=v;}
    ~Scope(){reason=last;}
};
inline uint64_t Now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();}
struct Span{
    uint64_t start{Enabled()? Now():0};
    ~Span(){
        if(!start)return;
        static std::mutex mutex;
        static FILE* out=[] {auto* f=std::fopen("wait-events.csv","w");if(f)std::fputs("steady_ns,thread,reason,calls,ns,longest_ns\n",f);return f;}();
        if(!out)return;
        static std::atomic<unsigned> gen{};
        static thread_local unsigned id=++gen;
        static thread_local uint64_t calls[Count]{},ns[Count]{},maximum[Count]{},last{};
        auto now=Now(), duration=now-start;
        ++calls[reason];ns[reason]+=duration;
        if(duration>maximum[reason])maximum[reason]=duration;
        if(now-last<50000000 && duration<10000000)return;
        std::lock_guard guard(mutex);
        static const char* labels[]={"other","release","occlusion","download","preflush","reclaim"};
        for(unsigned i=0;i<Count;++i) if(calls[i]){
            std::fprintf(out,"%llu,%u,%s,%llu,%llu,%llu\n",(unsigned long long)now,id,labels[i],(unsigned long long)calls[i],(unsigned long long)ns[i],(unsigned long long)maximum[i]);
            calls[i]=ns[i]=maximum[i]=0;
        }
        last=now;
    }
};
}
