#pragma once
#include <cstdint>
#include <limits>

namespace Libs::Graphics::FusionBind {
// After a failed coarse probe, dirty pages outside a partial first or
// last region are irrelevant to this read. A dirty interior always falls
// back to the original locked walker. Never extend a clean proof past
// the requested bytes. Caller samples the CPU epoch before this check.
template<uint64_t Region, class Coarse, class Modified>
inline bool CleanEdges(uint64_t address, uint64_t size, Coarse coarse, Modified modified) {
    static_assert(Region && (Region & (Region-1)) == 0);
    if (size <= Region || size > std::numeric_limits<uint64_t>::max()-address) return false;
    const uint64_t end = address + size;
    const uint64_t left = (-address) & (Region-1);
    const uint64_t right = end & (Region-1);
    const uint64_t inner = size - left - right;
    if (!(left | right)) return false;
    if (inner && !coarse(address + left, inner)) return false;
    if (left && modified(address, left)) return false;
    return !right || !modified(end - right, right);
}
}
