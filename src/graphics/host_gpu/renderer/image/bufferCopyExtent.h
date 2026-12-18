#pragma once

#include <algorithm>
#include <cstdint>

namespace Libs::Graphics::ImageOps {

// Both legs use tight buffer packing. A compressed edge may be shorter than
// a block only at the edge of that image. Match the number of blocks and
// clip each leg to its own edge, including the final chunk of rows.
struct BufferCopyAxis {
	uint32_t source;
	uint32_t destination;
	uint32_t blocks;
};

[[nodiscard]] constexpr BufferCopyAxis CopyAxis(uint32_t source, uint32_t destination,
                                                uint32_t mip, uint32_t block) {
	const auto src = std::max(source >> mip, 1u);
	const auto dst = std::max(destination >> mip, 1u);
	const auto count = 1u + (std::min(src, dst) - 1u) / block;
	const auto padded = static_cast<uint64_t>(count) * block;
	return {static_cast<uint32_t>(std::min<uint64_t>(src, padded)),
	        static_cast<uint32_t>(std::min<uint64_t>(dst, padded)), count};
}

} // namespace Libs::Graphics::ImageOps
