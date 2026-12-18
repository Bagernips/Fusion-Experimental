#pragma once

#include <cstdint>
#include <cstdlib>

namespace Libs::Graphics::OwnerFacts {

// Consume under TextureCache::m_lock. Facts describe this lookup only. A new
// command must re-query the owner index, even if it reuses the same guest bytes.
enum class Admission : uint8_t { Missing, Present, Target };

struct Storage {
    Admission result = Admission::Missing;

    // A target or stencil attachment anywhere in the range vetoes even a
    // previously found compatible backing. Stop only once a target is known.
    template<class Compatible>
    bool Observe(bool target, Compatible compatible) {
        if (target) {
            result = Admission::Target;
            return true;
        }
        if (result == Admission::Missing && compatible()) result = Admission::Present;
        return false;
    }
};

// Among usable exact-base registrations, a single match wins irrespective of
// size. When there are several, retain the first size match in registration order.
template<class Id>
struct Selection {
    Id first{};
    Id exact{};
    unsigned count = 0;
    void Observe(Id id, bool same_size) {
        if (++count == 1) first = id;
        if (same_size && !exact) exact = id;
    }
    [[nodiscard]] Id Result() const { return count == 1 ? first : exact; }
};

// A query whose predicate requires equality of base addresses sees every
// possible match in its first byte. Never use this for general overlap queries.
constexpr uint64_t ExactBaseWindow(uint64_t size) { return size ? 1u : 0u; }

inline bool Enabled() {
    static const bool enabled = [] {
        const auto* f = std::getenv("FUSION_OWNER_FACTS");
        return f && f[0] == '1' && f[1] == 0;
    }();
    return enabled;
}
} // namespace Libs::Graphics::OwnerFacts
