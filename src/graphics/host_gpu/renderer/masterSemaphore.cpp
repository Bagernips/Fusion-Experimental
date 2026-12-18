#include "GuestProbe.h"
#include "ArchBase.h"
#include "graphics/host_gpu/renderer/fusionStall.h"
#include "graphics/waitCost.h"
#include "graphics/host_gpu/renderer/masterSemaphore.h"

#include "common/assert.h"
#include "common/debugCounters.h"
#include "common/logging/log.h"
#include "graphics/host_gpu/graphicContext.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cinttypes>
#include <cstdio>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Libs::Graphics {

// Called under the capture lock only after a long wait has ended. Resolve
// module-relative addresses offline using this exact build's linker map.
void FusionStall::WriteWaitStack(uint64_t begin, uint64_t end, const char* kind, uint64_t tick) {
#if defined(_WIN32)
    static auto* base = GetModuleHandleW(nullptr);
    static auto* file = std::fopen("wait-stacks.csv","wbx");
    if (!file || !base) return;
    void* frames[22]{};
    const auto n=CaptureStackBackTrace(0,22,frames,nullptr);
    std::fprintf(file,"%" PRIu64 ",%" PRIu64 ",%s,%" PRIu64,begin,end,kind,tick);
    for(unsigned i=0;i<n;++i) {
        auto offset = reinterpret_cast<uintptr_t>(frames[i])-reinterpret_cast<uintptr_t>(base);
        if (offset<0x80000000u) std::fprintf(file,",%" PRIxPTR,offset);
    }
    std::fputc('\n',file);
#else
    (void)begin;(void)end;(void)kind;(void)tick;
#endif
}

namespace {

// Only called on failure. Do not make additional Vulkan calls against a
// potentially lost device or incorrectly advance its completion timeline.
void ReportTimelineFailure(const char* operation, vk::Result result,
                           uint64_t requested, uint64_t completed, uint64_t current) {
    const char* name = "OTHER";
    switch (result) {
        case vk::Result::eErrorDeviceLost: name = "VK_ERROR_DEVICE_LOST"; break;
        case vk::Result::eErrorOutOfDeviceMemory: name = "VK_ERROR_OUT_OF_DEVICE_MEMORY"; break;
        case vk::Result::eErrorOutOfHostMemory: name = "VK_ERROR_OUT_OF_HOST_MEMORY"; break;
        case vk::Result::eTimeout: name = "VK_TIMEOUT"; break;
        default: break;
    }
    std::fprintf(stderr,
        "FUSION_VULKAN_TIMELINE_FAILURE operation=%s result=%d (%s) requested=%" PRIu64
        " known_completed=%" PRIu64 " current=%" PRIu64 "\n",
        operation, static_cast<int>(result), name, requested, completed, current);
    std::fflush(stderr);
}

} // namespace

MasterSemaphore::MasterSemaphore(GraphicContext& graphics): m_graphics(graphics) {
	vk::SemaphoreTypeCreateInfo type_info {};
	type_info.semaphoreType = vk::SemaphoreType::eTimeline;
	type_info.initialValue  = 0;

	vk::SemaphoreCreateInfo create_info {};
	create_info.pNext = &type_info;

	const auto result = m_graphics.device.createSemaphore(&create_info, nullptr, &m_semaphore);
	EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess || m_semaphore == nullptr);
}

MasterSemaphore::~MasterSemaphore() {
	if (m_semaphore != nullptr) {
		m_graphics.device.destroySemaphore(m_semaphore, nullptr);
	}
}

void MasterSemaphore::Refresh() {
	uint64_t   counter = 0;
	const auto result  = m_graphics.device.getSemaphoreCounterValue(m_semaphore, &counter);
	if (result != vk::Result::eSuccess) {
		ReportTimelineFailure("vkGetSemaphoreCounterValue", result, 0, KnownGpuTick(), CurrentTick());
	}
	EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess);

	if(ArchBase::active && FusionStall::graphics.load()==this) ArchBase::active->completed(counter);
    auto known = m_gpu_tick.load(std::memory_order_acquire);
	while (known < counter &&
	       !m_gpu_tick.compare_exchange_weak(known, counter, std::memory_order_release,
	                                         std::memory_order_relaxed)) {
	}
}

void MasterSemaphore::Wait(uint64_t tick) {
	if (IsFree(tick)) {
		return;
	}
	Refresh();
	if (IsFree(tick)) {
		return;
	}

	ArchBase::Scope arch_wait(FusionStall::graphics.load()==this?ArchBase::Device:ArchBase::Secondary);
    vk::SemaphoreWaitInfo wait_info {};
	wait_info.semaphoreCount = 1;
	wait_info.pSemaphores    = &m_semaphore;
	wait_info.pValues        = &tick;

	Common::DebugCounters::ScopedTimer timer(Common::DebugCounters::Counter::GpuWaits,
	                                         Common::DebugCounters::Counter::GpuWaitNs);
	WaitCost::Span sample;
	const auto result = [&] {
        FusionStall::Sample timing{
            FusionStall::Enabled() && FusionStall::graphics.load() == this ? "graphics" : "secondary",
            tick, FusionStall::Enabled() ? KnownGpuTick() : 0,
                                   FusionStall::Enabled() ? CurrentTick() : 0};
        return m_graphics.device.waitSemaphores(&wait_info, UINT64_MAX);
    }();
	if (result != vk::Result::eSuccess) {
		ReportTimelineFailure("vkWaitSemaphores", result, tick, KnownGpuTick(), CurrentTick());
	}
	EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess);
	Refresh();
}

} // namespace Libs::Graphics
