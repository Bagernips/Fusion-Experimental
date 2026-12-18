#include "graphics/fusionCrossover.h"
#ifndef EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_WOLVERINESTORES_H_
#define EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_WOLVERINESTORES_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

// Marvel's Wolverine's particle programs each have one image store, through a key read from a table the whole heap could
// be named by, so its candidates are every storage image in the heap: about 13,000 a stage, resolved and bound at every
// effect draw. What the key can be is in guest memory, though. From the disassembly of VS 311b7ad8a3a9382c (file
// fc94abf5b9e0e8e4) and PS b13fb3b0503c4b1b (file 2464e975d88b7f15):
//
//   list record, dword +8 >> 18  = material
//   registry (table +1600)       material * 96 + 28 = place
//   manager (table +1376)        place * 16 + 0x94  = slot
//   heap                         slot * 32          = the T# stored to
//
// The record's index comes from the draw (VS) or a flat input (PS). A hardware load past a buffer's size returns 0, so
// reading all of the list, and material 0, covers every index.
//
// Place 103's smoke trail (CHK_GP_CAN_DOCKS_TRAIL_TO_LUMBERYARD) draws two mesh-shader effect programs whose pixel stage
// stores the same way, about 26,000 candidates a draw (72-p103-mdi2). From the disassembly of PS e1b1faed6346aa06 (file
// 202513298d6c9f12) and PS d04a90915cd3cfed (file 8c261f12d99360cb): the same list (s[0:3]), heap (s[4:7]), registry and
// manager, with the table in s[20:23]; the first reads its slot at place * 16 + 0x84.
namespace Libs::Graphics::WolverineStores {

inline bool GroupReuseEnabled() {
	static const bool enabled = [] {
		const auto* value = std::getenv("FUSION_GROUP_REUSE");
		return value != nullptr && value[0] == '1' && value[1] == '\0';
	}();
	return enabled && Crossover::Arm(1);
}

inline constexpr uint64_t VertexProgram = 0x311b7ad8a3a9382cull;
inline constexpr uint64_t PixelProgram  = 0xb13fb3b0503c4b1bull;
inline constexpr uint64_t TrailPixelA   = 0xe1b1faed6346aa06ull;
inline constexpr uint64_t TrailPixelB   = 0xd04a90915cd3cfedull;
inline constexpr uint32_t MaxRecords    = 16;

// A pixel store program's chain: the user register of its table and the manager field of its slot.
struct PixelChain {
	uint64_t program;
	uint32_t table;
	uint32_t slot;
};
inline constexpr PixelChain PixelChains[] {{PixelProgram, 28u, 0x94u}, {TrailPixelA, 20u, 0x84u}, {TrailPixelB, 20u, 0x94u}};

[[nodiscard]] constexpr const PixelChain* FindPixelChain(uint64_t hash) {
	for (const auto& chain: PixelChains) {
		if (chain.program == hash) return &chain;
	}
	return nullptr;
}

[[nodiscard]] constexpr bool IsStoreProgram(uint64_t hash) {
	return hash == VertexProgram || FindPixelChain(hash) != nullptr;
}

// The images a draw's store can reach, by address.
struct Reach {
	std::array<uint64_t, MaxRecords + 1u> addresses {};
	uint32_t                              count = 0;

