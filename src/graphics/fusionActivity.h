#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
namespace Libs::Graphics::Activity {
inline bool Enabled() {
    static const bool on=[] {auto v=std::getenv("FUSION_CPU_TIMING");return v && *v=='1';}();
    return on;
}
inline int64_t Time(){return std::chrono::duration_cast<std::chrono::nanoseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count();}
enum Code { Callback=256, Gc, Flip, Flush, Drain, BuffCreate, Join, Upload, Download, Bda,
    Resolve, Close, Images, Refresh, FindImage, Preflush, ImageWriteBack, Count };
inline thread_local struct Ledger {
    int64_t time[Count]{},calls[Count]{},last{};
    unsigned id{};
} totals;
inline void Report(int64_t at){
    static std::mutex gate;
    std::lock_guard lock(gate);
    static FILE* out=std::fopen("activity.csv","w");
    static unsigned next{};
    if(!out)return;
    if(!totals.id)totals.id=++next;
    for(int i=0;i<Count;++i)if(totals.calls[i]){
        std::fprintf(out,"%lld,%u,%d,%lld,%lld\n",(long long)at,totals.id,i,(long long)totals.calls[i],(long long)totals.time[i]);
        totals.calls[i]=0;totals.time[i]=0;
    }
    totals.last=at;
}
class Scope {
    inline static thread_local Scope* top=nullptr;
    Scope* previous=nullptr;
    unsigned code;
    int64_t start=0;
public:
    explicit Scope(unsigned c):code(c){
        if(!Enabled())return;
        start=Time(); previous=top;
        if(previous)totals.time[previous->code]+=start-previous->start;
        top=this;
    }
    ~Scope(){
        if(!start)return;
        auto t=Time();
        totals.time[code]+=t-start;++totals.calls[code];
        top=previous;
        if(top)top->start=t;
        else if(t-totals.last>12000000)Report(t);
    }
};
}
