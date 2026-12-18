#pragma once
#include <cstdint>
#include <utility>

namespace Libs::Graphics::UploadRoute {
constexpr uint64_t MiB = 1024ull*1024;
constexpr uint64_t Reserve = 16*MiB;
// Use only unused tail space. Never force the shared constants ring to wrap.
// Caller passes the actual non-coherent reservation and effective alignment.
constexpr bool Fits(uint64_t capacity,uint64_t offset,uint64_t size,uint64_t alignment) {
    if (!size || size>16*MiB || offset>capacity || capacity-offset<Reserve) return false;
    const auto pad=alignment ? (alignment-offset%alignment)%alignment : 0;
    const auto room=capacity-offset-Reserve;
    return pad<=room && size<=room-pad;
}

enum class Path { Staging, Tail, Wait };
template<class TryStaging, class TryTail, class Wait>
inline auto Select(bool enabled,TryStaging staging,TryTail tail,Wait wait) {
    if (enabled) {
        if (auto m=staging();m.first) return std::pair{Path::Staging,m};
        if (auto m=tail();m.first) return std::pair{Path::Tail,m};
    }
    return std::pair{Path::Wait,wait()};
}
}

