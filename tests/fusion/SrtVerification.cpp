#include "graphics/shader/recompiler/ir/passes/SrtVerification.h"

#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

namespace V = Libs::Graphics::ShaderRecompiler::IR::SrtVerification;
struct Read {
	uint64_t address;
	uint32_t first, count;
	bool strict, ok;
};
constexpr uint64_t Base = 0x100000;
constexpr unsigned Pages = 200;
static std::array<uint32_t, Pages * 1024> guest;
static int forbidden = -1;
static bool fragmented;
static unsigned ranges, pages;
static const uint8_t* Range(uint64_t base, uint64_t bytes) {
	assert(base >= Base && (base % 4096) == 0 && bytes % 4096 == 0 && base + bytes <= Base + guest.size() * 4);
	++ranges;
	const int first = int((base - Base) / 4096);
	if (fragmented || (forbidden >= first && forbidden < first + int(bytes / 4096))) return nullptr;
	return reinterpret_cast<const uint8_t*>(guest.data() + first * 1024);
}
static const uint32_t* Page(void* self, uint64_t address, size_t count) {
	assert(self == &guest && (address & 4095) + count * 4 <= 4096);
	++pages;
	if (int((address - Base) / 4096) == forbidden) return nullptr;
	return guest.data() + (address - Base) / 4;
}
int main() {
	std::mt19937 random(911);
	for (auto& word: guest) word = random();
	const std::vector<uint32_t> expected(guest.begin(), guest.end());
	std::array reads {Read {Base + 28, 7, 158208, true, true}};
	V::Provider source {&guest, Page, Range};
	const auto fast = [&] { return V::Verify(reads, expected, &source, V::Provider::SinglePage); };
	const auto reference = [&] { return V::Verify(reads, expected, &guest, Page); };
	assert(fast() && ranges == 1 && pages == 0);
	assert(reference() && pages == 155);
	std::printf("632832 bytes, %u page probes vs %u range probe\n", pages, ranges);
	assert(V::Provider::SinglePage(&source, Base, 1) == guest.data());
	for (int i: {0, 1, 77, 154}) {
		forbidden = i;
		assert(!fast() && !reference());
	}
	forbidden = -1;
	for (unsigned i: {7u, 1023u, 1024u, 158214u}) {
		guest[i] ^= 1;
		assert(!fast() && !reference());
		guest[i] ^= 1;
	}
	fragmented = true;
	pages = 0;
	assert(fast() && pages == 155);
	reads.front().ok = false;
	assert(!fast());
	reads.front().ok = true;
	const auto same = std::span<const uint32_t>(guest).subspan(20, 65536);
	assert(V::AlreadyLogged(reads, expected, true, Base + 80, same));
	assert(!V::AlreadyLogged(reads, expected, false, Base + 80, same));
	assert(!V::AlreadyLogged(reads, expected, true, Base + 79, same));
	assert(!V::AlreadyLogged(reads, expected, true, UINT64_MAX - 3, same));
	guest[65555] ^= 1;
	assert(!V::AlreadyLogged(reads, expected, true, Base + 80, same));
	guest[65555] ^= 1;
	reads.front().ok = false;
	assert(!V::AlreadyLogged(reads, expected, true, Base + 80, same));
	for (int i = 0; i < 2500; ++i) {
		const uint32_t start = random() % (guest.size() - 1);
		const uint32_t words = random() % (guest.size() - start) + 1;
		reads.front() = {Base + start * 4u, start, words, false, true};
		forbidden = int(random() % (Pages + 1)) - 1;
		fragmented = (random() & 1u) != 0;
		const auto changed = random() % guest.size();
		guest[changed] ^= 1;
		assert(fast() == reference());
		guest[changed] ^= 1;
	}
	std::puts("SRT verification tests passed");
}
