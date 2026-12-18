#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
namespace LiveRate {
inline std::atomic<float> native{},generated{};
inline bool enabled(){static bool on=std::getenv("FUSION_BASE_FG")!=nullptr;return on;}
inline void mark(const char* kind,uint64_t request){
    if(!enabled())return;
    using namespace std::chrono;
    auto n=duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    static auto start=n;
    static int a=0,b=0;
    static auto* log=std::fopen("base-presents.csv","w");
    static bool first=true;
    if(log){
        if(first){std::fprintf(log,"steady_ns,kind,request\n");first=false;}
        std::fprintf(log,"%lld,%s,%llu\n",(long long)n,kind,(unsigned long long)request);
        if(n-start>=250000000)std::fflush(log);
    }
    if(kind[0]=='n')++a;
    if(kind[0]=='g')++b;
    if(n-start>=1000000000){
        native.store(float(a*1e9/(n-start)));generated.store(float(b*1e9/(n-start)));
        a=b=0;start=n;
    }
}
}

