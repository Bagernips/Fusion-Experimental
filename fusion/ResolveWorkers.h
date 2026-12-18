#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <utility>
// Only optional speculative resource walks participate. Never abandon guest
// commands, translation ownership, publications or work queued for the GPU.
namespace FusionResolve {
using U=uint64_t;
inline bool enabled(){
    static const bool value=[] {auto p=std::getenv("FUSION_RESOLVE_WORKERS");
        return p && p[0]=='1' && !p[1];}();
    return value;
}
struct Ticket { U seq=0; uint32_t queue=UINT32_MAX; };
inline thread_local Ticket current{};
struct Bind {
    Ticket previous;
    explicit Bind(Ticket t):previous(std::exchange(current,t)){}
    ~Bind(){current=previous;}
    Bind(const Bind&)=delete;
};
inline std::array<std::atomic<U>,57> front{};
struct Totals {
    std::atomic<U> before{}, after{}, abandoned{}, elapsed{}, capacity{}, notified{}, started{}, missed{}, behind{};
};
inline Totals totals{};
inline void start(){
    for(auto& f:front) f.store(0,std::memory_order_relaxed);
}
inline void advance(uint32_t q,U seq) {
    // A queue has a single command processor. Publish only the first slice.
    if(q<front.size() && enabled()) front[q].store(seq,std::memory_order_release);
}
inline bool obsolete(Ticket t) {
    return t.seq!=0 && t.queue<front.size() &&
           front[t.queue].load(std::memory_order_acquire)>t.seq;
}
inline bool skip(Ticket t) {
    if(!enabled() || !obsolete(t))return false;
    totals.before.fetch_add(1,std::memory_order_relaxed);
    return true;
}
inline void scanned(bool past){
    if(enabled()) (past?totals.behind:totals.started).fetch_add(1,std::memory_order_relaxed);
}
inline void notify(std::condition_variable& cv, size_t n){
    if(n && enabled()){totals.notified.fetch_add(1,std::memory_order_relaxed);cv.notify_all();}
}
using namespace std::chrono_literals;
template<class Lock,class Predicate>
bool room(std::condition_variable& changed,Lock& lock, Predicate ok) {
    if(!enabled()){changed.wait(lock,ok);return true;}
    while(!ok()){
        if(obsolete(current)){totals.capacity.fetch_add(1,std::memory_order_relaxed);return false;}
        changed.wait_for(lock,2ms);
    }
    return !obsolete(current);
}
struct Gate {
    std::mutex original;
    std::timed_mutex timed;
};
// Acquiring the plan lock is the only point where the scanner or an offload
// can be interrupted. The plan has shared mutable scratch. Once entered,
// materialization runs to completion with exclusive ownership as before.
class Walk {
    std::unique_lock<std::mutex> plain;
    std::unique_lock<std::timed_mutex> timed;
public:
    explicit Walk(Gate& gate){
        if(!enabled()){plain=std::unique_lock<std::mutex>(gate.original);return;}
        if(skip(current))return;
        timed=std::unique_lock<std::timed_mutex>(gate.timed,std::defer_lock);
        if(!timed.try_lock()){
            while(!timed.try_lock_for(2ms)){
                totals.elapsed.fetch_add(1,std::memory_order_relaxed);
                if(obsolete(current)){totals.abandoned.fetch_add(1,std::memory_order_relaxed);return;}
            }
        }
        if(obsolete(current)){
            timed.unlock();totals.after.fetch_add(1,std::memory_order_relaxed);
        }
    }
    explicit operator bool()const{return plain.owns_lock()||timed.owns_lock();}
};
inline void summary(){
    if(!enabled())return;
    std::fprintf(stderr,"[resolve-workers] skip=%llu post=%llu abandoned=%llu timeouts=%llu capacity=%llu notify=%llu scanned=%llu behind=%llu\n",
        (unsigned long long)totals.before.load(),(unsigned long long)totals.after.load(),
        (unsigned long long)totals.abandoned.load(),(unsigned long long)totals.elapsed.load(),
        (unsigned long long)totals.capacity.load(),(unsigned long long)totals.notified.load(),
        (unsigned long long)totals.started.load(),(unsigned long long)totals.behind.load());
}
}
