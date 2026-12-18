#include "graphics/host_gpu/renderer/pipeline/wolverineStores.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
namespace W=Libs::Graphics::WolverineStores;
int main(){
 std::array<uint32_t,65536> memory{};
 std::array<uint32_t,48> regs{};
 auto read=[&](uint64_t addr,void* dst,uint64_t size){
    if(addr>sizeof(memory)-size || addr%4)return false;
    std::memcpy(dst,memory.data()+addr/4,size);return true;
 };
 auto put=[&](uint32_t addr,uint32_t word){memory[addr/4]=word;};
 std::mt19937 rng(302);
 constexpr uint32_t global=4096, registry=8192, manager=16384, list=32768, heap=65536;
 for(auto shader:{W::VertexProgram,W::PixelProgram}){
    bool vs=shader==W::VertexProgram;
    auto* r=regs.data()+(vs?8:0);
    regs[36]=304;put(304,global);regs[28]=global;
    put(global+1600,registry);put(global+1608,32);
    put(global+1376,manager);put(global+1384,4096);
    r[0]=list;r[1]=16u<<16;r[4]=heap;
    W::SlotKeys keys;
    auto resolve=[&](){return keys.Resolve(shader,regs,0,read,heap,65536,0,32,2048);};
    for(int iter=0;iter<3000;iter++){
        r[2]=rng()%17;
        std::vector<uint32_t> expected;
        for(unsigned j=0;j<32;j++){
            put(registry+j*96+28,j);
            uint32_t k=rng()%128;
            put(manager+j*16+0x94,k);put(heap+k*32,1+k%2);
        }
        for(unsigned j=0;j<=r[2];j++){
            auto m=j==r[2]?0:rng()%32;
            put(list+j*16+8,m<<18);
            expected.push_back(memory[(manager+m*16+0x94)/4]*32);
        }
        std::sort(expected.begin(),expected.end());
        expected.erase(std::unique(expected.begin(),expected.end()),expected.end());
        assert(resolve() && keys.count==expected.size() && std::equal(expected.begin(),expected.end(),keys.offsets.begin()));
        assert(!keys.Resolve(shader,regs,0,read,heap+32,65536,0,32,2048));
        assert(!keys.Resolve(shader,regs,0,read,heap,65536,4,32,2048));
    }
    r[2]=17;assert(!resolve());r[2]=0;
    put(manager+0x94,2048);assert(!resolve());
    put(manager+0x94,0);put(heap,0);assert(!resolve());
    put(heap,1);assert(resolve());
    put(global+1600,0);assert(!resolve());
 }
 puts("6000 effect slot sets matched, including aliasing and material zero. Fallback checks passed.");
}
