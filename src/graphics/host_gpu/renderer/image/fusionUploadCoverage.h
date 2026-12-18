#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace Libs::Graphics::FusionUpload {

// gpu_tiler_common.inc writes every component at every active (x,y,z). Require
// a contiguous partition of the *entire* scratch allocation including alignment.
// Pitch padding, slice gaps, inter-mip gaps, overlaps or a rounded-up tail keep
// the old clear. Inputs already passed the tiler's checked address arithmetic.
template<class Info>
bool CompleteDetile(const Info& info, uint32_t levels, uint32_t texels, uint64_t capacity) {
	const auto bytes = info.tiling.block.bytes_per_element;
	const auto tw = info.tiling.texel_width;
	const auto th = info.tiling.texel_height;
	if (!bytes || !tw || !th || !texels || !capacity || (capacity & 3u) ||
	    capacity > UINT32_MAX || uint64_t{texels} * bytes != capacity) return false;
	if (!levels) levels = info.resources.levels;
	if (!levels || levels > info.resources.levels || levels > info.mip_layout.size()) return false;
	uint64_t cursor = 0;
	for (uint32_t i = 0; i < levels; ++i) {
		const auto& mip = info.mip_layout[i];
		const auto extent = info.MipExtent(i);
		const uint64_t width = (uint64_t{extent.width} + tw - 1) / tw;
		const uint64_t rows = (uint64_t{extent.height} + th - 1) / th;
		if (!width || !rows || !extent.depth || mip.linear_offset != cursor ||
		    mip.linear_pitch != width || width * rows > texels ||
		    mip.linear_size != width * rows * bytes ||
		    (extent.depth > 1 && info.linear_slice_stride && info.linear_slice_stride != mip.linear_size) ||
		    mip.linear_size > (capacity - cursor) / extent.depth) return false;
		cursor += mip.linear_size * extent.depth;
	}
	return cursor == capacity;
}

// Held BC chains are packed coarse-to-fine in guest memory. Restrict the read to
// a suffix only if every requested level is a separate run of whole tile blocks.
// A shared tail, a partial page or an unexpected layout uses the full source.
template<class Info>
uint64_t SkippablePrefix(const Info& live, uint32_t count) {
	const auto block = live.tiling.block.block_size;
	const auto& data = live.data;
	if (!count || count >= live.resources.levels || count > live.first_tail_level ||
	    count > live.mip_layout.size() || live.resources.layers != 1 ||
	    !block || data.size > UINT32_MAX || !data.size || (data.address & 16383u) ||
	    data.address > UINT64_MAX - data.size) return 0;
	auto cursor = data.size;
	for (uint32_t i = 0; i < count; ++i) {
		const auto& mip = live.mip_layout[i];
		if (!mip.size || mip.size > cursor || mip.offset != cursor - mip.size ||
		    mip.offset % block || mip.size % block || mip.tail_x || mip.tail_y || mip.surface_z) return 0;
		cursor = mip.offset;
	}
	return (cursor & 16383u) ? 0 : cursor;
}

inline int Mode(const char* flag) {
	const auto* value = std::getenv(flag);
	return value && (*value == '1' || *value == '2') && !value[1] ? *value - '0' : 0;
}

// One counter set per path. Mode 2 measures opportunities without changing work.
struct Stats {
	const char* name;
	int mode;
	std::atomic<uint64_t> calls{}, total{}, eligible{}, saved{};

	void Report() const {
		using U = unsigned long long;
		std::fprintf(stderr,
		    "[fusion-coverage] path=%s mode=%d calls=%llu input_bytes=%llu eligible=%llu eligible_bytes=%llu\n",
		    name, mode, U(calls.load()), U(total.load()), U(eligible.load()), U(saved.load()));
	}
	void Record(uint64_t bytes, uint64_t avoided) {
		total.fetch_add(bytes, std::memory_order_relaxed);
		if (avoided) {
			eligible.fetch_add(1, std::memory_order_relaxed);
			saved.fetch_add(avoided, std::memory_order_relaxed);
		}
		const auto n = calls.fetch_add(1, std::memory_order_relaxed) + 1;
		if (!(n & (n - 1)) || !(n % 4096)) Report();
	}
	~Stats() { Report(); }
};

} // namespace Libs::Graphics::FusionUpload
