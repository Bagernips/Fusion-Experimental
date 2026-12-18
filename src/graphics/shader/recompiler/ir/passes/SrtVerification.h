#include "graphics/fusionCrossover.h"
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string_view>

namespace Libs::Graphics::ShaderRecompiler::IR::SrtVerification {

inline bool Enabled() {
	static const bool enabled = [] {
		const char* value = std::getenv("FUSION_SRT_REUSE");
		return value != nullptr && std::string_view(value) == "1";
	}();
	return enabled && Crossover::Arm(1);
}

// Worker only. A successful observation can stand in for a contained one only
// if the reader kind and every byte agree. Conflicting observations stay in the
// log so verification has to satisfy both. Never assume a page stayed clean.
template <typename Entries>
bool AlreadyLogged(const Entries& reads, std::span<const uint32_t> words, bool strict,
                   uint64_t address, std::span<const uint32_t> values) {
	if (values.empty() || (address & 3u) != 0 || UINT64_MAX - address < values.size_bytes()) return false;
	// Bound work on long lists of unrelated descriptors.
	const size_t limit = std::min<size_t>(reads.size(), 32);
	for (size_t i = 0; i < limit; ++i) {
		const auto& prior = reads[reads.size() - 1 - i];
		if (!prior.ok || prior.strict != strict || prior.address > address || (prior.address & 3u) != 0 ||
		    prior.count < values.size() || UINT64_MAX - prior.address < uint64_t {prior.count} * 4u) continue;
		const auto offset = (address - prior.address) / 4u;
		if (offset <= prior.count - values.size())
			return std::memcmp(words.data() + prior.first + offset, values.data(), values.size_bytes()) == 0;
	}
	return false;
}

// A provider opting in to a whole-range probe. SinglePage remains a valid
// ordinary peek. StillReads only unwraps this adapter for its own callback.
struct Provider {
	using Peek = const uint32_t* (*)(void*, uint64_t, size_t);
	using Find = const uint8_t* (*)(uint64_t, uint64_t);
	void* data;
	Peek  page;
	Find  range;

	static const uint32_t* SinglePage(void* self, uint64_t address, size_t words) {
		const auto& p = *static_cast<Provider*>(self);
		return p.page(p.data, address, words);
	}
};

template <typename Entries>
bool Verify(const Entries& reads, std::span<const uint32_t> expected, void* data, Provider::Peek peek) {
	Provider::Find range = nullptr;
	if (peek == Provider::SinglePage) {
		const auto& p = *static_cast<Provider*>(data);
		range = p.range;
		peek = p.page;
		data = p.data;
	}
	for (const auto& entry: reads) {
		if (!entry.ok) return false;
		uint64_t address = entry.address;
		if (range && entry.count > 1024 && (address & 3u) == 0) {
			// Prove ALL pages, including the unused edges of both end pages,
			// on each take. An unmapped, dirty or fragmented span falls through.
			const uint64_t base = address & ~uint64_t {4095};
			const uint64_t bytes = uint64_t {entry.count} * 4u;
			const uint64_t extent = (address - base + bytes + 4095u) & ~uint64_t {4095};
			if (base && UINT64_MAX - base >= extent) {
				if (const auto* first = range(base, extent)) {
					if (std::memcmp(first + (address - base), expected.data() + entry.first, bytes) != 0) return false;
					continue;
				}
			}
		}
		for (size_t done = 0; done < entry.count;) {
			const size_t n = std::min<size_t>(entry.count - done, std::max<uint64_t>((4096u - (address & 4095u)) / 4u, 1u));
			const uint32_t* words = peek(data, address, n);
			if (words == nullptr || std::memcmp(words, expected.data() + entry.first + done, n * 4u) != 0) return false;
			done += n;
			address += uint64_t {n} * 4u;
		}
	}
	return true;
}

} // namespace Libs::Graphics::ShaderRecompiler::IR::SrtVerification
