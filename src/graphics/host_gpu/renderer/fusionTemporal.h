#pragma once

#include "common/debugCounters.h"
#include "graphics/host_gpu/renderer/pipeline/descriptors.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <span>

// Observation only, after descriptor commit. No guest reads or payloads, GPU
// queries, resource transitions, extra bindings, or history substitutions.
namespace Libs::Graphics::FusionTemporal {

inline bool Enabled() {
	static const bool enabled = [] {
		const char* v = std::getenv("FUSION_TEMPORAL_TRACE");
		return v && v[0] == '1' && v[1] == '\0';
	}();
	return enabled;
}

constexpr uint64_t Merge = 0x0cd99ace1ed451f6ull;

constexpr bool Candidate(uint64_t hash) {
	// Compute stages seen at merge cadence on both base runs and not on
	// either Pro run. This selects trace detail; it does not identify TAA.
	switch (hash) {
	case 0x131310dc368fef46ull: case 0xd12da2355b23cfe7ull:
	case 0xa1a595bc953e5551ull: case 0x97a82231ee561b40ull:
	case 0xcd5a202c87f06bcaull: case 0xa8357d5b010cc985ull:
	case 0x43dae8792ebde7afull: case 0xd18adac417c5bda2ull:
	case 0x4d7c881f1d00794bull: case 0xf54c7f21511e8e59ull:
	case 0x122d6b917cafbee4ull: case 0x76d0a433e2eb0da8ull: return true;
	default: return false;
	}
}

// Consecutive triples show history swaps. Leave most gameplay uninstrumented.
// Includes earlier samples if the game fails to reach the combat segment.
constexpr bool Window(uint64_t n) {
	return n == 420 || n == 1100 || (n >= 1492 && n <= 1494) ||
	       (n >= 1650 && n <= 1652) || (n >= 1910 && n <= 1912) ||
	       (n >= 2420 && n <= 2422) || (n >= 3200 && n <= 3202) ||
	       (n >= 3890 && n <= 3892);
}

struct Trace {
	std::mutex mutex;
	std::FILE* stream = nullptr;
	char buffer[65536]{};
	uint64_t window = UINT64_MAX;
	unsigned sequence = 0, focus = 0, producers = 0, rows = 0;

	Trace() {
		stream = std::fopen("temporal-bindings.csv", "w");
		if (!stream) return;
		std::setvbuf(stream,buffer,_IOFBF,sizeof(buffer));
		std::fputs("steady_ns,requests,merge_before,seq,submit,async,indirect,groups_x,groups_y,groups_z,"
		           "local_x,local_y,local_z,shader,role,slots,slot,kind,read,write,bound,guest_base,bytes,"
		           "width,height,mip,layer,guest_fmt,vk_fmt,view_fmt,tile,depth,samples\n",stream);
	}
	~Trace() { if (stream) std::fclose(stream); }
};

inline void Record(uint64_t submit, uint64_t hash, bool async_queue, bool indirect,
                   uint32_t x, uint32_t y, uint32_t z, uint32_t lx, uint32_t ly, uint32_t lz,
                   std::span<const ShaderRecompiler::IR::ImageResource> resources,
                   std::span<const TextureBinding> images) {
	static std::atomic<uint64_t> merges{0};
	const bool merge = hash == Merge;
	const auto before = merge ? merges.fetch_add(1,std::memory_order_relaxed) :
	                            merges.load(std::memory_order_relaxed);
	const auto requests = Common::DebugCounters::Get(Common::DebugCounters::Counter::FlipsRequested);
	const auto window = requests ? requests : before;
	if (!Window(window) || resources.empty()) return;
	const bool candidate = Candidate(hash);
	const bool detailed = merge || candidate;
	const size_t slots = std::min<size_t>(resources.size(),64);
	if (!detailed && std::none_of(resources.begin(),resources.begin()+slots,
	                               [](const auto& r){ return r.written; })) return;

	static Trace trace;
	std::lock_guard guard(trace.mutex);
	if (!trace.stream || trace.rows >= 40960) return;
	if (trace.window != window) {
		trace.window = window;
		trace.producers = trace.focus = 0;
	}
	// Separate per-window limits reserve space for the targets even if many
	// unrelated dispatches submit images. Never enumerate runtime arrays.
	auto& count = detailed ? trace.focus : trace.producers;
	const unsigned limit = detailed ? 768 : 1280;
	if (count >= limit) return;
	const auto seq = ++trace.sequence;
	const auto ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count());
	for (size_t i=0; i<slots && count<limit && trace.rows<40960; ++i) {
		const auto& r = resources[i];
		const char* kind = r.heap ? "heap" : r.indirect_capacity ? "group" : "direct";
		const auto* binding = i<images.size() && !r.heap && !r.indirect_capacity &&
		                      images[i].image_id ? &images[i] : nullptr;
		if (!binding && !detailed) continue;
		const auto* info = binding ? &binding->desc.info : nullptr;
		const auto* view = binding ? &binding->desc.view_info : nullptr;
		std::fprintf(trace.stream,
			"%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%u,%" PRIu64 ",%d,%d,%u,%u,%u,%u,%u,%u,%016" PRIx64
			",%s,%zu,%zu,%s,%d,%d,%d,%016" PRIx64 ",%" PRIu64 ",%u,%u,%u,%u,%u,%u,%u,%u,%d,%u\n",
			ns,requests,before,seq,submit,int(async_queue),int(indirect),x,y,z,lx,ly,lz,hash,
			merge?"merge":candidate?"candidate":"producer",resources.size(),i,kind,
			int(r.read),int(r.written),int(binding!=nullptr),
			info ? uint64_t(info->data.address) : uint64_t{},info ? uint64_t(info->data.size) : uint64_t{},
			info ? info->extent.width : 0u,info ? info->extent.height : 0u,
			view ? view->base_level : 0u,view ? view->base_layer : 0u,
			info ? unsigned(info->guest_format) : 0u,info ? unsigned(info->pixel_format) : 0u,
			view ? unsigned(view->format) : 0u,info ? unsigned(info->tile_mode) : 0u,
			int(info && info->IsDepth()),info ? info->samples : 0u);
		++count;
		++trace.rows;
	}
	if (merge || trace.rows == 40960) std::fflush(trace.stream);
}
} // namespace Libs::Graphics::FusionTemporal
