#pragma once
#include "GuestProbe.h"
namespace Five {
inline thread_local bool issued=false;
inline bool schedule(){
    static bool on=[] {auto v=std::getenv("FUSION_FIVE_SCHEDULE");return v&&*v=='1';}();
    return on;
}
inline void range(uint64_t a,uint64_t n,unsigned code){
    if(GuestProbe::active()) FiveGuestProbe::range(a,n,code);
}
}
