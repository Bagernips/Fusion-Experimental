#pragma once
#include "graphics/host_gpu/renderer/cache/streamBuffer.h"
#include <cstdlib>

namespace Libs::Graphics::Scratch {
constexpr uint64_t full = 128ull<<20, InitialBytes = 16ull<<20;
inline bool enabled(){
    static const bool on=[]{
        const char* p=std::getenv("FUSION_LAZY_SCRATCH");return p&&p[0]=='1'&&!p[1];
    }();
    return on;
}
inline bool active(MemoryUsage u,uint64_t size){
    return u==MemoryUsage::DeviceLocal && size==full && enabled();
}
Buffer& forCompute(StreamBuffer&,uint64_t,bool,GraphicContext&,CommandScheduler&);
}
