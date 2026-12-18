#pragma once
#include <atomic>
#include <cstdlib>
#include <cstdint>
namespace Libs::Graphics::Crossover {
// Only active in controlled replays. Each arm lasts eight native flips.
// Counterbalance both orders within 64 flips. Switches do not alter data validity.
inline std::atomic<unsigned> completed{};
inline bool Active(){
    static const bool on=[](){auto* s=std::getenv("FUSION_CROSSOVER");return s && *s=='1';}();
    return on;
}
inline bool Arm(unsigned bit){
    if(!Active())return true;
    constexpr unsigned order[]={0,1,3,2,2,3,1,0};
    unsigned n=completed.load(std::memory_order_relaxed);
    return n>=1473 && (order[((n-1473)/8)%8]&bit)!=0;
}
}
