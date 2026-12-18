#pragma once

#include "common/debugCounters.h"
#include "graphics/host_gpu/graphicContext.h"
#include "graphics/host_gpu/renderer/cmdRecorder.h"
#include "graphics/host_gpu/renderer/masterSemaphore.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace Libs::Graphics {
class CommandScheduler;

// One primary graphics scheduler per capture. The presentation scheduler and sparse queue
// are outside this trace. The two GPU markers include dependencies and can overlap across
// submissions. Use the union of intervals, never the sum, for coverage on the queue.
class FusionGpuTiming {
public:
    static constexpr uint32_t Capacity = 256;
    static int64_t Now() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    static void Open(CommandScheduler* scheduler, const GraphicContext& graphics) {
        const char* flag = std::getenv("FUSION_GPU_TIMING");
        if (!flag || std::strcmp(flag, "1") != 0) return;
        std::lock_guard lock(registration);
        if (owner.load()) return;
        uint32_t count = 0;
        graphics.physical_device.getQueueFamilyProperties(&count, nullptr);
        std::vector<vk::QueueFamilyProperties> families(count);
        graphics.physical_device.getQueueFamilyProperties(&count, families.data());
        const uint32_t family = graphics.queue_family;
        const double period = graphics.physical_device_properties.limits.timestampPeriod;
        if (family >= count || !families[family].timestampValidBits || !(period > 0.0)) {
            std::fprintf(stderr, "[fusion-gpu] graphics queue timestamps unavailable\n");
            return;
        }
        auto trace = std::make_unique<FusionGpuTiming>();
        trace->device = graphics.device;
        trace->bits = families[family].timestampValidBits;
        trace->period_ns = period;
        vk::QueryPoolCreateInfo info {};
        info.queryType = vk::QueryType::eTimestamp;
        info.queryCount = Capacity * 2;
        if (graphics.device.createQueryPool(&info, nullptr, &trace->pool) != vk::Result::eSuccess) {
            std::fprintf(stderr, "[fusion-gpu] could not create timestamp pool\n");
            return;
        }
        trace->file = std::fopen("gpu-submits.csv", "wbx");
        if (!trace->file) {
            std::fprintf(stderr, "[fusion-gpu] could not create fresh gpu-submits.csv\n");
            return;
        }
        std::setvbuf(trace->file, nullptr, _IOFBF, 65536);
        std::fputs("tick,host_begin_ns,host_end_ns,submit_enter_ns,submit_exit_ns,threaded,work_marks,"
                   "draws,dispatches,waits,sparse,debug_op,status,timestamp_bits,timestamp_period_ns,"
                   "start_raw,end_raw,elapsed_ns\n", trace->file);
        std::fprintf(stderr, "[fusion-gpu] family=%u index=0 bits=%u ns_per_tick=%.12g\n",
                     family, trace->bits, period);
        active = trace.release();
        owner.store(scheduler, std::memory_order_release);
    }

    static FusionGpuTiming* Get(CommandScheduler* scheduler) {
        return owner.load(std::memory_order_acquire) == scheduler ? active : nullptr;
    }

    // Only the owning scheduler can touch the trace. All command buffers have completed
    // and the recording thread has stopped when this is called.
    static void Close(CommandScheduler* scheduler) {
        if (!Get(scheduler)) return;
        std::lock_guard lock(registration);
        owner.store(nullptr, std::memory_order_release);
        for (auto& sample : active->samples) {
            if (sample.tick) active->Publish(sample);
        }
        delete active;
        active = nullptr;
    }

    ~FusionGpuTiming() {
        if (pool) device.destroyQueryPool(pool);
        if (file) std::fclose(file);
    }

    void Begin(Cmd cmd, MasterSemaphore& timeline, uint64_t tick, uint64_t sent, bool threaded) {
        using namespace Common::DebugCounters;
        auto& slot = samples[tick % Capacity];
        // The recording thread publishes the queue-call times before m_sent_tick. Require
        // the latest use of this index to have been published, even after a busy ring.
        if (slot.tick && sent >= tick - Capacity && timeline.IsFree(slot.tick))
            Publish(slot);
        open = {};
        open.tick = tick;
        open.threaded = threaded;
        open.begin = Now();
        open.draws = GetCounter(Counter::Draws);
        open.dispatches = GetCounter(Counter::Dispatches);
        sampled = slot.tick == 0;
        if (!sampled) return; // Never wait on the GPU to free a profiling slot.
        const auto q = uint32_t(tick % Capacity) * 2;
        cmd.resetQueryPool(pool, q, 2);
        cmd.writeTimestamp2(vk::PipelineStageFlagBits2::eTopOfPipe, pool, q);
    }

