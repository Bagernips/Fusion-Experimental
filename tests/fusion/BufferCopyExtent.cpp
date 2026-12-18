#include "graphics/host_gpu/renderer/image/bufferCopyExtent.h"
using Libs::Graphics::ImageOps::CopyAxis;

// Known width mismatch, reverse, smaller destination height, high mips.
static_assert(CopyAxis(1280, 1216, 0, 1).source == 1216);
static_assert(CopyAxis(1280, 1216, 0, 1).destination == 1216);
static_assert(CopyAxis(1216, 1280, 0, 1).destination == 1216);
static_assert(CopyAxis(1024, 768, 2, 1).blocks == 192);
static_assert(CopyAxis(1280, 1216, 1, 1).blocks == 608);
static_assert(CopyAxis(5, 3, 2, 4).blocks == 1);
static_assert(CopyAxis(9, 5, 0, 4).source == 8);
static_assert(CopyAxis(9, 5, 0, 4).destination == 5);
static_assert(CopyAxis(5, 9, 0, 4).destination == 8);

constexpr bool CheckEdges(unsigned block) {
	for (unsigned src = 1; src <= 24; ++src) {
		for (unsigned dst = 1; dst <= 24; ++dst) {
			const auto axis = CopyAxis(src, dst, 0, block);
			if (!axis.blocks || axis.blocks != (std::min(src,dst) + block - 1) / block) return false;
			for (unsigned batch = 1; batch <= 3; ++batch) {
				for (unsigned first = 0; first < axis.blocks; first += batch) {
					const auto y = first * block;
					const auto n = std::min(batch, axis.blocks - first);
					const auto valid = [=](unsigned extent, unsigned edge) {
						if (extent <= y || extent > edge) return false;
						const auto rows = std::min(n * block, extent - y);
						return (rows + block - 1) / block == n && (rows % block == 0 || y + rows == edge);
					};
					if (!valid(axis.source, src) || !valid(axis.destination, dst)) return false;
				}
			}
		}
	}
	return true;
}
static_assert(CheckEdges(1));
static_assert(CheckEdges(4));
