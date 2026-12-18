#include "graphics/host_gpu/renderer/pipeline/fusionCommandPlans.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>

namespace Plans = Libs::Graphics::CommandPlans;

struct Write {
    uint32_t binding{}, count{}, type{};
    const unsigned* pImageInfo{};
    const unsigned* pBufferInfo{};
    uint64_t dstSet{};
    bool operator==(const Write&) const = default;
};
using Plan = Plans::StagePlan<Write, 59, 1, 51>;
using Cache = Plans::Cache<Plan, 2>; // force collisions
static Write scalar(uint32_t stage, uint8_t kind, uint32_t count) {
    return {stage*59u + kind, count, kind == 51 ? 3u : kind >= 1 && kind < 51 ? 2u : 1u};
}
struct Stage {
    uint64_t mask{};
    Plan::Counts counts{};
    uint32_t type{};
    bool operator==(const Stage&) const = default;
};
static bool lookup(Plan& p, const Stage& s) {
    return p.Resolve(s.type, s.mask, s.counts, [&](uint8_t k, uint32_t count) { return scalar(s.type,k,count); });
}

static void checkPlan() {
    Cache c;
    std::mt19937_64 rand(0xdec123);
    constexpr uint64_t mask = (1ull<<59)-1;
    std::array<unsigned,4*59> buffers;
    std::array<unsigned,4*59*8> images;
    std::array<unsigned,4*59*8> otherImages;
    std::vector<Write> actual, expected;
    std::array<Stage,4> command{};
    unsigned hits=0, rebuilt=0;
    for (unsigned i=0;i<16000;++i) {
        Cache::Scope scope(&c);
        assert(scope.cache);
        Cache::Scope nested(&c);
        assert(!nested.cache);
        actual.clear();
        expected.clear();
        std::array<const Plan*,4> plans{};
        size_t reservation=0;
        const size_t stages=i%4+1;
        for (unsigned j=0;j<stages;++j) {
            auto& s=command[j];
            if (i%8==0) {
                s.type=rand()%7;
                s.mask=rand()&mask;
                for(auto& n:s.counts)n=rand()%9;
            } else if (i%8==1) {
                s.counts[12]=(s.counts[12]+1)%9; // same mask, possibly different offsets
            } else if (i%8==2) {
                s.type=(s.type+1)%7;
            } else if (i%8==3) {
                s.mask^=1ull<<(rand()%59);
            }
            auto& p=c.Slot(j,s.mask,s.type);
            if(lookup(p,s))++hits; else ++rebuilt;
            plans[j]=&p;
            reservation+=p.slots;
        }
        auto& live=i%2 ? images : otherImages;
        size_t cursor=0;
        for (unsigned j=0;j<stages;++j) {
            const auto& p=*plans[j];
            const auto& s=command[j];
            const auto base=cursor;
            for (uint8_t k=0;k<59;++k) {
                if (!(s.mask&(1ull<<k))) continue;
                auto w=scalar(s.type,k,s.counts[k]);
                if(k>=1 && k<=51) {
                    if(k<51)assert(p.starts[k-1]==cursor-base);
                    if(w.count)w.pImageInfo=&live[cursor];
                    cursor+=w.count;
                }else w.pBufferInfo=&buffers[(j*59+k+i)%buffers.size()];
                expected.push_back(w);
            }
            auto offset=base+p.imageSlots;
            p.Materialize(actual,live.data(),base,[&](uint8_t k,Write& w) {
                if(k==51) {
                    if(w.count)w.pImageInfo=&live[offset];
                    offset+=w.count;
                }else w.pBufferInfo=&buffers[(j*59+k+i)%buffers.size()];
            });
            assert(offset==cursor);
            for(const auto& w:p.writes)assert(!w.dstSet && !w.pBufferInfo && !w.pImageInfo);
        }
        assert(cursor==reservation && actual==expected);
        for(auto& w:actual)w.dstSet=i+1;
    }
    Plan scratch{};
    Stage zero{};
    assert(!lookup(scratch,zero) && lookup(scratch,zero));
    Stage full{mask,{},2};
    full.counts.fill(7);
    assert(!lookup(scratch,full) && lookup(scratch,full));
    assert(scratch.slots==51*7 && scratch.imageSlots==50*7);
    Stage changed=full;
    ++changed.counts[50];
    assert(!lookup(scratch,changed) && scratch.slots==51*7+1);
    changed.type=5;
    assert(!lookup(scratch,changed));
    assert(hits && rebuilt);
    std::printf("40000 stage comparisons matched. Hits %u, rebuilds %u. Dynamic pointers and set isolation passed.\n",hits,rebuilt);
}

static void checkGroups() {
    std::mt19937 rand(101);
    // Active group data moves into a parking slot on the first inactive call.
    // Both implementations must generate the same ordered set of park events.
    std::vector<unsigned> old,fast,oldPark,fastPark;
    size_t previous=0,skipped=0;
    for(unsigned n=1;n<=10000;++n) {
        size_t count=rand()%65;
        old.resize(std::max(old.size(),count));
        fast.resize(old.size());
        std::vector<bool> group(count);
        for(size_t i=0;i<count;++i)group[i]=rand()%4==0;
        const auto clean=[&](auto& v,auto& parked,size_t limit){
            for(size_t i=0;i<limit;++i) {
                if(i<count && group[i])continue;
                if(v[i])parked.push_back(v[i]);
                v[i]=0;
            }
            for(size_t i=0;i<count;++i) if(group[i])v[i]=n*65+i;
        };
        const auto stop=Plans::CleanupCount(previous,fast.size());
        clean(old,oldPark,old.size());
        clean(fast,fastPark,stop);
        assert(old==fast && oldPark==fastPark);
        skipped+=old.size()-stop;
        previous=count;
    }
    std::printf("10000 group changes matched, %zu stale slot scans avoided.\n",skipped);
}

int main(){checkPlan();checkGroups();}
