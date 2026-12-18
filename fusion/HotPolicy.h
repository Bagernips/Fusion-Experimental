#pragma once
#include "Ledger.h"
namespace Libs::Graphics::Residency {
// A sample is evidence of demand only if measured entirely inside the
// producer's descriptor. Identical consecutive writes are still demand.
struct Heat {
    U last{},hotFrom{},hits{};
    bool replaced{};
    void note(U f,bool slow) {
        if(f<=last)return;
        if(!slow || f-last>24){hits=0;hotFrom=0;}
        if(slow){if(!hits)hotFrom=f;++hits;}
        last=f;
    }
    bool eligible(U f,const Page& p)const{
        return !replaced&&hits>=3&&p.bad>=3&&p.last==last&&last>=hotFrom+4&&f>=last&&f-last<=8;
    }
};
struct Limit {
    static constexpr unsigned Capacity=4;
    struct Ticket {U guest{},frame{};};
    std::array<Ticket,8> attempts{};
    unsigned live{},used{};
    U next{};
    bool allowed(U guest,U f)const{
        if(live>=Capacity||f<next)return false;
        for(auto p:attempts)if(p.frame && f<p.frame+1200 &&
            (p.guest>guest?p.guest-guest:guest-p.guest)<Tile)return false;
        const auto old=attempts[used%attempts.size()].frame;
        return !old||f>=old+1200;
    }
    void debit(U guest,U f){
        attempts[used++%attempts.size()]={guest,f};next=f+5;
    }
};
inline bool covered(U start,U bytes,unsigned i){
    const U a=i*Tile,b=a+Tile;
    return start<b && std::min(b,start+bytes)>=std::max(a,start)+Test && !(start&3);
}
}


