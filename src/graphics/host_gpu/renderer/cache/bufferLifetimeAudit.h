#pragma once
#include "graphics/host_gpu/renderer/cache/FusionResidencyCore.h"

#include <algorithm>
#include <cstdint>
#include <unordered_map>

namespace Libs::Graphics::BufferLifetime {

// The projection is a per-pass estimate. Only charged dirty buffers that have
// been queued successfully count, and it never changes a driver measurement.
// 0 is an exhausted estimate even if the actual budget is unknown.
constexpr uint64_t ProjectDirty(uint64_t estimate, uint64_t bytes, bool enabled) noexcept {
    return enabled ? FusionResidency::Subtract(estimate, bytes) : estimate;
}

struct Heap {
    uint64_t blocks{}, allocations{}, count{}, usage{}, budget{};
    void Add(uint64_t b, uint64_t a, uint64_t n, uint64_t u, uint64_t limit) noexcept {
        blocks += b;
        allocations += a;
        count += n;
        usage += u;
        budget += limit;
    }
    [[nodiscard]] uint64_t Slack() const noexcept {
        return FusionResidency::Subtract(blocks, allocations);
    }
};

// Exact slot lifetimes, not guest addresses. Multiple backing buffers can
// share a guest range during an overlap replacement. Register and Unregister
// are command-processor operations. Deferred callbacks only update counters.
struct Ledger {
    struct Birth { uint64_t flip; uint64_t bytes; };
    std::unordered_map<uint32_t, Birth> live;
    uint64_t registered{}, registered_bytes{}, retired{}, retired_bytes{};
    uint64_t joins{}, join_virtual_bytes{}, join_backing_bytes{};
    uint64_t pending{}, high_water{}, inconsistencies{};

    void Register(uint32_t id, uint64_t flip, uint64_t bytes) {
        if (!live.emplace(id, Birth{flip, bytes}).second) ++inconsistencies;
        ++registered;
        registered_bytes += bytes;
    }
    void Unregister(uint32_t id, uint64_t bytes) {
        if (!live.erase(id)) ++inconsistencies;
        ++retired;
        retired_bytes += bytes;
    }
    void Joined(uint64_t span, uint64_t bytes) noexcept {
        ++joins;
        join_virtual_bytes += span;
        join_backing_bytes += bytes;
    }
    void Queued(uint64_t bytes) noexcept {
        pending += bytes;
        high_water = std::max(high_water, pending);
    }
    void Released(uint64_t bytes) noexcept {
        if (pending < bytes) ++inconsistencies;
        pending = FusionResidency::Subtract(pending, bytes);
    }
};

struct Snapshot {
    uint64_t dense{}, sparse{}, dense_cold{}, sparse_cold{};
    uint64_t kept_dense{}, kept_sparse{}, sparse_growth{}, kept_cold{}, missing{};
    void Observe(const Ledger& ledger, uint32_t id, bool is_sparse, uint64_t bytes,
                 bool cold, uint64_t cutoff) noexcept {
        (is_sparse ? sparse : dense) += bytes;
        if (cold) (is_sparse ? sparse_cold : dense_cold) += bytes;
        auto it = ledger.live.find(id);
        if (it == ledger.live.end()) {
            ++missing;
            return;
        }
        // Count only the backing present at registration. A sparse buffer
        // created before the cutoff may have grown by gigabytes since.
        const auto initial = std::min(bytes, it->second.bytes);
        if (is_sparse) sparse_growth += bytes - initial;
        if (it->second.flip > cutoff) return;
        (is_sparse ? kept_sparse : kept_dense) += initial;
        if (cold) kept_cold += initial;
    }
};

} // namespace Libs::Graphics::BufferLifetime
