#pragma once
#include "graphics/waitCost.h"

namespace Libs::Graphics::FusionStall {
inline bool Enabled() {
    static const bool enabled = [] {
        const char* s = std::getenv("FUSION_TEMPORAL_TRACE");
        return s && s[0] == '1' && s[1] == '\0';
    }();
    return enabled;
}

inline std::atomic<const void*> graphics{nullptr};
inline thread_local bool priority = false;
struct PriorityScope {
    const bool was = priority;
    PriorityScope() { priority = true; }
    ~PriorityScope() { priority = was; }
};

// Keep Windows headers out of the other renderer translation units.
void WriteWaitStack(uint64_t begin, uint64_t end, const char* kind, uint64_t tick);

// Construct before locking, emit after unlocking. Never issue an extra device query.
struct Sample {
    const char* kind;
    uint64_t tick;
    uint64_t known;
    uint64_t current;
    uint64_t begin = Enabled() ? WaitCost::Now() : 0;
    ~Sample() {
        if (!begin) return;
        const auto end = WaitCost::Now();
        if (end - begin < 10000000) return;
        static std::mutex mutex;
        std::lock_guard lock(mutex);
        static FILE* f = [] {
            auto* out = std::fopen("stall-ticks.csv", "w");
            if (out) std::fputs("start_ns,end_ns,kind,tick,known_before,current_before,priority,reason\n", out);
            return out;
        }();
        if (end - begin >= 40000000) WriteWaitStack(begin,end,kind,tick);
        if (f) std::fprintf(f, "%llu,%llu,%s,%llu,%llu,%llu,%d,%d\n",
            (unsigned long long)begin, (unsigned long long)end, kind, (unsigned long long)tick,
            (unsigned long long)known, (unsigned long long)current, int(priority), int(WaitCost::reason));
    }
};
}
