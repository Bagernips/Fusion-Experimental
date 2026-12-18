#pragma once

#include "common/debugCounters.h"
#include "graphics/host_gpu/renderer/temporalHistory.h"
#include "graphics/host_gpu/renderer/pipeline/descriptors.h"
#include "kernel/memory.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include "graphics/host_gpu/renderer/streamSlice.h"
#include <cstdlib>
#include <mutex>
#include <span>

namespace Libs::Graphics::FusionTemporal {
struct Observation {
    uint64_t request,submit;
    unsigned seq,age;
    float x,y;
    bool valid;
};
inline thread_local Observation lastObservation{};


// Inspect the known pass before the dispatch. A matching shape is necessary
// but insufficient for substitution. In particular no numeric depth convention,
// exposure units, camera jitter sign or guest history side effects are inferred.
inline const char* ValidateTemporalShape(
        std::span<const ShaderRecompiler::IR::ImageResource> slots,
        std::span<const TextureBinding> images,
        const std::array<uint32_t,3>& groups, const std::array<uint32_t,3>& local) {
    // Vulkan format numbers in guest binding order from the reference translation.
    constexpr std::array<unsigned,9> formats {9,76,9,122,83,13,64,9,64};
    if (slots.size() != formats.size() || images.size() != formats.size()) return "count";
    const auto& input = images[3].desc.info.extent;
    const auto& output = images[8].desc.info.extent;
    if (local != std::array<uint32_t,3>{8,8,1} || groups[2] != 1 ||
        uint64_t(groups[0])*8 != output.width || uint64_t(groups[1])*8 != output.height)
        return "dispatch";
    for (size_t i = 0; i < formats.size(); ++i) {
        const auto& r = slots[i];
        const auto& im = images[i];
        const bool out = i == 8;
        if (!im.image_id || !im.image_view || r.heap || r.indirect_capacity || r.atomic ||
            r.read == out || r.written != out) return "role";
        const auto& view = im.desc.view_info;
        const auto& info = im.desc.info;
        const auto& data = info.data;
        if (unsigned(view.format) != formats[i] || view.base_level || view.base_layer ||
            info.samples != 1 || !data.address || !data.size || data.address > UINT64_MAX-data.size)
            return "view";
        if (i != 0 && i != 7) {
            const auto& size = i == 6 || i == 8 ? output : input;
            if (info.extent.width != size.width || info.extent.height != size.height)
                return "shape";
        }
        for (size_t j = 0; j < i; ++j) {
            const auto& previous = images[j].desc.info.data;
            if (previous.address < data.address + data.size &&
                data.address < previous.address + previous.size) return "overlap";
        }
    }
    return nullptr;
}

// Diagnostic only. The reference translation of this pass uses read-only buffer
// descriptor 0 for its 2D coordinate transforms. Inspect only the constants
// used there. Never stage a readback or read guest pointers through a page fault.
inline void ObserveCoordinates(uint64_t submit, uint64_t hash, const PreparedBindings& bindings,
                               std::span<const ShaderRecompiler::IR::BufferResource> buffers,
                               BufferCache& cache,
                               std::span<const ShaderRecompiler::IR::ImageResource> slots,
                               std::array<uint32_t,3> groups, std::array<uint32_t,3> local) {
    lastObservation={};
    if (hash != 0x4d7c881f1d00794bull) return;
    static const bool enabled = [] {
        const auto* v = std::getenv("FUSION_TEMPORAL_CONSTANTS");
        return v && v[0] == '1' && !v[1];
    }();
    if (!enabled) return;
    static std::mutex mutex;
    static unsigned count = 0;
    std::lock_guard lock(mutex);
    const auto request = Common::DebugCounters::Get(Common::DebugCounters::Counter::FlipsRequested);
    const auto& images = bindings.images;
    const auto dimensions = [&](size_t i) {
        if (i >= images.size() || !images[i].image_id) return std::array<unsigned,2>{};
        const auto& e = images[i].desc.info.extent;
        return std::array<unsigned,2>{e.width,e.height};
    };
    const auto src = dimensions(3), dst = dimensions(8);
    const auto slot = std::find_if(buffers.begin(), buffers.end(),
                                   [](const auto& v) { return v.descriptor_index == 0; });
    constexpr std::array<unsigned,16> offsets {20,21,22,23,24,25,26,27,40,41,42,43,46,47,49,50};
    constexpr unsigned first = offsets.front(), last = offsets.back();
    std::array<uint32_t, last-first+1> block {};
    const auto source = bindings.buffer_sources.empty() ? PreparedBindings::BufferSource{} :
                                                         bindings.buffer_sources[0];
    bool from_stream = false;
    const auto inspect = [&]() -> const char* {
        if (slot == buffers.end() || !slot->read || slot->written || slot->atomic) return "binding";
        if (!source.address || source.size < (last+1)*4 || source.address % 4 ||
            source.address > UINT64_MAX - (last+1)*4) return "range";
        // Small, CPU-dirty constant ranges may have bypassed the backing
        // copy entirely. Read only the bytes of the committed descriptor
        // in the current tick's CPU-written stream, before it can wrap.
        if (!bindings.buffers.empty()) {
            const auto& bound=bindings.buffers[0];
            auto& stream=cache.GetUtilityBuffer(MemoryUsage::Stream);
            if (bound.buffer && bound.buffer==stream.Handle()) {
                const auto mapped=stream.Mapped();
                if (!mapped.data() || !ValidStreamSlice(bound.offset,bound.range,source.size,mapped.size()))
                    return "stream_range";
                const auto pos=bound.offset + (bound.range-source.size) + first*4;
                std::memcpy(block.data(),mapped.data()+pos,sizeof(block));
                from_stream=true;
                return nullptr;
            }
        }
        return "not_stream";
    };
    const char* error = inspect();
    // State belongs only to the recording thread. A token on a different
    // thread, missing input or changed view cannot grant history continuity.
    static thread_local ShadowHistory gate;
    {
        const char* invalid = error ? error : ValidateTemporalShape(slots, images, groups, local);
        HistoryCheck verdict{};
        if (invalid) {
            verdict = gate.Clear(invalid);
        } else {
            const auto& history = images[6].desc.info.data;
            const auto c = [&](unsigned i) { return std::bit_cast<float>(block[i-first]); };
            verdict = gate.Observe({uint64_t(request), history.address, history.size,
                src[0], src[1], dst[0], dst[1], c(20), c(21), c(22), c(23), c(24),
                c(25), c(26), c(27), c(42), c(43), c(46), c(47), c(49), c(50)});
        }
        if (verdict.continuous && from_stream && !invalid) {
            lastObservation={uint64_t(request),submit,count+1,verdict.age,
                std::bit_cast<float>(block[46-first]),std::bit_cast<float>(block[47-first]),true};
        }
    }
    ++count;
}
} // namespace Libs::Graphics::FusionTemporal

