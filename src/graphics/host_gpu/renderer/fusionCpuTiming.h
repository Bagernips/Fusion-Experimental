#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace Libs::Graphics::FusionCpu {

// Host elapsed time, including waits. Each thread charges each ns to at most
// one stage, including descriptor helpers entered by both command paths.
enum class Stage : unsigned {
    Entry, Lock, Setup, Program, Targets, Prepare, FindBuffers, Bda, Heap, Images,
    Buffers, Arguments, Pipeline, CommitScan, Transitions, WriteSets, BindSets,
    Record, Finish, Count
};
enum class Kind : unsigned { Draw, Dispatch };
inline constexpr const char* labels[] = {
    "entry","lock","setup","program","targets","prepare","find_buffers","bda","heap","images",
    "buffers","arguments","pipeline","commit_scan","transitions","write_sets","bind_sets",
    "record","finish"
};
static_assert(sizeof(labels)/sizeof(*labels) == static_cast<unsigned>(Stage::Count));
struct Counters {
    uint64_t calls{}, emitted{};
    std::array<uint64_t,static_cast<unsigned>(Stage::Count)> ns{};
};
struct ThreadStats {
    Counters path[2]{};
    uint64_t last_report{};
    unsigned id{};
};
inline thread_local ThreadStats stats;
inline bool Enabled() {
    static const bool enabled = [] {
        const auto* v = std::getenv("FUSION_CPU_TIMING");
        return v && v[0]=='1' && v[1]==0;
    }();
    return enabled;
}
inline uint64_t Now() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

inline void Report(uint64_t now) {
    static std::mutex lock;
    std::lock_guard guard(lock);
    static std::FILE* file = [] {
        auto* out = std::fopen("fusion-cpu.csv","w");
        if (out) {
            std::fputs("steady_ns,thread",out);
            for (auto* prefix : {"draw","dispatch"}) {
                std::fprintf(out,",%s_calls,%s_emitted",prefix,prefix);
                for (auto* name : labels) std::fprintf(out,",%s_%s_ns",prefix,name);
            }
            std::fputc('\n',out);
        }
        return out;
    }();
    if (!file) return;
    static unsigned next_id = 0;
    if (!stats.id) stats.id = ++next_id;
    std::fprintf(file,"%llu,%u",static_cast<unsigned long long>(now),stats.id);
    const auto cell = [](uint64_t v){ std::fprintf(file,",%llu",static_cast<unsigned long long>(v)); };
    for (const auto& counters : stats.path) {
        cell(counters.calls);
        cell(counters.emitted);
        for (auto v : counters.ns) cell(v);
    }
    std::fputc('\n',file);
    static unsigned rows = 0;
    if (++rows % 32 == 0) std::fflush(file);
}
class Operation;
inline thread_local Operation* active = nullptr;
class Operation {
    Counters* counts = nullptr;
    Operation* parent;
    uint64_t last;
    Stage current = Stage::Entry;
    void Charge(uint64_t end) {
        counts->ns[static_cast<unsigned>(current)] += end-last;
        last = end;
    }
public:
    explicit Operation(Kind k) {
        if (!Enabled()) return;
        counts = &stats.path[static_cast<unsigned>(k)];
        parent = active;
        active = this;
        last = Now();
        if (parent) parent->Charge(last);
    }
    ~Operation() {
        if (!counts) return;
        const auto now = Now();
        Charge(now);
        ++counts->calls;
        active = parent;
        if (parent) parent->last = now;
        else if (now - stats.last_report >= 8000000) {
            stats.last_report = now;
            Report(now);
        }
    }
    Operation(const Operation&) = delete;
    Operation& operator=(const Operation&) = delete;
    Stage Set(Stage s) {
        const Stage prev = current;
        if (s != prev) {
            Charge(Now());
            current = s;
        }
        return prev;
    }
    void Emitted() { ++counts->emitted; }
};
inline void Mark(Stage stage) { if (active) active->Set(stage); }
inline void Emitted() { if (active) active->Emitted(); }
class Scope {
    Operation* op = active;
    Stage saved;
public:
    explicit Scope(Stage s) : saved(op ? op->Set(s) : Stage::Entry) {}
    ~Scope() { if (op) op->Set(saved); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
} // namespace Libs::Graphics::FusionCpu
