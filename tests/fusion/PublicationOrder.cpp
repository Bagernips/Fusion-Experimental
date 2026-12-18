#include "graphics/host_gpu/renderer/pipeline/publicationOrder.h"
#include <cassert>
#include <cstdio>
#include <random>

using Libs::Graphics::PublicationOrder;
int main() {
	for (bool enabled: {false,true}) {
		for (bool taken: {false,true}) {
			PublicationOrder<unsigned,2> q(enabled);
			unsigned discarded=0;
			auto put=[&](unsigned n){q.Publish(n%2,std::make_unique<unsigned>(n),[&](auto p){discarded+=*p;});};
			put(1);
			if(taken) assert(*q.Take(1)==1);
			put(2);
			put(3); // 1 expires, but key 1 now names 3.
			assert(q.stale==1);
			auto v=q.Take(1);
			assert(enabled ? v && *v==3 : !v);
			assert(q.recovered==unsigned(enabled));
			assert(*q.Take(0)==2 && !q.Size());
			assert(discarded==(taken?0u:1u)+(enabled?0u:3u));
		}
	}
	PublicationOrder<unsigned,23> q(true);
	std::mt19937 rng(927);
	unsigned expected[16]{}, n=0, discarded=0, taken=0;
	for(unsigned i=0;i<100000;++i){
		const unsigned key=rng()%16;
		if(rng()%4){
			expected[key]=++n;
			q.Publish(key,std::make_unique<unsigned>(n),[&](auto p){assert(p);++discarded;});
		}else{
			auto v=q.Take(key);
			auto e=expected[key];
			if(e && n-e<23){assert(v && *v==e);++taken;}
			else assert(!v);
			expected[key]=0;
		}
		assert(q.Size()<=23 && q.Size()+discarded+taken==n);
	}
	std::puts("Publication order passed both duplicate-key cases and 100000 randomized operations");
}
