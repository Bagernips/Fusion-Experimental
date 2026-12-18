#include "graphics/host_gpu/uploadFast.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>

using Bits = Common::BitArray<1024>;
using Libs::Graphics::UploadFast::Mark;
using Libs::Graphics::UploadFast::MarkUploaded;

// Probe both words on either side of the boundary. Interleave a fault
// between each observation and check that a stale hit cannot survive the
// writer's release increment. The sole clearer is the GPU upload thread.
static void CheckReadProof() {
	for (const size_t page: {size_t(62), size_t(63), size_t(64), size_t(65)}) {
		for (unsigned at = 0; at < 5; ++at) {
			Bits dirty;
			dirty.Set(2);
			uint64_t changes = 1;
			const auto fault = [&](unsigned step) {
				if (step != at) return;
				dirty.Set(page);
				++changes;
			};
			fault(0);
			const auto before = changes;
			fault(1);
			const bool low = dirty.Any(63, 64);
			fault(2);
			const bool high = dirty.Any(64, 65);
			fault(3);
			const bool hit = !(low || high);
			fault(4);
			assert(!hit || before != changes || !dirty.Any(63, 65));
			if (at == 0) assert(hit == !dirty.Any(63, 65));
		}
	}
}

int main() {
	CheckReadProof();
	std::mt19937 rng(0xc16afeu);
	unsigned retained = 0, changed = 0, fallback = 0;
	for (unsigned i = 0; i < 30000; ++i) {
		Bits cpu, gpu, kept, zero;
		const size_t first = i % 5 == 0 ? 0 : rng() % 1024;
		const size_t end = i % 7 == 0 ? 1024 : i % 3 == 1 ? std::min<size_t>(1024, first + 1 + rng()%5)
		                                                : first + 1 + rng() % (1024 - first);
		for (unsigned p = 0; p < 1024; ++p) {
			const bool target = p >= first && p < end;
			const unsigned sample = target && i % 4 == 1 ? 1 + rng()%2 : rng()%7;
			if (sample == 1) gpu.Set(p);
			else if (sample == 2) kept.Set(p);
			else if (sample == 3) zero.Set(p);
			else if (!target && sample == 4) cpu.Set(p);
		}
		if (i % 11 == 0) {
			const auto p = first + rng() % (end - first);
			cpu.Set(p);
			kept.Unset(p);
			gpu.Unset(p);
		}
		const bool reject = cpu.Any(first, end);
		auto readable = ~(gpu | kept);
		const Bits cpu_before(cpu);
		auto expected_gpu = gpu, expected_kept = kept, expected_zero = zero;
		if (!reject) {
			expected_gpu.SetRange(first, end);
			expected_kept.UnsetRange(first, end);
			expected_zero.UnsetRange(first, end);
		}
		// Reference performs the entire original 1024-bit reconciliation.
		const auto expected_readable = ~(expected_gpu | expected_kept);
		const auto expected_notify = readable ^ expected_readable;
		unsigned calls = 0;
		const auto result = MarkUploaded(cpu, gpu, kept, zero, readable, first, end, [&](Bits& updated) {
			assert(++calls == 1 && !updated.None());
			assert((expected_notify ^ updated).None());
			assert((readable ^ expected_readable).None());
		});
		assert(result == (reject ? Mark::Fallback : expected_notify.None() ? Mark::Retained : Mark::Changed));
		assert(calls == (result == Mark::Changed ? 1u : 0u));
		assert((gpu ^ expected_gpu).None() && (kept ^ expected_kept).None());
		assert((cpu_before ^ cpu).None() && (zero ^ expected_zero).None());
		assert((readable ^ expected_readable).None());
		retained += result == Mark::Retained;
		changed += result == Mark::Changed;
		fallback += result == Mark::Fallback;
	}
	assert(retained && changed && fallback);
	std::printf("30000 upload ownership transitions matched: retained=%u changed=%u fallback=%u\n",
	            retained, changed, fallback);
}
