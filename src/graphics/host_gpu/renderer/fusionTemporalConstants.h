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
    if (hash != 0x4d7c881f1d00794bull) return;
    static const bool enabled = [] {
        const auto* v = std::getenv("FUSION_TEMPORAL_CONSTANTS");
        return v && v[0] == '1' && !v[1];
    }();
    if (!enabled) return;
    static std::mutex mutex;
    static unsigned count = 0;
    std::lock_guard lock(mutex);
    if (count >= 8192) return;
    static std::FILE* out = [] {
        auto* f = std::fopen("temporal-coordinates.csv", "w");
        if (f) std::fputs("steady_ns,requests,submit,seq,status,width,height,out_w,out_h,descriptor_bytes,"
                          "c20,c21,c22,c23,c24,c25,c26,c27,c40,c41,c42,c43,c46,c47,c49,c50,from_stream\n", f);
        return f;
    }();
    if (!out) return;
    const auto request = Common::DebugCounters::Get(Common::DebugCounters::Counter::FlipsRequested);
    const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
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
        const uint64_t address = source.address + first*4;
        if (cache.HasGpuDirtyBytes(address, sizeof(block))) return "gpu_dirty";
        if (cache.IsRegionCpuModified(address, sizeof(block))) return "cpu_dirty";
        if (!Libs::LibKernel::Memory::TryReadBacking(address, block.data(), sizeof(block))) return "unmapped";
        if (cache.IsRegionCpuModified(address, sizeof(block))) return "changed";
        return nullptr;
    };
    const char* error = inspect();
    // State belongs only to the recording thread. A token on a different
    // thread, missing input or changed view cannot grant history continuity.
    static thread_local ShadowHistory gate;
    static std::FILE* shadow = [] {
        auto* f = std::fopen("temporal-shadow.csv","w");
        if (f) std::fputs("requests,submit,seq,reason,inferred_age,streak,continuous,external_enabled\n", f);
        return f;
    }();
    if (shadow) {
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
        std::fprintf(shadow, "%" PRIu64 ",%" PRIu64 ",%u,%s,%u,%u,%d,0\n",
                     uint64_t(request), submit, count+1, verdict.reason, verdict.age,
                     verdict.consecutive, int(verdict.continuous));
        if ((count+1)%64 == 0) std::fflush(shadow);
    }
    std::fprintf(out, "%" PRId64 ",%" PRIu64 ",%" PRIu64 ",%u,%s,%u,%u,%u,%u,%" PRIu64,
                 int64_t(now), uint64_t(request), submit, ++count, error ? error : "sample",
                 src[0], src[1], dst[0], dst[1], source.size);
    for (unsigned i : offsets) {
        if (error) std::fputc(',', out);
        else std::fprintf(out, ",%.9g", double(std::bit_cast<float>(block[i-first])));
    }
    std::fprintf(out, ",%d\n", int(from_stream));
    if (count % 64 == 0) std::fflush(out);
}
} // namespace Libs::Graphics::FusionTemporal
