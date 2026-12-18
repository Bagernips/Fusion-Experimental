#include "common/groupReuse.h"
#include "graphics/host_gpu/renderer/pipeline/wolverineStores.h"
#include "graphics/shader/recompiler/ir/ResourceSnapshot.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>

namespace Stores = Libs::Graphics::WolverineStores;
using Value = Libs::Graphics::ShaderRecompiler::IR::DescriptorValue;

struct Changes {
	uint64_t tick;
	bool lost;
	uint64_t Clock() const { return tick; }
	template <typename Visit>
	bool Since(uint64_t, Visit visit) const {
		if (lost) return false;
		visit(256, 2048);
		return true;
	}
};

struct State {
	Common::GroupReuse<Value, int> reuse;
	std::vector<Value> narrowed;
	std::vector<uint32_t> kept, members, events;
	bool narrow = false;
	unsigned verified = 0;

	bool Draw(std::span<const Value> values, const Stores::Reach& reach, Changes changes, int key, bool fast, bool check) {
		const bool prior = narrow && reuse.valid;
		narrow = reach.count != 0;
		bool same = false;
		if (narrow) {
			if (fast && prior) {
				same = Stores::NarrowChecked(values, reach, narrowed, kept, std::span(std::as_const(reuse.values)));
				verified += same;
				if (check) assert(!same || narrowed == reuse.values);
			} else {
				Stores::Narrow(values, reach, narrowed, kept);
			}
			values = narrowed;
		}
		events.clear();
		const auto resolve = [&](size_t rank, Common::GroupResult& result) {
			events.push_back(static_cast<uint32_t>(rank * 2));
			const auto& words = values[rank].dwords;
			result.outcome = static_cast<Common::GroupOutcome>(words[0] % 4u);
			result.address = Stores::ImageAddress(words[0], words[1]);
			result.end = result.address + 256u;
			return words[0] ^ words[7];
		};
		const auto repeat = [&](size_t rank, uint32_t&) {
			events.push_back(static_cast<uint32_t>(rank * 2 + 1));
			return changes.tick % 7 != 0;
		};
		if (!fast) return Common::ResolveGroup(values, key, true, members, reuse, changes, resolve, repeat);
		return Common::ResolveGroupChecked(values, key, true, members, reuse, same, changes, resolve, repeat);
	}
};

int main() {
	std::mt19937 random(713);
	State ref, opt;
	Stores::Reach reach;
	std::vector<Value> values;
	for (unsigned i = 0; i < 6000; ++i) {
		if (i % 67 == 0) {
			values.assign(random() % 512, Value {});
			for (auto& v: values) {
				v.dwords[0] = random() % 64;
				v.dword_count = 8;
			}
		}
		if (i % 5 == 0) {
			reach.count = 0;
			for (unsigned n = 0; n < (i / 5) % 18; ++n) reach.Add((1ull + n) * 256);
		}
		if (!values.empty()) {
			auto& v = values[random() % values.size()];
			v.dwords[random() % 8] ^= 1u << (random() % 32);
			if (i % 3 == 0) v.dword_count ^= 4u;
			if (values.size() >= 2 && i % 17 == 0) std::swap(values.front(), values.back());
		}
		const Changes changes {i / 2u, i % 71 == 0};
		const int key = i / 31;
		const bool a = ref.Draw(values, reach, changes, key, false, true);
		const bool b = opt.Draw(values, reach, changes, key, true, true);
		assert(a == b && ref.narrowed == opt.narrowed && ref.kept == opt.kept);
		assert(ref.members == opt.members && ref.events == opt.events && ref.reuse.values == opt.reuse.values);
		assert(ref.reuse.touched == opt.reuse.touched && ref.reuse.valid == opt.reuse.valid);
	}
	assert(opt.verified > 2500);
	std::printf("6000 draws matched, %u equality proofs\n", opt.verified);
	// Repeated sparse synthetic groups. This times the isolated work, not gameplay.
	values.assign(13000, Value {});
	for (unsigned i = 0; i < values.size(); ++i) {
		values[i].dwords[0] = i + 1;
		values[i].dword_count = 8;
	}
	reach.count = 0;
	reach.Add(512);
	for (bool fast: {false, true}) {
		State state;
		state.Draw(values, reach, {1, false}, 0, fast, false);
		const auto start = std::chrono::steady_clock::now();
		for (int i = 0; i < 3000; ++i) state.Draw(values, reach, {1, false}, 0, fast, false);
		const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start);
		std::printf("%s %lld ns/group, %u verified\n", fast ? "checked" : "baseline", static_cast<long long>(ns.count()/3000), state.verified);
	}
}
