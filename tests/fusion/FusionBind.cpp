#include "graphics/host_gpu/renderer/cache/fusionBind.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <random>

using namespace Libs::Graphics;
struct Buffer {
    uint64_t clean_begin{}, clean_end{}, clean_count{};
    bool operator==(const Buffer&) const = default;
};
struct Region {
    uint32_t dirty{};
    bool CpuClean() const { return dirty == 0; }
};
int main() {
    std::mt19937_64 rng(576720936);
    uint64_t walks=0, cached=0, clean=0;
    for (unsigned n=0; n<200000; ++n) {
        const uint64_t begin = rng() % 16384, end = begin + rng() % 16384;
        const uint64_t address = n % 4 ? rng() % 32768 : begin;
        const uint64_t bytes = 1 + rng() % 8192;
        const bool write = rng() % 5 == 0;
        const bool coarse = rng() % 2;
        const bool exact = rng() % 2;
        uint64_t epoch = 1;
        Buffer now{begin,end,rng()%3}, before=now;
        uint64_t stamp=UINT64_MAX, expected_stamp=stamp;
        auto count=[&](uint64_t a, uint64_t b) {return epoch + (a>>14) + (b>>14);};
        const bool known = !write && address >= before.clean_begin && bytes <= before.clean_end - address &&
                           before.clean_end > address && count(begin,end-begin)==before.clean_count;
        const bool walk = !known && (write || !(coarse || exact));
        if (!known) {
            if (!write) expected_stamp=count(address,bytes);
            if (!walk) before={address,address+bytes,expected_stamp};
        }
        const auto path=FusionBind::Probe(now,address,bytes,write,stamp,count,
            [&](uint64_t,uint64_t) {assert(!write);return coarse;},
            [&](uint64_t,uint64_t) {assert(!write && !coarse);return exact;});
        assert((path==FusionBind::Path::Walk)==walk);
        assert((path==FusionBind::Path::Cached)==known);
        assert(stamp==expected_stamp && before==now);
        walks+=walk; cached+=known; clean+=!walk&&!known;
    }
    // A writer racing the page lookup must invalidate the next proof.
    Buffer b{};
    uint64_t version=1,stamp=0;
    auto generation=[&](uint64_t,uint64_t){return version;};
    auto dirty=[](uint64_t,uint64_t){return false;};
    auto race=[&](uint64_t,uint64_t){++version;return true;};
    assert(FusionBind::Probe(b,8192,4096,false,stamp,generation,race,dirty)==FusionBind::Path::Coarse);
    assert(stamp==1 && b.clean_count==1);
    assert(FusionBind::Probe(b,8192,4096,false,stamp,generation,dirty,dirty)==FusionBind::Path::Walk);
    assert(stamp==2);
    // Force a reader immediately after the writer publishes its new stamp.
    std::atomic<bool> flag{true};
    b={8192,12288,version};
    FusionBind::PublishDirty(flag,[&]{
        ++version;
        auto readFlag=[&](uint64_t,uint64_t){return flag.load(std::memory_order_acquire);};
        assert(FusionBind::Probe(b,8192,4096,false,stamp,generation,readFlag,dirty)==FusionBind::Path::Walk);
        assert(stamp==version && b.clean_count!=version);
    });
    unsigned skipped=0;
    for (unsigned n=0;n<20000;++n) {
        std::array<Region,64> regions{};
        for(auto& r:regions) if(rng()%8==0)r.dirty=static_cast<uint32_t>(rng());
        const bool write=n%3==0;
        unsigned reference=0, seen=0;
        for(auto& r:regions) {
            reference+=r.dirty!=0;
            assert(!FusionBind::SkipRegion(false,write,r));
            if(FusionBind::SkipRegion(true,write,r)) {
                assert(!write && !r.dirty);++skipped;
            } else seen+=r.dirty!=0;
        }
        assert(seen==reference);
    }
    assert(cached && walks && clean && skipped);
    std::printf("200000 binding comparisons matched, 20000 mixed walks preserved all dirty regions, %u clean read locks avoided in test.\n",skipped);
}
