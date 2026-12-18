#pragma once
#include <span>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <algorithm>
namespace Libs::Graphics::TableUpdate {
// Shadow is ordinary CPU memory. Never read back the write-combined mapping.
// The caller owns this slot exclusively until the new command is submitted.
inline size_t Apply(std::span<const uint8_t> input, std::span<uint8_t> shadow, uint8_t* destination, bool initialized) {
    const size_t n=input.size();
    if(!initialized){
        std::memcpy(shadow.data(),input.data(),n);
        std::memcpy(destination,input.data(),n);
        return n;
    }
    size_t written=0;
    for(size_t at=0;at<n;at+=4096){
        const size_t bytes=std::min(size_t{4096},n-at);
        if(std::memcmp(input.data()+at,shadow.data()+at,bytes)==0)continue;
        std::memcpy(shadow.data()+at,input.data()+at,bytes);
        std::memcpy(destination+at,input.data()+at,bytes);
        written+=bytes;
    }
    return written;
}
template<class Slots,class Ready>
int Acquire(const Slots& pool, size_t size, uint64_t tick, Ready ready) {
    // Prefer a retired allocation of the same shape to preserve the common prefix.
    int any=-1;
    uint64_t completed=0;
    for(size_t i=0;i<pool.size();++i){
        const auto& s=pool[i];
        if(s.tick>=tick) continue;
        if(s.tick>completed){
            if(!ready(s.tick))continue;
            completed=s.tick;
        }
        if(s.size==size)return int(i);
        if(any<0)any=int(i);
    }
    return any;
}
}
