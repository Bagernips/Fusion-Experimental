#pragma once
#include "UltraHud.h"
#include <cstring>
#include <cmath>
#include <algorithm>
#include <array>
#include <chrono>
#include <string>
#include <windows.h>
#ifdef min
#undef min
#undef max
#endif

namespace UltraHud {
struct Feed {
    using Clock=std::chrono::steady_clock;
    uint32_t seq=0;
    HANDLE map{};
    const char* mem{};
    std::array<float,168> stats{};
    Clock::time_point last{},retry{};
    Feed(){stats.fill(-1);}
    ~Feed(){
        if(mem)UnmapViewOfFile(mem);
        if(map)CloseHandle(map);
    }
    void read(){
        auto now=Clock::now();
        if(!mem && now>=retry){
            retry=now+std::chrono::seconds(1);
            char name[80];
            std::snprintf(name,sizeof(name),"Local\\FusionStats%lu",static_cast<unsigned long>(GetCurrentProcessId()));
            if(!map)map=OpenFileMappingA(FILE_MAP_READ,FALSE,name);
            if(map)mem=static_cast<const char*>(MapViewOfFile(map,FILE_MAP_READ,0,0,4096));
        }
        if(!mem)return;
        auto counter=reinterpret_cast<const volatile uint32_t*>(mem);
        uint32_t next=*counter;
        if(next && !(next&1u) && seq!=next){
            std::array<float,168> tmp;
            std::atomic_thread_fence(std::memory_order_acquire);
            std::memcpy(tmp.data(),mem+4,sizeof(tmp));
            std::atomic_thread_fence(std::memory_order_seq_cst);
            if(*counter==next){
                for(float& n:tmp)if(!std::isfinite(n)||n<0||n>100000)n=-1;
                stats=tmp;seq=next;last=now;
            }
        }
        if(now-last>std::chrono::seconds(2))stats.fill(-1);
    }
};
inline float draw(unsigned width,unsigned height){
    unsigned view=mode.load();
    if(view==2)return 0;
    static Feed feed;
    feed.read();
    const auto& v=feed.stats;
    static unsigned n=0;
    if(++n==1||n%600==0)
        std::fprintf(stderr,"[ultra-hud] composited=%u surface=%ux%u seq=%u mode=%u\n",n,width,height,feed.seq,view);
    auto* d=ImGui::GetForegroundDrawList();
    float s=std::clamp(std::min(width/1920.f,height/1080.f),.75f,2.5f);
    static const bool left=std::getenv("FUSION_ULTRA_LEFT")!=nullptr;
    const float x=left?12*s:width-350*s,y=12*s;
    const bool mini=view==1||height<550;
    auto pt=[&](float a,float b){return ImVec2(x+a*s,y+b*s);};
    constexpr auto white=IM_COL32(246,249,255,255),muted=IM_COL32(167,188,208,255),
        blue=IM_COL32(77,218,255,255),green=IM_COL32(178,247,116,255),gold=IM_COL32(255,191,102,255),
        rule=IM_COL32(44,63,82,255),violet=IM_COL32(202,171,255,255);
    auto box=[&](float a,float b,float w,float h,ImU32 c,float r=0.f){d->AddRectFilled(pt(a,b),pt(a+w,b+h),c,r*s);};
    auto label=[&](float a,float b,float size,const std::string& t,ImU32 c,float align=0.f){
        auto* font=ImGui::GetFont();
        float fs=size*s;
        auto p=pt(a,b);p.x-=align*font->CalcTextSizeA(fs,10000.f,0.f,t.c_str()).x;
        d->AddText(font,fs,p,c,t.c_str());
    };
    auto value=[&](unsigned k,int digits=1,const char* unit="")->std::string{
        if(v[k]<0)return "--";
        char text[48];
        std::snprintf(text,sizeof(text),"%.*f%s",digits,double(v[k]),unit);
        return text;
    };
    box(0,0,338,mini?159:426,IM_COL32(8,16,28,241),12);
    box(1,1,336,37,IM_COL32(20,34,50,252),10);
    for(int i=0;i<3;i++)box(17-i*2,10+i*7,21-i*5,4,i==0?blue:i==1?white:green,1);
    label(46,10,17,"F U S I O N",white);
    const auto raw=rawHeight.load();
    std::string title=baseline.load()?"LINEAR":(raw?"ULTRA":"WAITING");
    if(raw)title+=" "+std::to_string(raw)+"p";
    label(325,11,15,title+" / "+std::to_string(height)+"p",baseline.load()?gold:blue,1);
    bool has=v[0]>=0;
    label(16,46,13,has?(v[15]>0?"SCREEN FPS  EST.":"SCREEN FPS"):"OUTPUT FPS",blue);
    label(14,59,38,value(has?0:1),white);
    label(320,46,13,has?"OUTPUT FPS":"SCREEN FPS",muted,1);
    label(320,65,has?26:17,has?value(1):"Unavailable",has?white:muted,1);
    box(16,100,306,1,rule);
    const char* names[]={"NATIVE","GENERATED","NATIVE 1% LOW"};
    for(unsigned i=0;i<3;i++){
        float px=60+106.f*i;
        label(px,108,12,names[i],i==0?blue:i==1?green:gold,.5f);
        label(px,124,25,value(2+i),white,.5f);
        if(i<2)box(px+52,111,1,33,rule);
    }
    if(mini)return y+159*s;
    box(16,154,306,1,rule);
    label(16,164,13,"NATIVE FRAME TIME",white);
    label(320,164,13,value(5,1," ms median"),blue,1);
    for(int k=0;k<3;k++)box(17,192+23.f*k,303,1,rule);
    bool valid=false;
    ImVec2 before{};
    for(unsigned i=0;i<152;i++){
        float ms=v[16+i],xp=17+2.f*i;
        if(ms<0){valid=false;continue;}
        float yp=247-.60f*std::min(ms,100.f);
        box(xp,yp,2,248-yp,IM_COL32(16,61,79,255));
        auto p=pt(xp,yp);
        if(valid)d->AddLine(before,p,blue,1.5f*s);
        if(ms>=100)box(xp,184,2,5,gold);
        valid=true;before=p;
    }
    label(16,255,14,"P95  "+value(6,1," ms"),gold);
    label(320,255,14,"REPEATS  "+value(7,1," /s"),muted,1);
    box(16,278,306,1,rule);
    auto bar=[&](float a,float b,float w,float f,ImU32 col){
        box(a,b,w,4,rule,2);
        if(f>0)box(a,b,w*std::min(1.f,f),4,col,2);
    };
    label(16,289,16,"GPU",green);
    label(63,289,16,value(8,0,"%"),white);
    bar(111,296,65,v[8]/100,green);
    label(320,289,15,value(12,0," C")+"    "+value(11,0," W"),white,1);
    label(16,314,14,"VRAM  "+value(10,2," GiB"),white);
    label(320,314,14,value(9,0," MHz"),muted,1);
    label(16,335,13,"RTX 3080 Ti",muted);
    bar(111,340,152,v[10]/12,green);
    label(320,335,13,"12 GiB",muted,1);
    box(16,359,306,1,rule);
    label(16,369,16,"CPU",violet);
    label(63,369,16,value(13,0,"%"),white);
    bar(111,376,65,v[13]/100,violet);
    label(320,369,15,"RAM  "+value(14,1," GiB"),white,1);
    label(16,400,13,"F9 HUD     F10 COMPARE     F11 WINDOW",muted);
    return y+426*s;
}
}

