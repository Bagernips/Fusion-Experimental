#pragma once

#include <cstdint>
#include <cstdlib>

namespace Libs::Graphics::QueryDependencies {
inline bool Enabled() {
    static const bool enabled = [] {
        const auto* f = std::getenv("FUSION_QUERY_DEPS");
        return f && f[0] == '1' && f[1] == 0;
    }();
    return enabled;
}

// All query commands for one draw are in one rendering instance. This witness
// is only a scheduling hint. Losing the GPU thread or its last observation
// means no split. A witness must never shorten a publication wait.
struct Producer {
    const void* owner{};
    uint64_t count{};
    uint64_t tick{};

    constexpr uint64_t TickFor(const void* batch, uint64_t required) const {
        return owner == batch && count == required ? tick : 0;
    }
};

struct Window {
    bool opening;
    uint32_t open;
    uint64_t first_tick;
    uint64_t current_tick;
    uint64_t producer_tick;
    uint64_t first_count;
    uint64_t covered;
    uint64_t begun;
    uint64_t read;
};

// Put a closed prefix on the queue before processing the next group, once
// per unpublished batch. A normal submit already in the batch has priority.
// The new begin dump is stamped *after* submission, so publication waits for
// the suffix too, including any intervening transfers, labels or preflush.
constexpr bool SubmitPrefix(Window w) {
    return w.opening && w.open == 0 && w.first_tick != 0 &&
           w.first_tick == w.current_tick && w.producer_tick == w.current_tick &&
           w.covered == w.begun && w.first_count >= w.read &&
           w.covered >= w.first_count && w.covered - w.first_count >= 20;
}

} // namespace Libs::Graphics::QueryDependencies