#include "LiveMotion.h"
namespace Libs::Graphics::LiveMotion {
inline void record(RenderContext& ctx,CommandBuffer& buffer,const PreparedBindings& b,uint64_t submit){
    if(!active())return;
    auto& r=ring();
    std::lock_guard lock(r.mutex);
    r.pending.reset();
    if(r.retired)return;
    const auto now=FusionTemporal::lastObservation;
    auto& queue=ctx.GetCommandScheduler();
    const uint64_t request=Common::DebugCounters::Get(Common::DebugCounters::Counter::FlipsRequested);
    if(!now.valid||now.request!=request||now.submit!=submit||&queue.Current()!=&buffer||
       b.images.size()!=9||b.images[8].desc.info.extent.width!=1920||
       b.images[8].desc.info.extent.height!=1080)return;
    constexpr unsigned inputs[]={1,4,3};
    for(auto slot:inputs){
        auto& binding=b.images[slot];
        const auto& img=ctx.GetTextureCache().GetImage(binding.image_id);
        const auto& backing=img.backing;
        if(!img.registered||img.held!=nullptr||img.info.IsDepth()||!backing.image||
           backing.image_type!=vk::ImageType::e2D||backing.layers!=1||backing.mip_levels!=1||
           backing.samples!=1||backing.format!=binding.desc.view_info.format||
           backing.extent.width!=width||backing.extent.height!=height||
           (binding.layout!=img.ReadLayout()&&binding.layout!=vk::ImageLayout::eGeneral)||
           !img.InState(binding.layout,vk::AccessFlagBits2::eShaderRead,{}))return;
    }
    Token t;
    for(auto& slot:r.slots){
        if(!slot){
            auto p=std::make_shared<Motion>();
            if(!p->init(ctx.GetGraphics()))return;
            slot=std::move(p);
        }
        if(slot.use_count()==1){t=slot;break;}
    }
    if(!t)return;
    t->owner=&queue;t->request=request;t->tick=queue.CurrentTick();t->submit=submit;
    t->age=now.age;t->seq=now.seq;t->x=now.x;t->y=now.y;
    using L=vk::ImageLayout;
    using A=vk::AccessFlagBits2;
    using S=vk::PipelineStageFlagBits2;
    const auto& cmd=buffer.Recorder();
    vk::ImageCopy copy{};
    copy.srcSubresource=copy.dstSubresource=vk::ImageSubresourceLayers{vk::ImageAspectFlagBits::eColor,0,0,1};
    copy.extent=vk::Extent3D{width,height,1};
    for(unsigned i=0;i<3;i++){
        auto& binding=b.images[inputs[i]];
        auto& src=ctx.GetTextureCache().GetImage(binding.image_id);
        vk::ImageMemoryBarrier2 barrier{};
        barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        barrier.image=vk::Image(t->handles[i]);
        barrier.subresourceRange=vk::ImageSubresourceRange{vk::ImageAspectFlagBits::eColor,0,1,0,1};
        barrier.oldLayout=L::eUndefined;barrier.newLayout=L::eTransferDstOptimal;
        barrier.srcStageMask=S::eTopOfPipe;barrier.dstStageMask=S::eCopy;barrier.dstAccessMask=A::eTransferWrite;
        vk::DependencyInfo dep{};dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&barrier;
        cmd.pipelineBarrier2(dep);
        src.Transit(L::eTransferSrcOptimal,A::eTransferRead,{},cmd);
        cmd.copyImage(src.backing.image,L::eTransferSrcOptimal,barrier.image,L::eTransferDstOptimal,1,&copy);
        src.Transit(binding.layout,A::eShaderRead,{},cmd);
        barrier.oldLayout=L::eTransferDstOptimal;barrier.newLayout=L::eShaderReadOnlyOptimal;
        barrier.srcStageMask=S::eCopy;barrier.srcAccessMask=A::eTransferWrite;
        barrier.dstStageMask=S::eComputeShader;barrier.dstAccessMask=A::eShaderRead;
        cmd.pipelineBarrier2(dep);
    }
    queue.DeferOperation([t]{});
    r.pending=std::move(t);
}
}
