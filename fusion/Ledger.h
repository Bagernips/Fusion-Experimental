#pragma once
#include <algorithm>
#include <cstdlib>
#include <array>
#include <cstdint>
#include <vector>
namespace Libs::Graphics::Residency {
using U=uint64_t;
constexpr U MiB=1ULL<<20, Tile=4*MiB, Test=MiB/2;
constexpr unsigned Group=8, Samples=32, Bytes=16, Witness=Samples*Bytes;
struct Page {
    unsigned physical{},seen{},bad{},ok{};
    U lock{};
    U last{},change{},mark{},stableFrom{},maxGap=96;
    unsigned stableCount{};
    bool active{};
    bool quiet(U frame,U freshness) const {
        if(stableCount<4||!last||last>frame||frame-last>freshness)return false;
        return !active||(last>=stableFrom&&last-stableFrom>=2*freshness);
    }
    void record(U frame,double us,double ref,double sys,U hash){
        if(frame<=last)return;
        const bool changed=seen && mark!=hash;
        if(!seen||frame-last>maxGap){
            bad=ok=0;
            stableCount=0;
        }
        if(changed){change=frame;active=true;stableCount=0;}
        if(stableCount==0)stableFrom=frame;
        stableCount=std::min(stableCount+1,32u);
        mark=hash;++seen;last=frame;
        // A busy transfer engine must never qualify all ranges as degraded.
        if(!(ref>0&&ref<14&&sys>24&&sys>ref*3)){bad=ok=0;return;}
        if(us>ref*4 && us>=sys*.50 && us>19){bad=std::min(bad+1,32u);ok=0;}
        else if(us>0&&us<ref*2.6&&us<16){ok=std::min(ok+1,32u);bad=0;}
        else bad=ok=0;
    }
};
struct Choice { int a=-1,b=-1;explicit operator bool()const{return a>=0&&b>=0&&a!=b;} };
struct Ledger{
    std::vector<Page> pages;
    U epoch=1,ready=0;
    // Preserve the burst limit but let verified long-running resources recover again.
    static constexpr unsigned Burst=24;
    static constexpr U Horizon=1200;
    std::array<U,Burst> history{};
    U moves=0;
    bool available(U frame)const {
        if(frame<ready)return false;
        if(moves<Burst)return true;
        const U oldest=history[moves%Burst];
        return frame>=oldest && frame-oldest>=Horizon;
    }
    explicit Ledger(U bytes=0):pages(bytes/Tile){
        const U gap=16+10*((pages.size()+Group-1)/Group);
        for(unsigned i=0;i<pages.size();++i){
            pages[i].physical=i;
            pages[i].maxGap=gap;
        }
    }
    Choice select(U frame,U freshness,U first=0,U end=0) const{
        auto overlaps=[&](int i){return U(i)*Tile<end && (U(i)+1)*Tile>first;};
        if(end && first>=end)return {};
        if(!available(frame))return {};
        Choice c;
        for(int i=0;i<(int)pages.size();++i){
            const auto& p=pages[i];
            if(!p.last||p.last>frame||frame-p.last>freshness||p.lock>frame)continue;
            if(end&&!overlaps(i))continue;
            if(p.bad<3||!p.active||frame-p.change>freshness)continue;
            if(c.a<0||p.bad>pages[c.a].bad)c.a=i;
        }
        if(c.a<0)return {};
        for(int i=0;i<(int)pages.size();++i){
            const auto& p=pages[i];
            if(end&&overlaps(i))continue;
            if(p.ok<3||p.lock>frame||!p.quiet(frame,freshness))continue;
            if(std::abs(c.a-i)<=2)continue;
            // Keep donors away from observed writes, including adjacent pages.
            bool used=false;
            for(int j=std::max(0,i-2);j<=std::min(i+2,int(pages.size())-1);++j)used|=!pages[j].quiet(frame,freshness);
            if(!used && (c.b<0 || p.last>pages[c.b].last))c.b=i;
        }
        return c;
    }
    void commit(Choice c,U frame){
        auto& a=pages.at(c.a);auto& b=pages.at(c.b);
        std::swap(a.physical,b.physical);
        a.bad=b.bad=a.ok=b.ok=0;
        a.lock=frame+128;b.lock=frame+384;
        history[moves%Burst]=frame;
        ready=frame+10;++moves;++epoch;
    }
};
}
