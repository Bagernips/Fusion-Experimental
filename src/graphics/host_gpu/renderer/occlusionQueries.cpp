#include "graphics/host_gpu/renderer/fusionStall.h"
#include "graphics/host_gpu/renderer/queryDependencies.h"
#include "graphics/waitCost.h"
#include "graphics/host_gpu/renderer/occlusionQueries.h"

#include "graphics/host_gpu/graphicContext.h"
#include "graphics/host_gpu/renderer/commandScheduler.h"

#include <algorithm>

namespace Libs::Graphics {

// Queries no dump has read yet; past them a draw counts one sample.
constexpr uint32_t QUERY_COUNT = 16384;

namespace {
struct QueryTrace {
    QueryDependencies::Producer latest;
    QueryDependencies::Producer covered;
    const OcclusionQueries* split_owner{};
    uint64_t split_first{};
    uint64_t split_tick{};
    uint64_t split_ns{};
    uint64_t batches{}, splits{}, submit_ns{}, blocked_ns{};
};
thread_local QueryTrace query_trace;
} // namespace

OcclusionQueries::OcclusionQueries(GraphicContext& graphics, CommandScheduler& scheduler)
    : m_scheduler(scheduler) {
	if (!graphics.occlusion_queries_enabled) {
		return;
	}
	m_device = graphics.device;
	const vk::QueryPoolCreateInfo info {.queryType  = vk::QueryType::eOcclusion,
	                                    .queryCount = QUERY_COUNT};
	RequireVulkanSuccess(m_device.createQueryPool(&info, nullptr, &m_pool), "vkCreateQueryPool");
	m_device.resetQueryPool(m_pool, 0, QUERY_COUNT);
	m_results.resize(QUERY_COUNT);
	if (graphics.occlusion_query_precise_enabled) {
		m_control = vk::QueryControlFlagBits::ePrecise;
	}
}

OcclusionQueries::~OcclusionQueries() {
	if (m_pool) {
		m_device.destroyQueryPool(m_pool, nullptr);
	}
}

int32_t OcclusionQueries::BeginQuery(Cmd command) {
	if (m_begun - m_read == QUERY_COUNT) {
		m_uncounted++;
		return -1;
	}
	const auto query = static_cast<uint32_t>(m_begun++ % QUERY_COUNT);
	command.beginQuery(m_pool, query, m_control);
    if (QueryDependencies::Enabled() || FusionStall::Enabled()) {
        query_trace.latest = {this, m_begun, m_scheduler.CurrentTick()};
    }
	return static_cast<int32_t>(query);
}

void OcclusionQueries::Dump(uint64_t address) {
    if (QueryDependencies::Enabled() || FusionStall::Enabled()) {
        auto& trace = query_trace;
        const auto tick = m_scheduler.CurrentTick();
        const auto producer = trace.latest.TickFor(this, m_begun);
        trace.covered = {this, m_begun, producer};
        if (m_dumps.empty()) {
            trace.split_owner = nullptr;
        } else if (QueryDependencies::Enabled() && QueryDependencies::SubmitPrefix({
            (address & 8u) == 0, m_open, m_dumps.front().tick, tick, producer,
            m_dumps.front().queries, m_dumps.back().queries, m_begun, m_read})) {
            // This is an event packet between draws. The scheduler performs
            // the same end hook and barriers as a normal CountWork submit.
            const auto start = WaitCost::Now();
            m_scheduler.Flush();
            trace.split_ns = WaitCost::Now() - start;
            trace.submit_ns += trace.split_ns;
            trace.split_owner = this;
            trace.split_first = m_dumps.front().queries;
            trace.split_tick = tick;
            ++trace.splits;
        }
    }
	// Begins dump to the results, ends 8 bytes into them.
	if ((address & 8u) == 0) {
		m_open++;
	} else if (m_open != 0) {
		m_open--;
	}
	m_dumps.push_back({address, m_scheduler.CurrentTick(), m_begun, m_uncounted});
}

void OcclusionQueries::PublishDumps() {
	WaitCost::Scope cost(WaitCost::Query);
	if (const auto last = m_dumps.back().queries; last != m_read) {
		const auto tick = m_dumps.back().tick;
        const bool trace = FusionStall::Enabled();
        const auto known = trace ? m_scheduler.GetMasterSemaphore().KnownGpuTick() : 0;
        const auto recording = trace ? m_scheduler.CurrentTick() : 0;
        const bool measure = trace || QueryDependencies::Enabled();
        const auto start = measure ? WaitCost::Now() : 0;
        // Guest predication, release labels and CPU polling observe the last
        // dump, even if the final query producer is an earlier submission.
        m_scheduler.Wait(tick);
        const auto end = measure ? WaitCost::Now() : 0;
        auto& stats = query_trace;
        if (measure) {
            stats.blocked_ns += end - start;
            if (++stats.batches % 512 == 0) {
                using U = unsigned long long;
                std::fprintf(stderr, "[fusion-query] enabled=%d batches=%llu splits=%llu submit_ns=%llu wait_ns=%llu\n",
                    int(QueryDependencies::Enabled()), U(stats.batches), U(stats.splits),
                    U(stats.submit_ns), U(stats.blocked_ns));
            }
        }
        if (trace) {
            const auto producer = stats.covered.TickFor(this, last);
            const bool split = stats.split_owner == this && stats.split_first == m_dumps.front().queries &&
                               stats.split_tick == m_dumps.front().tick;
            // Count groups of trailing dumps that need no additional host query.
            // The guest still receives each counter in its original order.
            auto first = m_dumps.size() - 1;
            while (first && m_dumps[first - 1].queries == last) --first;
            static std::mutex lock;
            std::lock_guard hold(lock);
            static FILE* f = [] {
                auto* stream = std::fopen("query-drains.csv", "w");
                if (stream) std::fputs("start_ns,end_ns,known,recording,tick,first_complete_tick,queries,dumps,trailing,producer_tick,split_tick,split_ns\n", stream);
                return stream;
            }();
            if (f) {
                using U = unsigned long long;
                std::fprintf(f, "%llu,%llu,%llu,%llu,%llu,%llu,%llu,%zu,%zu,%llu,%llu,%llu\n",
                    U(start), U(end), U(known), U(recording), U(tick), U(m_dumps[first].tick),
                    U(last - m_read), m_dumps.size(), m_dumps.size() - first - 1, U(producer),
                    U(split ? stats.split_tick : 0), U(split ? stats.split_ns : 0));
            }
        }
		// The unread queries wrap around the pool at most once.
		for (uint64_t read = m_read; read < last;) {
			const auto first = static_cast<uint32_t>(read % QUERY_COUNT);
			const auto count =
			    static_cast<uint32_t>(std::min<uint64_t>(last - read, QUERY_COUNT - first));
			RequireVulkanSuccess(
			    m_device.getQueryPoolResults(m_pool, first, count, count * sizeof(uint64_t),
				                             m_results.data() + first, sizeof(uint64_t),
				                             vk::QueryResultFlagBits::e64),
			    "vkGetQueryPoolResults");
			m_device.resetQueryPool(m_pool, first, count);
			read += count;
		}
	}
	for (const auto& dump: m_dumps) {
		for (; m_read < dump.queries; m_read++) {
			m_samples += m_results[m_read % QUERY_COUNT];
		}
		WriteZPassCounters(reinterpret_cast<volatile uint64_t*>(dump.address),
		                   m_samples + dump.uncounted, (dump.address & 8u) == 0);
	}
	m_dumps.clear();
}

} // namespace Libs::Graphics
