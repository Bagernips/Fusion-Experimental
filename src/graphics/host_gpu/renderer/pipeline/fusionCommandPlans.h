#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Libs::Graphics::CommandPlans {

// The previous live prefix is the only part of the retained group storage that
// can have changed. Older tails were already parked and cleared on shrink.
constexpr size_t CleanupCount(size_t previous, size_t allocated) {
    return std::min(previous, allocated);
}

// The plan records only the layout, never a program pointer, VkDescriptorSet,
// image, buffer, layout transition, destination or pointer into command scratch.
// A template is made by the caller from a zero-initialized write and scalar fields.
template<class Write, size_t KindCount, size_t FirstImage, size_t Samplers>
struct StagePlan {
    static_assert(FirstImage < Samplers && Samplers < KindCount && KindCount <= 64);
    using Counts = std::array<uint32_t, KindCount>;
    struct Patch { uint8_t index, kind; };
    struct Images { uint8_t index; size_t offset; };
    uint64_t mask{};
    uint32_t stage{};
    Counts counts{};
    bool valid{};
    size_t slots{}, imageSlots{};
    std::array<size_t, Samplers - FirstImage> starts{};
    std::vector<Write> writes;
    std::vector<Patch> dynamic;
    std::vector<Images> images;

    template<class Build>
    bool Resolve(uint32_t type, uint64_t bits, const Counts& sizes, Build build) {
        if (valid && mask == bits && stage == type && counts == sizes) return true;
        valid = false;
        mask = bits;
        stage = type;
        counts = sizes;
        slots = imageSlots = 0;
        starts.fill(0);
        writes.clear();
        dynamic.clear();
        images.clear();
        writes.reserve(std::popcount(bits));
        for (uint64_t remaining = bits; remaining; remaining &= remaining - 1) {
            const auto kind = static_cast<uint8_t>(std::countr_zero(remaining));
            const auto index = static_cast<uint8_t>(writes.size());
            writes.push_back(build(kind, sizes[kind]));
            if (kind >= FirstImage && kind < Samplers) {
                starts[kind - FirstImage] = slots;
                if (sizes[kind]) images.push_back({index, slots});
                slots += sizes[kind];
                imageSlots = slots;
            } else {
                dynamic.push_back({index, kind});
                if (kind == Samplers) slots += sizes[kind];
            }
        }
        valid = true;
        return false;
    }

    // Copy scalar templates first. Dynamic patches always target fresh scratch.
    template<class Image, class PatchDynamic>
    void Materialize(std::vector<Write>& out, Image* live, size_t base, PatchDynamic patch) const {
        const auto first = out.size();
        out.insert(out.end(), writes.begin(), writes.end());
        for (const auto& op : images) out[first + op.index].pImageInfo = live + base + op.offset;
        for (const auto& op : dynamic) patch(op.kind, out[first + op.index]);
    }
};

// Independent banks prevent later stages in this command from replacing a
// plan already selected during the sizing pass. A collision just rebuilds it.
template<class Plan, size_t Ways = 32>
struct Cache {
    static constexpr size_t Stages = 4; // three vertex-side stages plus fragment
    static_assert(std::has_single_bit(Ways));
    std::array<std::array<Plan, Ways>, Stages> banks;
    bool active{};

    Plan& Slot(size_t ordinal, uint64_t mask, uint32_t stage) {
        const uint64_t k = (mask ^ (mask >> 31) ^ (uint64_t(stage) << 33)) * 0x9e3779b97f4a7c15ull;
        return banks[ordinal][(k ^ (k >> 32)) & (Ways - 1)];
    }
    // Keep a re-entrant sizing pass on the original implementation.
    struct Scope {
        Cache* cache;
        explicit Scope(Cache* c) : cache(c && !c->active ? c : nullptr) {
            if (cache) cache->active = true;
        }
        Scope(const Scope&) = delete;
        ~Scope() { if (cache) cache->active = false; }
    };
};
}
