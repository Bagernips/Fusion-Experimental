#include "graphics/host_gpu/renderer/cache/ownerFacts.h"

#include <array>
#include <cassert>
#include <cstdio>

using namespace Libs::Graphics::OwnerFacts;

namespace {
struct OwnerId {
    unsigned index = ~0u; // slot zero is valid
    explicit operator bool() const { return index != ~0u; }
    bool operator==(const OwnerId&) const = default;
};

void Compare(unsigned bits, unsigned length) {
    std::array<OwnerId, 8> valid{};
    unsigned n = 0;
    bool any_target = false, any_compatible = false;
    Storage storage;
    Selection<OwnerId> owners;
    for (unsigned i = 0; i < length; ++i) {
        const unsigned flags = (bits >> (2 * i)) & 3;
        const bool target = (flags & 1) != 0;
        const bool compatible = (flags & 2) != 0;
        any_target |= target;
        any_compatible |= compatible;
        if (storage.result != Admission::Target) {
            const bool stop = storage.Observe(target, [&]{ return compatible; });
            assert(stop == any_target);
        }
        // Independently exercise the single-candidate and exact-size rule.
        if (flags & 1) {
            valid[n++] = OwnerId{i};
            owners.Observe(OwnerId{i}, compatible);
        }
    }
    const auto ref = any_target ? Admission::Target :
                     any_compatible ? Admission::Present : Admission::Missing;
    assert(storage.result == ref);
    OwnerId expected{};
    if (n == 1) {
        expected = valid[0];
    } else {
        for (unsigned i = 0; i < n; ++i) {
            if ((bits >> (2 * valid[i].index)) & 2) {
                expected = valid[i];
                break;
            }
        }
    }
    assert(owners.Result() == expected);
}
} // namespace

int main() {
    unsigned cases = 0;
    for (unsigned len = 0; len <= 8; ++len) {
        for (unsigned bits = 0; bits < (1u << (2 * len)); ++bits) {
            Compare(bits, len);
            ++cases;
        }
    }
    constexpr auto top = uint64_t{1} << 44;
    constexpr auto page = uint64_t{1} << 20;
    unsigned ranges = 0;
    for (auto address : std::array<uint64_t, 5>{0, page-1, page, page+1, top-1}) {
        for (auto size : std::array<uint64_t, 5>{0, 1, page, page+2, top-address}) {
            if (size > top-address) continue;
            for (auto base : std::array<uint64_t, 5>{0, page-1, page, page+1, top-1}) {
                for (auto bytes : std::array<uint64_t, 3>{1, page, top-base}) {
                    if (bytes > top-base) continue;
                    const auto visits = [&](uint64_t span) {
                        return span > 0 && base < address + span &&
                               address < base + bytes && base == address;
                    };
                    assert(visits(size) == visits(ExactBaseWindow(size)));
                    ++ranges;
                }
            }
        }
    }
    std::printf("Owner facts matched %u ordered owner sets and %u equal-base cases.\n", cases, ranges);
}
