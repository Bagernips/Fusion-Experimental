#pragma once
#include <cstdlib>
#include <atomic>
namespace Common::FusionCapture {
inline std::atomic<bool> panel{false};
inline bool Enabled(){
    static const bool on=[] {auto* flag=std::getenv("FUSION_CAPTURE");return flag && flag[0]=='1';}();
    return on;
}
}
