#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace Libs::Graphics::PipelineHandover {
inline bool Enabled() {
    static const bool on=[] {
        const auto* flag = std::getenv("FUSION_PIPELINE_HANDOVER");
        return flag && flag[0]=='1' && flag[1]=='\0';
    }();
    return on;
}

// Owner supplies synchronization. On a miss nothing changes. Take and
// eviction transfer unique ownership, so no Vulkan object gets two owners.
template<class Entry, size_t Count, size_t Bytes>
class Bounded {
    struct Item { size_t bytes; std::unique_ptr<Entry> value; };
    std::deque<Item> entries;
    size_t used{};
public:
    size_t Size() const { return entries.size(); }
    size_t Retained() const { return used; }
    static constexpr bool Fits(size_t bytes) { return bytes <= Bytes && Count > 0; }

    // Caller destroys any displaced entries AFTER releasing its lock.
    bool Put(std::unique_ptr<Entry>& entry, size_t bytes, std::vector<std::unique_ptr<Entry>>& removed) {
        if (!entry || !Fits(bytes)) return false;
        while (entries.size() >= Count || bytes > Bytes-used) {
            used -= entries.front().bytes;
            removed.emplace_back(std::move(entries.front().value));
            entries.pop_front();
        }
        entries.push_back({bytes, std::move(entry)});
        used += bytes;
        return true;
    }
    template<class Match>
    std::unique_ptr<Entry> Take(Match match) {
        for (auto i=entries.begin(); i!=entries.end(); ++i) {
            if (!match(*i->value)) continue;
            used -= i->bytes;
            auto value=std::move(i->value);
            entries.erase(i);
            return value;
        }
        return nullptr;
    }
};

// Only the GPU thread accesses its own module ledger. A lost proof costs a
// normal graphics pipeline build, never weakens equality to a digest.
template<size_t Count = 256, size_t Bytes = 32*1024*1024>
class Modules {
    struct Entry { uint64_t id; std::vector<uint32_t> words; };
    std::deque<Entry> entries;
    size_t used{};
public:
    void Remember(uint64_t id, std::span<const uint32_t> words) {
        if (!id || words.empty() || words.size_bytes()>Bytes || !Count) return;
        while (entries.size()>=Count || words.size_bytes()>Bytes-used) {
            used -= entries.front().words.size()*sizeof(uint32_t);
            entries.pop_front();
        }
        entries.push_back({id,{words.begin(),words.end()}});
        used += words.size_bytes();
    }
    std::span<const uint32_t> Find(uint64_t id) const {
        for (auto i=entries.rbegin(); i!=entries.rend(); ++i)
            if (i->id==id) return i->words;
        return {};
    }
};

inline bool Matches(std::span<const uint32_t> a, std::span<const uint32_t> b) {
    return !a.empty() && std::ranges::equal(a,b);
}
} // namespace Libs::Graphics::PipelineHandover
