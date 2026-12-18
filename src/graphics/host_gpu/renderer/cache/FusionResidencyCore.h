#pragma once
#include <cstdint>
namespace Libs::Graphics::FusionResidency {
constexpr uint64_t Subtract(uint64_t usage, uint64_t retired) noexcept {
    return retired >= usage ? 0 : usage - retired;
}
constexpr uint64_t PhysicalBytes(bool sparse, uint64_t virtual_bytes, uint64_t backed_bytes,
                                 bool zero_page, uint64_t page_bytes) noexcept {
    if (!sparse) return virtual_bytes;
    return backed_bytes + (zero_page ? page_bytes : 0);
}
}
