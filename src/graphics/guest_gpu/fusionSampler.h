#pragma once
#if defined(_WIN64)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <thread>
#include <cstdio>
#include <chrono>
#include <cstdlib>
// Developer-only sampling of our command processor. No calls to symbol engines
// or allocators while sampling. Decode addresses offline against the matching PDB.
inline std::jthread FusionSampleProcessor() {
    const auto* option = std::getenv("FUSION_SAMPLE");
    if (!option || *option!='1') return {};
    HANDLE thread{};
    if(!DuplicateHandle(GetCurrentProcess(),GetCurrentThread(),GetCurrentProcess(),&thread,
        THREAD_SUSPEND_RESUME|THREAD_GET_CONTEXT,FALSE,0)) return {};
    return std::jthread([thread](std::stop_token stop){
        auto* f = std::fopen("processor.csv","wbx");
        if(!f) {CloseHandle(thread);return;}
        const auto base=reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
        auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const auto limit=base+nt->OptionalHeader.SizeOfImage;
        const auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        while(!stop.stop_requested()){
            LARGE_INTEGER due{}; due.QuadPart=-14500;
            if(timer && SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))
                WaitForSingleObject(timer,100);
            else Sleep(2);
            CONTEXT context{}; context.ContextFlags=CONTEXT_FULL;
            DWORD64 trace[28]{};
            unsigned count=0;
            const auto now=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            if(SuspendThread(thread)==DWORD(-1)) break;
            if(GetThreadContext(thread,&context)){
                for(int level=0;level<36 && context.Rip;level++){
                    if(context.Rip>=base && context.Rip<limit && count<28)
                        trace[count++]=context.Rip-base;
                    DWORD64 image{}, frame{}; void* handler{};
                    auto* p=RtlLookupFunctionEntry(context.Rip,&image,nullptr);
                    if(!p) break;
                    RtlVirtualUnwind(UNW_FLAG_NHANDLER,image,context.Rip,p,&context,&handler,&frame,nullptr);
                }
            }
            ResumeThread(thread);
            std::fprintf(f,"%lld",(long long)now);
            for(unsigned i=0;i<count;++i)std::fprintf(f,",%llx",(unsigned long long)trace[i]);
            std::fputc('\n',f);
        }
        if(timer)CloseHandle(timer);
        std::fclose(f);CloseHandle(thread);
    });
}
#else
inline std::jthread FusionSampleProcessor(){return {};}
#endif
