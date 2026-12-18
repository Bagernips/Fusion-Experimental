#include "graphics/host_gpu/renderer/cache/rangeProof.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <algorithm>
using namespace Libs::Graphics;
int main(){
    std::mt19937 gen(2041);
    unsigned passed=0, declined=0;
    for(unsigned i=0;i<150000;++i){
        bool dirty[256]={};
        for(unsigned n=0;n<i%12;++n)dirty[gen()%256]=true;
        uint64_t a=gen()%239, b=a+17+gen()%(240-a);
        auto modified=[&](uint64_t start,uint64_t bytes){
            assert(start>=a && bytes>0 && bytes<=b-start && start<b);
            return std::any_of(dirty+start,dirty+start+bytes,[](bool v){return v;});
        };
        bool proof=FusionBind::CleanEdges<16>(a,b-a,[&](auto s,auto n){
            assert(s%16==0 && n%16==0);
            return !modified(s,n);
        },modified);
        assert(proof==((a%16 || b%16) && !modified(a,b-a)));
        proof?++passed:++declined;
    }
    auto fail=[](auto,auto){assert(false);return false;};
    assert(!FusionBind::CleanEdges<16>(UINT64_MAX-5,55,fail,fail));
    assert(!FusionBind::CleanEdges<16>(0,0,fail,fail));
    assert(!FusionBind::CleanEdges<16>(10,16,fail,fail));
    auto reject=[](auto,auto){return false;};
    assert(!FusionBind::CleanEdges<16>(1,48,reject,fail));
    printf("Partial regions %u proven %u deferred\n",passed,declined);
}
