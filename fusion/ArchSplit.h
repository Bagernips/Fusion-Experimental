#include "GuestProbe.h"
#pragma once
#include "ArchBase.h"
namespace ArchSplit {
using namespace ArchBase;
inline bool enabled(){
    static const bool on=[](){ auto* s=std::getenv("FUSION_ARCH_BASE");return s&&*s=='1'; }();
    return on;
}
// One record per submitted command list, suspend point or flip request.
// Flush observations after the guest queue unlocks, never in its critical section.
struct Submit; inline thread_local Submit* current{}; struct Submit { Submit* prev=current;
    U start=enabled()?now():0, ready{},attempt{},locked{},kind{},id{};
    Submit(U code,U queue):kind(code),id(queue){current=this;}
    void prepared(){if(start)ready=now();}
    void entering(){if(start)attempt=now();}
    void acquired(){if(start)locked=now();}
    ~Submit(){current=prev;
        if(!start)return;
        const U row[]={start,ready,attempt,locked,now(),kind,id};
        if(GuestProbe::active()) GuestProbe::row(start,row[4],kind+20,id,locked,GuestProbe::cycles());
        static auto* out=[](){auto* f=std::fopen("arch-submit.bin","wbx");
            if(f)std::setvbuf(f,nullptr,_IOFBF,65536);return f;}();
        if(out)std::fwrite(row,sizeof(row),1,out);
    }
};
// Sample one quarter of binding requests, not one quarter of the stages of a binding.
// Unsampled requests stay in their parent's buffer-rebind bucket.
inline thread_local bool deep{};
inline bool selected(){
    static thread_local unsigned x=0x2b5d3b69u;
    x^=x<<13;x^=x>>17;x^=x<<5;
    return (x&3)==0;
}
struct Detail {
    Trace* t{};
    Byte previous{};
    bool old=deep;
    explicit Detail(Byte code,bool request=false){
        if(request)deep=active&&active->base&&selected();
        if(deep&&active&&active->base){
            t=active;previous=t->code;
            t->set(phase(code));
        }
    }
    ~Detail(){if(t)t->set(previous);deep=old;}
    Detail(const Detail&)=delete;
};
}

