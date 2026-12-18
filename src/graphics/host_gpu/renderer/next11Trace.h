#include "graphics/fusionCrossover.h"
#pragma once
#include "common/debugCounters.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace Libs::Graphics::Next11Trace {
using Clock = std::chrono::steady_clock;
inline long long NowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
}
inline bool Enabled() {
    static const bool enabled = std::getenv("KYTY_NEXT11_TRACE") != nullptr;
    return enabled;
}
inline void Frame() {
    if (!Enabled()) return;
    using namespace Common::DebugCounters;
    static FILE* file = std::fopen("native-frames.csv", "w");
    if (!file) return;
    static const bool header = std::fputs("steady_ns,wait_ns,waits,texture_upload,buffer_upload,texture_download,buffer_download,texture_evictions,buffer_evictions,shaders,pipelines,draws,dispatches,submits,thread_ns,shader_ns,pipeline_ns,present_ns,dropped,late\n", file) >= 0;
    (void)header;
    std::fprintf(file, "%lld", NowNs());
    for (auto counter : {Counter::GpuWaitNs, Counter::GpuWaits, Counter::TextureUploadBytes, Counter::BufferUploadBytes,
                         Counter::TextureDownloadBytes, Counter::BufferDownloadBytes, Counter::TextureEvictions,
                         Counter::BufferEvictions, Counter::ShadersCompiled, Counter::PipelinesCreated, Counter::Draws, Counter::Dispatches, Counter::QueueSubmits, Counter::GpuThreadBusyNs, Counter::ShaderCompileNs, Counter::PipelineCreateNs, Counter::PresentNs, Counter::DroppedPresents, Counter::LateVblanks}) {
        std::fprintf(file, ",%llu", static_cast<unsigned long long>(Get(counter)));
    }
    std::fputc('\n', file);
    static unsigned frames = 0;
    if (++frames % 4 == 0) std::fflush(file);
    if (Crossover::Active()) Crossover::completed.store(frames,std::memory_order_relaxed);
}
}


