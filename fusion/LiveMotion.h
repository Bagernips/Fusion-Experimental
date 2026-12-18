#pragma once
#include "common/debugCounters.h"
#include "graphics/host_gpu/graphicContext.h"
#include "graphics/host_gpu/renderer/commandScheduler.h"
#include "graphics/host_gpu/renderer/renderContext.h"
#include <vk_mem_alloc.h>
#include <array>
#include <memory>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace Libs::Graphics::LiveMotion {
inline bool active() {
    static const bool on=[]{
        const auto* p=std::getenv("FUSION_BASE_FG");
        const auto* u=std::getenv("FUSION_ULTRA");
        return u && u[0]=='1' && !u[1] && p && p[0]=='1' && !p[1];
    }();
    return on;
}
inline bool high(){
        static const bool highMode=std::getenv("FUSION_ULTRA_936")!=nullptr;
        return highMode;
    }
    inline const unsigned width=high()?1664:1280, height=high()?936:720;
struct Motion {
    VkDevice device{};
    VmaAllocator allocator{};
    VkImage handles[3]{};
    VmaAllocation allocations[3]{};
    VkImageView views[3]{};
    vk::ImageView depth{}, velocity{}, colour{};
    const void* owner{};
    uint64_t request{},tick{},submit{};
    unsigned seq{},age{};
    float x{},y{};
    Motion()=default;
    Motion(const Motion&)=delete;
    Motion& operator=(const Motion&)=delete;
    ~Motion(){
        for(unsigned i=0;i<3;i++){
            if(views[i])VULKAN_HPP_DEFAULT_DISPATCHER.vkDestroyImageView(device,views[i],nullptr);
            if(handles[i])vmaDestroyImage(allocator,handles[i],allocations[i]);
        }
    }
    bool init(GraphicContext& g){
        device=g.device;
        allocator=g.allocator;
        for(unsigned i=0;i<3;i++){
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType=VK_IMAGE_TYPE_2D;
            ci.format=i==2?VK_FORMAT_B10G11R11_UFLOAT_PACK32:i?VK_FORMAT_R16G16_SFLOAT:VK_FORMAT_R16_SFLOAT;
            ci.extent={width,height,1};
            ci.mipLevels=ci.arrayLayers=1;
            ci.samples=VK_SAMPLE_COUNT_1_BIT;
            ci.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
            VmaAllocationCreateInfo local{};
            local.usage=VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
            local.flags=VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT;
            if(vmaCreateImage(allocator,&ci,&local,&handles[i],&allocations[i],nullptr)!=VK_SUCCESS)return false;
            VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image=handles[i];vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=ci.format;
            vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            if(VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateImageView(device,&vi,nullptr,&views[i])!=VK_SUCCESS)return false;
        }
        depth=vk::ImageView(views[0]);velocity=vk::ImageView(views[1]);colour=vk::ImageView(views[2]);
        return true;
    }
};
using Token=std::shared_ptr<Motion>;
// No weak owners. Only the producer can reuse a slot, after the last frame,
// history token and both schedulers' completion callbacks have released it.
struct Ring {
    std::mutex mutex;
    std::array<Token,6> slots{};
    Token pending{};
    bool retired=false;
};
inline Ring& ring(){ static Ring r;return r; }
inline void shutdown(){
    auto& r=ring();
    std::lock_guard lock(r.mutex);
    r.retired=true;
    r.pending.reset();
    for(auto& s:r.slots)s.reset();
}
inline bool adjacent(const Token& a,const Token& b){
    return a && b && a->owner==b->owner && a->tick<b->tick && a->submit<b->submit &&
        a->request+1==b->request && a->age+1==b->age && a->seq+1==b->seq;
}
// Set only around FlipQueue::Prepare's call to PrepareFrame on this thread.
// A completed dispatch precedes the reservation of its one-based native flip.
extern thread_local uint64_t preparing;
inline Token take(){
    if(!active())return {};
    auto& r=ring();
    std::lock_guard lock(r.mutex);
    auto t=std::move(r.pending);
    if(!t)return {};
    const bool match=t->request+1==preparing;
    static unsigned ok=0,miss=0;
    auto count=match?++ok:++miss;
    if(count<=3||count%300==0)
        std::fprintf(stderr,"[base-motion] request=%llu flip=%llu ok=%u mismatch=%u\n",
            (unsigned long long)t->request,(unsigned long long)preparing,ok,miss);
    return match?t:Token{};
}
} // namespace Libs::Graphics::LiveMotion
