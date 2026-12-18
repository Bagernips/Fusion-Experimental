#include "graphics/host_gpu/renderer/cache/bufferLifetimeAudit.h"

#include <cassert>
#include <cstdio>

namespace audit = Libs::Graphics::BufferLifetime;

static_assert(audit::ProjectDirty(125, 32, true) == 93);
static_assert(audit::ProjectDirty(125, 32, false) == 125);
static_assert(audit::ProjectDirty(1, 64, true) == 0);
static_assert(audit::ProjectDirty(100, 0, true) == 100);

int main() {
    // Startup includes a small dense owner and a larger sparse reservation.
    // Backing populated after registration must not count as retained initial data.
    audit::Ledger l;
    l.Register(1, 130, 100);
    l.Register(2, 266, 512);
    l.Register(3, 267, 300);
    audit::Snapshot s;
    s.Observe(l, 1, false, 100, true, 266);
    s.Observe(l, 2, true, 2048, false, 266);
    s.Observe(l, 3, false, 300, true, 266);
    assert(s.kept_dense == 100 && s.kept_sparse == 512 && s.kept_cold == 100);
    assert(s.dense == 400 && s.sparse == 2048 && s.sparse_growth == 1536);
    assert(s.dense_cold == 400 && !s.sparse_cold && !s.missing);

    // A retired and reused slot starts a new lifetime, and original + new
    // allocations can coexist while queue callbacks are outstanding.
    l.Joined(4096, 2048);
    l.Unregister(2, 2048);
    l.Queued(2048);
    l.Unregister(1, 100);
    l.Queued(100);
    l.Released(2048);
    l.Register(2, 400, 8192);
    audit::Snapshot s2;
    s2.Observe(l, 2, true, 8192, true, 266);
    assert(!s2.kept_sparse && !s2.kept_cold && !s2.missing);
    assert(l.pending == 100 && l.high_water == 2148 && l.live.size() == 2);
    l.Released(100);
    assert(l.joins == 1 && l.join_virtual_bytes == 4096 && l.join_backing_bytes == 2048);
    assert(l.registered == 4 && l.retired == 2 && l.retired_bytes == 2148);
    assert(!l.inconsistencies && !l.pending);
    l.Unregister(1, 100);
    l.Released(64);
    assert(l.inconsistencies == 2 && l.pending == 0);

    audit::Heap h;
    h.Add(4096, 4000, 3, 8000, 9000);
    h.Add(100, 80, 2, 1000, 2000);
    assert(h.count == 5 && h.Slack() == 116 && h.usage == 9000 && h.budget == 11000);
    h.Add(0, 2048, 0, 0, 0);
    assert(h.Slack() == 0);

    // Simulate a GC pass while preserving the measured heap snapshot.
    constexpr uint64_t usage = 1012, threshold = 1000;
    for (bool project: {false, true}) {
        uint64_t estimate = usage;
        size_t scheduled = 0;
        for (uint64_t bytes: {4u, 12u, 4u, 64u}) {
            if (estimate < threshold) continue;
            estimate = audit::ProjectDirty(estimate, bytes, project);
            ++scheduled;
        }
        assert(scheduled == (project ? 2u : 4u));
        assert(usage == 1012);
    }
    std::puts("PASS BufferLifetimeAudit: startup, sparse growth, slot reuse, deferred releases, heap slack and reclaim projection");
}
