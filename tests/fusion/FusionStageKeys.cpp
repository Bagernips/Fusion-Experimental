#include "graphics/host_gpu/renderer/pipeline/fusionStageKeys.h"

#include <cassert>
#include <cstdio>
#include <unordered_map>

namespace {
struct Key {
	uint64_t hash;
	uint32_t stage, count, size;
	std::vector<uint32_t> words;

	bool operator==(const Key&) const = default;
};

struct Hash {
	size_t operator()(const Key& key) const { return key.hash; }
};

void CheckSources() {
	using Map = std::unordered_map<Key, uint32_t, Hash>;
	Map programs;
	FusionStageKeys::HotNodes<Map> hot;
	const Key a{45, 0, 12, 128, {0, 8, 9}};
	assert(hot.Probe(a) == nullptr);
	hot.Remember(*programs.try_emplace(a, 7).first);
	assert(hot.Probe(a)->second == 7);
	auto* node = hot.Probe(a);
	programs.rehash(4096);
	programs.at(a) = 9;
	assert(hot.Probe(a) == node);
	assert(hot.Probe(a)->second == 9);

	auto different = a;
	different.stage++;
	assert(!hot.Probe(different));
	different = a;
	different.count++;
	assert(!hot.Probe(different));
	different = a;
	different.size++;
	assert(!hot.Probe(different));
	different = a;
	different.words.back()++;
	assert(!hot.Probe(different));
	hot.Remember(*programs.try_emplace(different, 11).first);
	assert(!hot.Probe(a));
	assert(hot.Probe(different)->second == 11);
	auto collision = different;
	collision.hash += hot.nodes.size();
	assert(!hot.Probe(collision));
	hot.Remember(*programs.try_emplace(collision, 12).first);
	assert(hot.Probe(collision)->second == 12);
	assert(!hot.Probe(different));
	assert(programs.at(a) == 9);
}

void CheckQueueVariants() {
	using Words = std::vector<uint32_t>;
	FusionStageKeys::Scratch scratch;
	unsigned builds = 0;
	for (uint32_t dispatch = 0; dispatch < 1000; ++dispatch) {
		const bool async = (dispatch & 1u) != 0;
		const bool queue_keyed = (dispatch & 2u) != 0;
		const bool normalized = async && !queue_keyed;
		const Words scan{dispatch, async, 64};
		const Words lookup{dispatch, async && queue_keyed, 64};
		const auto before = builds;
		FusionStageKeys::Request request{scratch, lookup, normalized};
		if ((dispatch & 4u) != 0) continue; // no scanner or recording consumer
		const auto build = [&](Words& dst) {
			++builds;
			dst = scan;
		};
		const auto& full = request.Full(build);
		assert(full == scan);
		assert((&full == &lookup) == !normalized);
		assert(&request.Full(build) == &full);
		assert(builds == before + normalized);
		assert(lookup[1] == (async && queue_keyed));
	}
	assert(builds == 125 && scratch.rebuilt == builds);
	assert(scratch.shared == 750 && scratch.repeated == 125);
}
} // namespace

int main() {
	CheckSources();
	CheckQueueVariants();
	std::puts("stage keys: exact identity, collision, rehash, live updates and queue reuse passed");
}
