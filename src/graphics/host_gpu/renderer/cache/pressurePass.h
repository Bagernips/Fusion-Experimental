#pragma once
#include <chrono>
#include "graphics/host_gpu/renderer/cache/pressureState.h"
#include "graphics/host_gpu/graphicContext.h"
#include "common/debugCounters.h"
#include <vk_mem_alloc.h>
#include <cstdlib>
#include <utility>
namespace Libs::Graphics::FusionResidency {
inline bool Shared() {
    static const bool on=[] { const auto* s=std::getenv("FUSION_SHARED_PRESSURE"); return s && *s=='1'; }();
    return on;
}
struct Pass {
    inline static thread_local Pass* current{};
    GraphicContext& ctx;
    Pass* previous;
    Pressure reading{0,0};
    explicit Pass(GraphicContext& g):ctx(g),previous(std::exchange(current,this)) {
        if(!Shared() || !g.CanReportMemoryUsage() || !g.allocator ||
           g.physical_device_properties.deviceType!=vk::PhysicalDeviceType::eDiscreteGpu) return;
        // VMA's block accounting alone can miss changes in the driver's budget.
        static thread_local VmaAllocator last_allocator{};
        static thread_local uint64_t last_flip=UINT64_MAX;
        const auto flip=Common::DebugCounters::Get(Common::DebugCounters::Counter::FlipsRequested);
        // FlipsRequested may be disabled when neither the overlay nor capture is active.
        static thread_local std::chrono::steady_clock::time_point last_update{};
        const auto now=std::chrono::steady_clock::now();
        if(last_flip!=flip || last_allocator!=g.allocator || now-last_update>=std::chrono::milliseconds(50)) {
            last_update=now;
            vmaSetCurrentFrameIndex(g.allocator,static_cast<uint32_t>(flip));
            last_flip=flip; last_allocator=g.allocator;
        }
        VmaBudget heaps[VK_MAX_MEMORY_HEAPS]{};
        vmaGetHeapBudgets(g.allocator,heaps);
        uint64_t usage=0,cap=0;
        const auto& mem=g.physical_device_memory_properties;
        for(uint32_t i=0;i<mem.memoryHeapCount;++i) {
            if(!(mem.memoryHeaps[i].flags & vk::MemoryHeapFlagBits::eDeviceLocal)) continue;
            if(!heaps[i].budget) return;
            usage+=heaps[i].usage;
            cap+=heaps[i].budget;
        }
        reading=Pressure(usage,Subtract(cap,std::min(cap/8,Pressure::GiB)));
    }
    Pass(const Pass&)=delete;
    ~Pass(){current=previous;}
    static Pressure* Get(const GraphicContext& g) {
        return current && &current->ctx==&g && current->reading.budget ? &current->reading : nullptr;
    }
};
}
