#include "GuestProbe.h"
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
inline std::jthread GuestSampleProducer(bool producer,unsigned marker=5) {
    const auto* option = std::getenv("FUSION_GUEST_PROBE");
    if (!producer || !option || *option!='1') return {};
    HANDLE thread{};
    if(!DuplicateHandle(GetCurrentProcess(),GetCurrentThread(),GetCurrentProcess(),&thread,
        THREAD_SUSPEND_RESUME|THREAD_GET_CONTEXT|THREAD_QUERY_LIMITED_INFORMATION,FALSE,0)) return {};
    return std::jthread([thread,marker](std::stop_token stop){
        const auto base=reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
        auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const auto limit=base+nt->OptionalHeader.SizeOfImage;
        const auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        GuestProbe::row(0,0,4,base,limit-base,0);
        unsigned state=0xa48b9291^marker;
        while(!stop.stop_requested()){
            if(!GuestProbe::active()){Sleep(10);continue;}
            state^=state<<13;state^=state>>17;state^=state<<5;
            LARGE_INTEGER due{}; due.QuadPart=-7600-int(state%7200);
            if(timer && SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))
                WaitForSingleObject(timer,100);
            else Sleep(2);
            CONTEXT context{};context.ContextFlags=CONTEXT_CONTROL|(marker==8?CONTEXT_INTEGER:0);
            unsigned long long cycles=0;
            const auto a=GuestProbe::now();
            if(SuspendThread(thread)==DWORD(-1))break;
            const bool ok=GetThreadContext(thread,&context)!=0;
            ResumeThread(thread);
            const auto b=GuestProbe::now();
            if(ok&&QueryThreadCycleTime(thread,&cycles))
                GuestProbe::row(a,b,marker,context.Rip,0,cycles);
            if(ok&&marker==8&&b-a<150000) FiveGuestProbe::observe(a,b,context.Rip,context.R13,context.R12);
        }
        if(timer)CloseHandle(timer);
        CloseHandle(thread);
    });
}
#endif
