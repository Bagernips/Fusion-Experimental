#pragma once

#include "common/packetStream.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace Libs::Graphics::FusionOverlap {

inline uint32_t Mode() {
	static const uint32_t mode = [] {
		const char* v = std::getenv("FUSION_COMMAND_OVERLAP");
		return v && (v[0] == '1' || v[0] == '2') && v[1] == '\0' ? uint32_t(v[0] - '0') : 0u;
	}();
	return mode;
}

inline uint64_t Now() {
	return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
	    std::chrono::steady_clock::now().time_since_epoch()).count());
}

// The producer alone accesses this state. No new thread, queue or packet kind.
// A later raw Handle() still drains the exact same prefix. Partial publication
// can only record that prefix. The sole queue submit remains the final packet.
struct Producer {
	const void* owner{};
	Common::PacketStream* stream{};
	uint32_t mode{};
	uint32_t work{};
	uint64_t start{}, last{};
	bool open{};
	uint64_t submits{}, groups{}, cuts{}, publications{}, eligible_packets{}, executed_early{};
	uint64_t sent_blocks{}, sent_ns{}, backlog_blocks{}, backlog_ns{}, drains{}, drain_ns{};

	void Begin(const void* caller, Common::PacketStream& target, uint32_t selected) {
		if (owner != caller || stream != &target || mode != selected) {
			*this = {};
			owner = caller;
			stream = &target;
			mode = selected;
		}
		last = start = target.Appended();
		work = 0;
		open = selected != 0;
	}

	// Called immediately *after* copying each complete draw/dispatch packet.
	// Batch small commands and bound the outstanding tail for descriptor-heavy draws.
	void AfterWork(Common::PacketStream& target) {
		if (!open || stream != &target) return;
		const auto n = target.Appended();
		const auto count = n - last;
		++work;
		if (count < 128 && (work < 8 || count < 32)) return;
		if (last == start) ++groups;
		++cuts;
		last = n;
		work = 0;
		if (mode == 1) {
			target.Publish();
			++publications;
		}
	}

	void Finish(Common::PacketStream& target) {
		if (!open || stream != &target) return;
		open = false;
		++submits;
		if (last == start) return;
		const auto done = target.Executed();
		eligible_packets += target.Appended() - start;
		// Packets executed before the producer queues this command's submit.
		// This includes pre-existing sparse publications and explicit drains.
		if (done > start) executed_early += done - start;
	}

	void Report(const void* caller) const {
		if (!mode || owner != caller || !submits) return;
		using U = unsigned long long;
		std::fprintf(stderr, "[fusion-overlap] steady_ns=%llu mode=%u submits=%llu groups=%llu cuts=%llu"
		             " publications=%llu eligible_packets=%llu early_packets=%llu sent_blocks=%llu"
		             " sent_ns=%llu backlog_blocks=%llu backlog_ns=%llu drains=%llu drain_ns=%llu\n",
		             U(Now()), mode, U(submits), U(groups), U(cuts), U(publications),
		             U(eligible_packets), U(executed_early), U(sent_blocks), U(sent_ns),
		             U(backlog_blocks), U(backlog_ns), U(drains), U(drain_ns));
	}
};

inline thread_local Producer producer{};

} // namespace Libs::Graphics::FusionOverlap
