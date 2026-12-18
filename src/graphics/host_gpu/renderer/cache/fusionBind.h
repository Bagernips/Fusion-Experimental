#pragma once
#include <cstdint>
#include <atomic>

namespace Libs::Graphics::FusionBind {
// The epoch is the publication point for readers caching clean ranges. A reader
// acquiring a new epoch must never find a clean flag from before that write.
template<class Publish>
inline void PublishDirty(std::atomic<bool>& clean, Publish publish) {
    clean.store(false, std::memory_order_release);
    publish();
}

enum class Path { Walk, Cached, Coarse, Exact };

// Read the epoch before the page proof. If a writer races the proof, the new
// epoch invalidates the saved interval. The caller still resolves texel aliases.
template<class BufferLike, class Epoch, class Coarse, class Exact>
inline Path Probe(BufferLike& b, uint64_t address, uint64_t bytes, bool write, uint64_t& stamp,
                  Epoch epoch, Coarse coarse, Exact exact) {
    if (!write && address >= b.clean_begin && address < b.clean_end && bytes <= b.clean_end - address &&
        epoch(b.clean_begin, b.clean_end - b.clean_begin) == b.clean_count)
        return Path::Cached;
    if (write) return Path::Walk; // writes invalidate the entire cached proof
    stamp = epoch(address, bytes);
    auto path = coarse(address, bytes) ? Path::Coarse : exact(address, bytes) ? Path::Exact : Path::Walk;
    if (path != Path::Walk) {
        b.clean_begin = address;
        b.clean_end = address + bytes;
        b.clean_count = stamp;
    }
    return path;
}

// The tracker publishes a clean region only after clearing its final CPU bit.
// Writers must still acquire every lock until upload and ownership transfer.
template<class Manager>
inline bool SkipRegion(bool enabled, bool written, const Manager& manager) {
    return enabled && !written && manager.CpuClean();
}
}
