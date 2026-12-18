#pragma once
#include <atomic>
#include <cstdint>
namespace RelayClock {
using U=unsigned long long;
struct Note {
    std::atomic<U> ready{};
    U stamp{},tid{},site{};
};
inline Note notes[65536]{};
inline std::atomic<unsigned> next{};
inline thread_local unsigned owner{};
inline std::atomic<bool> recording{};
static_assert(std::atomic<U>::is_always_lock_free);
inline void mark(unsigned site){
    if(!recording.load(std::memory_order_relaxed)) return;
    const auto i=next.fetch_add(1,std::memory_order_relaxed);
    if(i>=65536)return;
    auto& entry=notes[i];
    entry.tid=owner;
    entry.site=site;
    entry.stamp=__builtin_readcyclecounter();
    entry.ready.store(1,std::memory_order_release);
}
}

