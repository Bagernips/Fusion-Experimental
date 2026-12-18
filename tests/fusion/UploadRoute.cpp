#include "graphics/host_gpu/renderer/cache/uploadRoute.h"
#include <cassert>
#include <cstdio>
#include <random>
using namespace Libs::Graphics::UploadRoute;
int main() {
    static_assert(Fits(64*MiB,32*MiB,16*MiB,256));
    static_assert(!Fits(64*MiB,32*MiB+1,16*MiB,256));
    static_assert(!Fits(64*MiB,32*MiB,0,16));
    static_assert(!Fits(UINT64_MAX,UINT64_MAX-Reserve,1,UINT64_MAX));
    static_assert(!Fits(64*MiB,0,16*MiB+1,1));
    std::mt19937_64 gen(720);
    for(int n=0;n<100000;++n){
        auto start=gen()%(70*MiB),size=gen()%(20*MiB),a=1+gen()%4096;
        auto aligned=(start+a-1)/a*a;
        assert(Fits(64*MiB,start,size,a)==(size>0 && size<=16*MiB && aligned+size+Reserve<=64*MiB));
    }
    for(int i=0;i<16;++i) {
        bool enabled=i&1,staging=i&2,tail=i&4,wait=i&8;
        int tried=0;
        auto map=[&](bool hit,int slot){tried|=slot;return std::pair{hit,slot};};
        auto [path,result]=Select(enabled,[&]{return map(staging,1);},[&]{return map(tail,2);},[&]{return map(wait,4);});
        if (!enabled)assert(tried==4 && path==Path::Wait && result.first==wait);
        else if(staging)assert(tried==1 && path==Path::Staging && result.first);
        else if(tail)assert(tried==3 && path==Path::Tail && result.first);
        else assert(tried==7 && path==Path::Wait && result.first==wait);
    }
    std::puts("PASS 100000 guarded tail layouts, overflow limits and all 16 route combinations");
}
