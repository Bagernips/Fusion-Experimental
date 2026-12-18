#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <atomic>
// Binary searches over a 32-bit key use at most 32 iterations. Use a distinct
// range in the existing specialization key for direct strided image tables.
// Zero still denotes ordinary dense indexing and 1..32 retain their old meaning.
namespace Libs::Graphics::ShaderRecompiler::CompactImage {
inline constexpr uint32_t Base = 40;
constexpr bool Packed(uint32_t mode) { return mode>=Base && mode<Base+8; }
constexpr bool Dense(uint32_t mode) { return !mode || Packed(mode); }
constexpr uint32_t Mode(bool affine, uint64_t step, uint64_t first){
    return affine && step && !(step%32) && !(first%4) ? Base+uint32_t((first/4)%8) : 0;
}
constexpr uint64_t Word(uint64_t offset, uint32_t mode){return offset/(Packed(mode)?32u:4u);}
inline uint32_t Choose(bool affine,uint64_t step,uint64_t first,uint64_t size){
    static const bool enabled=[](){auto* v=std::getenv("FUSION_COMPACT_IMAGES");return v && *v=='1';}();
    if(!enabled || size<65536)return 0;
    auto mode=Mode(affine,step,first);
    static std::atomic<unsigned> count{};
    if(count.fetch_add(1,std::memory_order_relaxed)<12)
        std::fprintf(stderr,"[fusion-stride] size=%llu step=%llu first=%llu mode=%u\n",
                     (unsigned long long)size,(unsigned long long)step,(unsigned long long)first,mode);
    return mode;
}
}