	[[nodiscard]] bool Holds(uint64_t address) const {
		return std::find(addresses.begin(), addresses.begin() + count, address) != addresses.begin() + count;
	}
	void Add(uint64_t address) {
		if (address != 0u && !Holds(address)) addresses[count++] = address;
	}
};

[[nodiscard]] constexpr uint64_t BufferBase(const uint32_t* v) {
	return uint64_t {v[0]} | (uint64_t {v[1] & 0xffffu} << 32u);
}
[[nodiscard]] constexpr uint32_t BufferStride(const uint32_t* v) {
	return (v[1] >> 16u) & 0x3fffu;
}
[[nodiscard]] constexpr uint64_t ImageAddress(uint32_t dword0, uint32_t dword1) {
	return (uint64_t {dword0} | (uint64_t {dword1 & 0xffu} << 32u)) << 8u;
}

// False when it can't be known: a read failed (`read(address, data, bytes)` returns false), a link in the chain is null,
// the list is longer than MaxRecords or has no stride, or no image is reached. The caller then binds every candidate. `read` must hand back the bytes as the GPU left
// them, not what guest memory holds of bytes the GPU may have written.
template <typename Read, typename Record>
[[nodiscard]] bool TraceReach(uint64_t program, std::span<const uint32_t> user_data, uint32_t user_data_base, Read&& read, Reach& reach, Record record_slot) {
	const bool vertex = program == VertexProgram;
	const auto* chain = vertex ? nullptr : FindPixelChain(program);
	reach.count       = 0;
	if (!vertex && chain == nullptr) return false;
	if (user_data.size() + user_data_base < (vertex ? 39u : chain->table + 4u) || user_data_base > (vertex ? 8u : 0u)) return false;
	const auto     reg  = [&](uint32_t r) { return user_data.data() + (r - user_data_base); };
	const uint32_t slot_field = vertex ? 0x94u : chain->slot;
	uint32_t       global[4] {};
	if (vertex) {
		if (!read(uint64_t {*reg(36)} | (uint64_t {*reg(37) & 0xffffu} << 32u), global, sizeof(global))) return false;
	} else {
		std::copy_n(reg(chain->table), 4, global);
	}
	uint32_t registry[4] {}, manager[4] {};
	if (BufferBase(global) == 0u) return false;
	if (!read(BufferBase(global) + 1600u, registry, sizeof(registry)) || !read(BufferBase(global) + 1376u, manager, sizeof(manager))) return false;
	const uint32_t* list = reg(vertex ? 8u : 0u);
	const uint32_t* heap = reg(vertex ? 12u : 4u);
	// A null link isn't the layout the disassembly shows: not known, so every candidate is bound.
	if (BufferBase(registry) == 0u || BufferBase(manager) == 0u || BufferBase(list) == 0u || BufferBase(heap) == 0u) return false;
	const auto      add  = [&](uint32_t material) {
        uint32_t place = 0, slot = 0, image[2] {};
        if (material < registry[2] && !read(BufferBase(registry) + material * 96ull + 28u, &place, sizeof(place))) return false;
        if (place * 16ull + slot_field + 4u <= uint64_t {manager[2]} * std::max(BufferStride(manager), 1u) &&
            !read(BufferBase(manager) + place * 16ull + slot_field, &slot, sizeof(slot))) {
            return false;
        }
        if (!read(BufferBase(heap) + slot * 32ull, image, sizeof(image))) return false;
        record_slot(BufferBase(heap), slot);
        reach.Add(ImageAddress(image[0], image[1]));
        return true;
	};
	const auto stride = BufferStride(list);
	if (stride < 12u || list[2] > MaxRecords) return false;
	for (uint32_t record = 0; record < list[2]; ++record) {
		uint32_t material = 0;
		if (!read(BufferBase(list) + uint64_t {record} * stride + 8u, &material, sizeof(material)) || !add(material >> 18u)) return false;
	}
	// Reaching no image at all would null every candidate: take it as not known instead.
	return add(0u) && reach.count != 0u;
}


template <typename Read>
[[nodiscard]] bool FindReach(uint64_t program, std::span<const uint32_t> user_data, uint32_t user_data_base, Read&& read, Reach& reach) {
    return TraceReach(program,user_data,user_data_base,read,reach,[](uint64_t,uint32_t){});
}

// Keys for the two effect programs whose address arithmetic is proven above.
// Do not infer a slot from an image address: multiple slots can alias the same image.
struct SlotKeys {
    std::array<uint32_t,MaxRecords+1> offsets{};
    size_t count{};
    template<class Read>
    bool Resolve(uint64_t hash, std::span<const uint32_t> user, uint32_t base, Read read,
                 uint64_t heap, uint64_t bytes, uint64_t first, uint64_t step, uint64_t probes) {
        count=0;
        if((hash!=VertexProgram && hash!=PixelProgram) || !step || !heap || (heap&3u) || bytes<32 || bytes>UINT32_MAX) return false;
        bool valid=true;
        Reach images;
        const auto record=[&](uint64_t address,uint32_t slot){
            const uint64_t offset=uint64_t{slot}*32;
            if(address!=heap || offset+32>bytes || offset<first || (offset-first)%step ||
               (offset-first)/step>=probes || count==offsets.size()){valid=false;return;}
            offsets[count++]=static_cast<uint32_t>(offset);
        };
        if(!TraceReach(hash,user,base,read,images,record) || !valid || count==0)return false;
        std::sort(offsets.begin(),offsets.begin()+count);
        count=std::unique(offsets.begin(),offsets.begin()+count)-offsets.begin();
        return true;
    }
};
// `narrowed` becomes `values` with every candidate over another image a null descriptor. `kept` lists the ranks that aren't
// null, so that the next call only touches those and the candidates that are in reach then.
template <typename Value>
void Narrow(std::span<const Value> values, const Reach& reach, std::vector<Value>& narrowed, std::vector<uint32_t>& kept) {
	Value null {};
	if (!values.empty()) null.dword_count = values[0].dword_count;
	if (narrowed.size() != values.size()) {
		narrowed.assign(values.size(), null);
	} else {
		for (const auto rank: kept) narrowed[rank] = null;
	}
	kept.clear();
	for (uint32_t rank = 0; rank < values.size(); ++rank) {
		const auto& value = values[rank];
		if (!reach.Holds(ImageAddress(value.dwords[0], value.dwords[1]))) continue;
		narrowed[rank] = value;
		kept.push_back(rank);
	}
}

// FindReach always excludes address zero. Every kept rank is therefore distinct from
// every null rank, including when two ranks point at the same image. The previous
// narrowed result has exactly kept.size() non-null ranks. Finding that many matches
// at their original ranks, comparing *all* descriptor words, proves equality. A
// formerly kept rank disappearing, or even one changed word, falls back to the
// ordinary comparison in ResolveGroupChecked. Never trust the guest heap pointer.
template <typename Value>
[[nodiscard]] bool NarrowChecked(std::span<const Value> values, const Reach& reach, std::vector<Value>& narrowed,
                                 std::vector<uint32_t>& kept, std::span<const Value> previous) {
	const auto old_count = kept.size();
	bool same = previous.size() == values.size() && narrowed.size() == values.size();
	Value null {};
	if (!values.empty()) null.dword_count = values[0].dword_count;
	if (narrowed.size() != values.size()) {
		narrowed.assign(values.size(), null);
	} else {
		for (const auto rank: kept) narrowed[rank] = null;
	}
	kept.clear();
	const auto keep = [&](uint32_t rank) {
		const auto& value = values[rank];
		same = same && previous[rank] == value;
		narrowed[rank] = value;
		kept.push_back(rank);
	};
	// Most draws reach one or two images. Hoist the choice out of the hot loop.
	const auto scan = [&](auto matches) {
		for (uint32_t rank = 0; rank < values.size(); ++rank) {
			const auto& words = values[rank].dwords;
			if (matches(ImageAddress(words[0], words[1]))) keep(rank);
		}
	};
	if (reach.count == 1) {
		scan([a = reach.addresses[0]](uint64_t address) { return address == a; });
	} else if (reach.count == 2) {
		scan([a = reach.addresses[0], b = reach.addresses[1]](uint64_t address) { return address == a || address == b; });
	} else {
		scan([&](uint64_t address) { return reach.Holds(address); });
	}
	return same && kept.size() == old_count;
}

} // namespace Libs::Graphics::WolverineStores

#endif // EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_WOLVERINESTORES_H_
