#pragma once
#include <atomic>
#include <cstdlib>
#include <cstdio>
namespace UltraHud {
inline bool active(){static const bool v=std::getenv("FUSION_ULTRA_HUD")!=nullptr;return v;}
inline std::atomic<unsigned> mode{std::getenv("FUSION_ULTRA_COMPACT")?1u:0u};
inline std::atomic<bool> baseline{false};
inline std::atomic<unsigned> rawHeight{0};
inline std::atomic<unsigned> revision{0};
inline void cycle(){
    auto next=(mode.load()+1u)%3u;
    mode=next;
    ++revision;
    std::fprintf(stderr,"[ultra-hud] mode=%u\n",next);
}
inline void compare(){
    baseline=!baseline.load();
    ++revision;
    std::fprintf(stderr,"[ultra-hud] compare=%s\n",baseline.load()?"linear":"enhanced");
}
}

