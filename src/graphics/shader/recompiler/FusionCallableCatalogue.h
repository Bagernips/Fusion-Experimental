// Fusion Next: bounded port of the Wolverine dynamic callable target catalogue.
// Derived from the project's prior TryRefreshWolverineDynamicSource research.
// This component does NOT execute a shader, nor authorize a cached GPU pipeline.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>
#include <utility>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

namespace Libs::Graphics::FusionCallable {
inline constexpr uint64_t ShaderHash = 0x1a04c58a9fbc2052ULL;
inline constexpr uint32_t CallPc = 0x2470u;
inline constexpr uint32_t DescriptorOffset = 144u;
inline constexpr uint32_t MaxRecords = 1u << 20;
inline constexpr uint32_t MaxTargets = 32u;
inline constexpr uint32_t MissingSlot = UINT32_MAX;

struct Catalogue {
    uint64_t descriptor_address = 0;
    uint64_t table_address = 0;
    std::array<uint32_t, 4> descriptor{};
    std::vector<uint32_t> records;
    std::vector<uint64_t> targets;
    [[nodiscard]] uint32_t FindSlot(uint64_t target) const {
        const auto it = std::lower_bound(targets.begin(), targets.end(), target);
        return it == targets.end() || *it != target ? MissingSlot :
            static_cast<uint32_t>(it - targets.begin());
    }
};
struct Result {
    Catalogue catalogue;
    std::string_view reason;
    [[nodiscard]] bool Ok() const { return reason.empty(); }
};
inline uint64_t Pair(uint32_t lo, uint32_t hi) { return uint64_t{lo} | (uint64_t{hi} << 32u); }
inline bool Fits(uint64_t addr, uint64_t bytes) {
    return addr != 0 && bytes != 0 && bytes <= UINT64_MAX - addr;
}
// Read is a bool(uint64_t, span<uint32_t>) callback. Caller owns synchronization.
// A second read catches ordinary table changes, but does NOT prove GPU visibility
// or an atomic snapshot. Never dispatch solely on the basis of this result.
template <class Read>
Result BuildCatalogue(std::span<const uint32_t> user, Read&& read) {
    const auto fail = [](std::string_view reason) { return Result{{}, reason}; };
    if (user.size() <= 13) return fail("missing user data s12:s13");
    const uint64_t root = Pair(user[12], user[13]);
    if (!Fits(root, DescriptorOffset + 16u)) return fail("invalid descriptor root");
    Catalogue c;
    c.descriptor_address = root + DescriptorOffset;
    if (!read(c.descriptor_address, std::span<uint32_t>(c.descriptor))) return fail("descriptor unreadable");
    const auto& d = c.descriptor;
    // Same descriptor layout as Senaxx ShaderBufferResource and original port:
    // type=buffer, 16-byte stride, no swizzle, no add_tid.
    if ((d[3] >> 30u) != 0 || ((d[1] >> 16u) & 0x3fffu) != 16u ||
        (d[1] & 0x80000000u) != 0 || (d[3] & (1u << 23u)) != 0 ||
        d[2] == 0 || d[2] > MaxRecords) return fail("unsupported callable buffer descriptor");
    c.table_address = Pair(d[0], d[1]) & 0xffffffffffffULL;
    if (!Fits(c.table_address, uint64_t{d[2]} * 16u) || (c.table_address & 3u))
        return fail("invalid table address");
    c.records.resize(static_cast<size_t>(d[2]) * 4u);
    // Bounded page-sized reads; do not use the prototype's millions of scalar fallbacks.
    constexpr size_t Chunk = 4096;
    auto read_chunks = [&](bool compare) {
        std::array<uint32_t, Chunk> check{};
        for (size_t at = 0; at < c.records.size();) {
            const size_t count = std::min(Chunk, c.records.size() - at);
            auto words = std::span<uint32_t>(c.records).subspan(at, count);
            auto dst = compare ? std::span<uint32_t>(check).first(count) : words;
            if (!read(c.table_address + uint64_t{at} * 4u, dst)) return false;
            if (compare && !std::equal(dst.begin(), dst.end(), words.begin())) return false;
            at += count;
        }
        return true;
    };
    if (!read_chunks(false)) return fail("table unreadable");
    for (size_t i = 0; i < c.records.size(); i += 4) {
        const auto address = Pair(c.records[i], c.records[i+1]);
        if (!address) continue;
        if ((address & 3u) || !Fits(address, 4u)) return fail("invalid function pointer");
        auto it = std::lower_bound(c.targets.begin(), c.targets.end(), address);
        if (it == c.targets.end() || *it != address) {
            if (c.targets.size() == MaxTargets) return fail("too many distinct callable targets");
            c.targets.insert(it, address);
        }
    }
    if (c.targets.empty()) return fail("no live callable targets");
    if (!read_chunks(true)) return fail("table changed or became unreadable");
    std::array<uint32_t, 4> check{};
    if (!read(c.descriptor_address, std::span<uint32_t>(check)) || check != c.descriptor)
        return fail("descriptor changed or became unreadable");
    return {std::move(c), {}};
}
} // namespace Libs::Graphics::FusionCallable
