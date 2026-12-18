#pragma once

#include "common/bitArray.h"
#include <cstddef>
#include <cstdint>

// RegionManager holds its lock across the upload and this final ownership transition.
namespace Libs::Graphics::UploadFast {

enum class Mark { Fallback, Retained, Changed };

struct Counters {
	uint64_t calls{}, cached{}, coarse{}, exact{}, read_walks{}, write_walks{};
	uint64_t retained{}, changed{}, fallback{}, copied{}, filled{};
};

// For P = [start, end), marking all P as GPU-dirty makes the new readable mask
// ~(gpu | kept) equal old_readable & ~P. Only old_readable & P changes. This
// includes previously kept pages becoming GPU-owned without losing protection.
// As in ChangeState<Gpu,true>, CPU pages must have been uploaded first.
template <size_t N, class Notify>
[[nodiscard]] Mark MarkUploaded(const Common::BitArray<N>& cpu, Common::BitArray<N>& gpu,
                                Common::BitArray<N>& kept, Common::BitArray<N>& zero,
                                Common::BitArray<N>& readable, size_t start, size_t end,
                                Notify&& notify) {
	if (start >= end || end > N || cpu.Any(start, end)) return Mark::Fallback;
	gpu.SetRange(start, end);
	zero.UnsetRange(start, end);
	kept.UnsetRange(start, end);
	if (!readable.Any(start, end)) return Mark::Retained;
	Common::BitArray<N> changed(readable, start, end);
	readable.UnsetRange(start, end);
	notify(changed);
	return Mark::Changed;
}

} // namespace Libs::Graphics::UploadFast