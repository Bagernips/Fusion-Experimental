#include "graphics/host_gpu/renderer/queryDependencies.h"

#include <array>
#include <cassert>
#include <cstdio>

using namespace Libs::Graphics::QueryDependencies;

constexpr Window ready{true, 0, 44, 44, 44, 900, 920, 920, 900};
static_assert(SubmitPrefix(ready));
static_assert(!SubmitPrefix({true, 0, 44, 44, 44, 900, 919, 919, 900}));
static_assert(!SubmitPrefix({true, 0, 44, 44, 44, 900, 899, 899, 900}));
static_assert(!SubmitPrefix({true, 0, 44, 44, 44, 900, 920, 921, 900}));
static_assert(!SubmitPrefix({true, 0, 44, 44, 43, 900, 920, 920, 900}));
static_assert(!SubmitPrefix({true, 0, 44, 45, 45, 900, 920, 920, 900}));
static_assert(!SubmitPrefix({true, 1, 44, 44, 44, 900, 920, 920, 900}));
static_assert(!SubmitPrefix({false, 0, 44, 44, 44, 900, 920, 920, 900}));

// Simulate guest event groups and natural submit boundaries. The producer may
// be earlier than the last dump. A split must include the suffix in the fence.
int main() {
    int owner = 0, other = 0;
    Producer witness{&owner, 101, 44};
    assert(witness.TickFor(&owner, 101) == 44);
    assert(witness.TickFor(&other, 101) == 0);
    assert(witness.TickFor(&owner, 102) == 0);
    unsigned cases = 0, split_cases = 0;
    for (const uint64_t read : std::array<uint64_t, 3>{0, 16380, 0x100000000ull}) {
        for (unsigned n = 0; n < 64; ++n) {
            for (unsigned natural = 0; natural < 17; ++natural) {
                uint64_t tick = 10, begun = read, covered = read;
                uint64_t first_tick = 0, producer = 0, last_dump = 0, prefix = 0;
                unsigned splits = 0;
                for (unsigned group = 0; group < 16; ++group) {
                    if (group == natural) ++tick;
                    if (group == 0) first_tick = tick;
                    if (SubmitPrefix({true, 0, first_tick, tick, producer, read,
                                      covered, begun, read})) {
                        assert(group != 0 && natural != group && begun - read >= 20);
                        prefix = tick++;
                        ++splits;
                    }
                    last_dump = tick;
                    // Include empty trailing groups and pool wraparounds.
                    const auto queries = group > 10 ? 0 : n * (1 + group % 2);
                    begun += queries;
                    if (queries) producer = tick;
                    covered = begun;
                    last_dump = tick;
                }
                assert(splits <= 1);
                assert(last_dump >= producer);
                assert(!splits || last_dump > prefix);
                assert(covered == begun);
                ++cases;
                split_cases += splits;
            }
        }
    }
    assert(split_cases > 0 && split_cases < cases);
    std::printf("%u query batches, %u prefix submissions, every suffix fence retained.\n",
                cases, split_cases);
}