    void End(Cmd cmd, uint32_t work, uint32_t waits, bool sparse, uint32_t op) {
        using namespace Common::DebugCounters;
        open.end = Now();
        open.draws = GetCounter(Counter::Draws) - open.draws;
        open.dispatches = GetCounter(Counter::Dispatches) - open.dispatches;
        open.work = work;
        open.waits = waits;
        open.sparse = sparse;
        open.op = op;
        if (!sampled) {
            Write(open, {}, "ring_busy", 0, 0, 0);
            return;
        }
        const auto index = uint32_t(open.tick % Capacity);
        cmd.writeTimestamp2(vk::PipelineStageFlagBits2::eBottomOfPipe, pool, index * 2 + 1);
        samples[index] = open;
    }

    // The caller holds the existing queue mutex. No logging or query reads inside that lock.
    static vk::Result Send(CommandScheduler* scheduler, vk::Queue queue, const vk::SubmitInfo& info, uint64_t tick) {
        auto* trace = Get(scheduler);
        if (!trace) return queue.submit(1, &info, nullptr);
        const auto enter = Now();
        const auto result = queue.submit(1, &info, nullptr);
        trace->calls[tick % Capacity] = {tick, enter, Now()};
        return result;
    }

private:
    struct Sample {
        uint64_t tick = 0;
        int64_t begin = 0, end = 0;
        uint64_t draws = 0, dispatches = 0;
        uint32_t work = 0, waits = 0, op = 0;
        bool sparse = false, threaded = false;
    };
    struct Call { uint64_t tick = 0; int64_t enter = 0, exit = 0; };
    static uint64_t GetCounter(Common::DebugCounters::Counter c) { return Common::DebugCounters::Get(c); }
    void Publish(Sample& s) {
        const auto index = uint32_t(s.tick % Capacity);
        std::array<uint64_t, 2> stamps {};
        const auto status = device.getQueryPoolResults(pool, 2 * index, 2, sizeof(stamps), stamps.data(),
                                                      sizeof(uint64_t), vk::QueryResultFlagBits::e64);
        const uint64_t mask = bits >= 64 ? UINT64_MAX : (uint64_t{1} << bits) - 1;
        const bool ambiguous = bits < 64 && double(Now() - s.begin) >= (double(mask) + 1.0) * period_ns;
        const double elapsed = double((stamps[1] - stamps[0]) & mask) * period_ns;
        const char* label = status != vk::Result::eSuccess ? "query_failed" :
                            ambiguous ? "wrap_ambiguous" : "ready";
        const auto& call = calls[index];
        Write(s, call.tick == s.tick ? call : Call{}, label, stamps[0] & mask, stamps[1] & mask, elapsed);
        s = {};
    }
    void Write(const Sample& s, const Call& c, const char* status, uint64_t start, uint64_t end, double ns) {
        std::fprintf(file, "%" PRIu64 ",%" PRId64 ",%" PRId64 ",%" PRId64 ",%" PRId64
                     ",%u,%u,%" PRIu64 ",%" PRIu64 ",%u,%u,%u,%s,%u,%.12g,%" PRIu64 ",%" PRIu64 ",%.3f\n",
                     s.tick, s.begin, s.end, c.enter, c.exit, unsigned(s.threaded), s.work, s.draws,
                     s.dispatches, s.waits, unsigned(s.sparse), s.op, status, bits, period_ns, start, end, ns);
    }

    inline static std::mutex registration;
    inline static std::atomic<CommandScheduler*> owner {nullptr};
    inline static FusionGpuTiming* active = nullptr;
    vk::Device device {};
    uint32_t bits = 0;
    double period_ns = 0;
    vk::QueryPool pool {};
    std::FILE* file = nullptr;
    std::array<Sample, Capacity> samples {};
    std::array<Call, Capacity> calls {};
    Sample open {};
    bool sampled = false;
};
} // namespace Libs::Graphics
