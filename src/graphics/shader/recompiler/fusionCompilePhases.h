#pragma once
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdint>

namespace FusionCompile {
inline thread_local bool demand{};
struct DemandScope {
    const bool old=demand;
    DemandScope(){demand=true;}
    ~DemandScope(){demand=old;}
};
struct Phases {
    using Clock = std::chrono::steady_clock;
    uint64_t hash;
    Clock::time_point start, last;
    long long elapsed[5]{};
    unsigned index{};
    static bool Enabled(){
        static const bool on=[]{
            auto* v=std::getenv("FUSION_PHASES");
            return v && v[0]=='1' && !v[1];
        }();
        return on;
    }
    explicit Phases(uint64_t shader):hash(shader) {
        if(Enabled()) start=last=Clock::now();
    }
    void Step(){
        if(!Enabled() || index>=5) return;
        const auto now=Clock::now();
        elapsed[index++]=std::chrono::duration_cast<std::chrono::microseconds>(now-last).count();
        last=now;
    }
    void Finish(const char* name) {
        if(!Enabled())return;
        Step();
        using Ns = std::chrono::nanoseconds;
        std::fprintf(stderr,"[fusion-phase] pass=%s hash=%016llx begin=%lld end=%lld us=%lld,%lld,%lld,%lld,%lld demand=%d\n",
            name,static_cast<unsigned long long>(hash),
            static_cast<long long>(std::chrono::duration_cast<Ns>(start.time_since_epoch()).count()),
            static_cast<long long>(std::chrono::duration_cast<Ns>(last.time_since_epoch()).count()),
            elapsed[0],elapsed[1],elapsed[2],elapsed[3],elapsed[4],int(demand));
    }
};
}
