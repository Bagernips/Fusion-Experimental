#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <cstdint>
namespace Pivot {
using U=uint64_t;
constexpr U bytes=384ull*216*4;
inline U now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline int mode(){
    static const int result=[] {
        const auto* v=std::getenv("FUSION_PIVOT");
        if(!v)return 0;
        if(!std::strcmp(v,"compare"))return 1;
        if(!std::strcmp(v,"direct"))return 2;
        return 0;
    }();
    return result;
}
struct Snapshot {
    U base{},serial{},tick{},index{},issued{},done{};
    std::atomic<bool> ready{};
    unsigned char image[bytes];
};
struct Request { U addr{},index{},issued{},tick{}; bool accepted{}; };
inline thread_local Request request;
inline thread_local std::shared_ptr<Snapshot> pending;
inline thread_local U count{};
inline void event(const char* kind,U index,U tick,U stamp,U detail){
    static FILE* f=std::fopen("pivot.csv","wx");
    if(f&&index<10000)std::fprintf(f,"%s,%llu,%llu,%llu,%llu,%llu\n",kind,
      (unsigned long long)index,(unsigned long long)tick,(unsigned long long)stamp,
      (unsigned long long)now(),(unsigned long long)detail);
}
template<class Slots,class Images>
inline U match(const Slots& slots,const Images& images){
    if(slots.size()!=2||images.size()!=2)return 0;
    for(unsigned i=0;i<2;++i){
        const auto& r=slots[i];const auto& im=images[i];
        const auto& view=im.desc.view_info;const auto& info=im.desc.info;
        if(!im.image_id||!im.image_view||r.heap||r.indirect_capacity||r.atomic||
           r.read!=(i==0)||r.written!=(i==1)||unsigned(view.format)!=100||
           view.base_level||view.base_layer||info.samples!=1||
           info.extent.width!=384||info.extent.height!=216||info.extent.depth!=1||
           !info.data.address||!info.data.size||info.data.address>UINT64_MAX-info.data.size||
           info.IsTiled()!=(i==0))return 0;
    }
    const auto& a=images[0].desc.info.data;
    const auto& b=images[1].desc.info.data;
    if(b.size!=bytes||(b.address<a.address+a.size&&a.address<b.address+b.size))return 0;
    return b.address;
}
}
