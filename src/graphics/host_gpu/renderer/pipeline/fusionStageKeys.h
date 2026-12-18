#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace FusionStageKeys {

// Per program cache, GPU thread only. The owning unordered_map is append-only.
// Rehash preserves node addresses but invalidates iterators. Never memoize a
// permutation, resource snapshot, or any guest memory read here.
template<class Map>
struct HotNodes {
	using Node = typename Map::value_type;
	std::array<Node*, 256> nodes {};
	uint64_t probes = 0, hits = 0;

	Node* Probe(const typename Map::key_type& key) {
		++probes;
		auto* node = nodes[key.hash % nodes.size()];
		if (!node || !(node->first == key)) return nullptr;
		++hits;
		return node;
	}

	void Remember(Node& node) { nodes[node.first.hash % nodes.size()] = &node; }
};

// The scanner always keys the real queue. When the lookup normalized async
// compute, regenerate the original key lazily, at most once per Get. Only the
// capacity of the separate vector survives from one request to the next.
struct Scratch {
	std::vector<uint32_t> original;
	uint64_t shared = 0, rebuilt = 0, repeated = 0;
};

struct Request {
	Scratch& scratch;
	const std::vector<uint32_t>& lookup;
	bool normalized;
	bool built = false;

	template<class Build>
	const std::vector<uint32_t>& Full(Build build) {
		if (!normalized) {
			++scratch.shared;
			return lookup;
		}
		if (!built) {
			build(scratch.original);
			built = true;
			++scratch.rebuilt;
		} else {
			++scratch.repeated;
		}
		return scratch.original;
	}
};

} // namespace FusionStageKeys
