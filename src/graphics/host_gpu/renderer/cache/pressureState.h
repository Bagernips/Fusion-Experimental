#pragma once
#include "graphics/host_gpu/renderer/cache/FusionResidencyCore.h"
#include <algorithm>
namespace Libs::Graphics::FusionResidency {
// One GC pass, one physical observation. Retirement credits expire with that
// pass. Nothing here grants permission to drop dirty or guest-owned contents.
struct Pressure {
    uint64_t observed{}, budget{}, projected{};
    constexpr Pressure(uint64_t current,uint64_t cap)
        : observed(current), budget(cap), projected(current) {}
    constexpr void Retire(uint64_t local_bytes) { projected=Subtract(projected,local_bytes); }
    constexpr uint64_t ImageTrigger() const { return budget-budget/8; }
    constexpr uint64_t ImagePressure() const { return budget-budget/16; }
    static constexpr uint64_t GiB=uint64_t{1}<<30;
    constexpr uint64_t BufferTrigger() const {
        return std::max(GiB, Subtract(budget,std::max(GiB,6*std::min(budget,8*GiB)/10)));
    }
    constexpr uint64_t BufferCritical() const {
        return std::max(2*GiB, Subtract(budget,std::max(GiB/2,2*std::min(budget,8*GiB)/10)));
    }
    constexpr uint64_t BufferBudget() const {return std::max(budget,BufferCritical());}
};
}
