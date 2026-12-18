#include "graphics/host_gpu/renderer/image/fusionUploadCoverage.h"

#include <array>
#include <cassert>
#include <cstdio>
#include <vector>

using namespace Libs::Graphics::FusionUpload;
struct Model {
	struct Extent { uint32_t width, height, depth; };
	struct Mip {
		uint64_t linear_offset, linear_size;
		uint32_t linear_pitch;
		uint64_t offset, size;
		uint32_t tail_x, tail_y, surface_z;
	};
	struct {
		struct { uint32_t bytes_per_element, block_size; } block;
		uint32_t texel_width, texel_height;
	} tiling{{4,65536},1,1};
	struct { uint32_t levels, layers; } resources{1,1};
	struct { uint64_t address, size; } data{0x100000,6*65536};
	std::array<Mip,16> mip_layout{};
	std::array<Extent,16> extents{};
	uint64_t linear_slice_stride{};
	uint32_t first_tail_level = 2;
	Extent MipExtent(uint32_t n) const { return extents[n]; }
};

int main() {
	unsigned verified=0;
	// Reference implementation marks every byte the shader writes, including BC edge blocks.
	for (uint32_t bytes: {1u,2u,4u,8u,16u})
	for (uint32_t block: {1u,4u})
	for (uint32_t width=1; width<=35; ++width)
	for (uint32_t height=1; height<=9; ++height)
	for (uint32_t layers: {1u,2u,3u})
	for (uint32_t pad: {0u,1u}) {
		Model m;
		const auto w=(width+block-1)/block, h=(height+block-1)/block;
		m.extents[0]={width,height,layers};
		m.tiling={{bytes,65536},block,block};
		auto& mip=m.mip_layout[0];
		mip.linear_pitch=w+pad;
		mip.linear_size=(w+pad)*bytes*h;
		const auto capacity=(layers*mip.linear_size+3)&~uint64_t{3};
		std::vector<unsigned char> hits(capacity);
		for (unsigned z=0;z<layers;++z)
			for (unsigned y=0;y<h;++y)
				for (unsigned x=0;x<w;++x)
					for (unsigned b=0;b<bytes;++b)
						++hits.at(z*mip.linear_size+(y*mip.linear_pitch+x)*bytes+b);
		bool all=true;
		for (auto hit:hits) if (hit!=1) all=false;
		assert(CompleteDetile(m,0,w*h*layers,capacity)==all);
		++verified;
	}
	Model m;
	m.resources.levels=3;
	m.extents[0]={8,8,2};
	m.extents[1]={4,4,2};
	m.mip_layout[0]={0,256,8,2*65536,4*65536,0,0,0};
	m.mip_layout[1]={512,64,4,65536,65536,0,0,0};
	assert(CompleteDetile(m,2,160,640));
	assert(!CompleteDetile(m,2,159,640));
	m.mip_layout[1].linear_offset=508;
	assert(!CompleteDetile(m,2,160,640));
	m.mip_layout[1].linear_offset=512;
	m.linear_slice_stride=512;
	assert(!CompleteDetile(m,2,160,640));
	m.linear_slice_stride=0;
	assert(SkippablePrefix(m,1)==2*65536);
	assert(SkippablePrefix(m,2)==65536);
	assert(!SkippablePrefix(m,0) && !SkippablePrefix(m,3));
	for (uint32_t count:{1u,2u}) {
		auto prefix=SkippablePrefix(m,count);
		for (uint32_t i=0;i<count;++i) {
			auto l=m.mip_layout[i];
			for (uint64_t b=0;b<l.size;++b) {
				const auto rebased=l.offset-prefix+b;
				assert(rebased<m.data.size-prefix);
				assert(m.data.address+prefix+rebased==m.data.address+l.offset+b);
			}
		}
	}
	auto bad=m; bad.mip_layout[1].offset+=1; assert(!SkippablePrefix(bad,2));
	bad=m; bad.mip_layout[1].size+=65536; assert(!SkippablePrefix(bad,2));
	bad=m; bad.resources.layers=2; assert(!SkippablePrefix(bad,1));
	bad=m; bad.first_tail_level=1; assert(!SkippablePrefix(bad,2));
	bad=m; bad.data.address=UINT64_MAX-16383; assert(!SkippablePrefix(bad,2));
	bad=m; bad.mip_layout[0].surface_z=1; assert(!SkippablePrefix(bad,2));
	std::printf("PASS %u detile layouts, packed mips, rebase equality, gap and alias guards\n",verified);
}
