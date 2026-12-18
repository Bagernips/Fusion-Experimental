#include "graphics/shader/recompiler/compactImage.h"
#include <cassert>
#include <random>
#include <vector>
namespace C=Libs::Graphics::ShaderRecompiler::CompactImage;
int main(){
    static_assert(!C::Mode(false,32,0) && !C::Mode(true,4,0) && !C::Mode(true,16,0) && !C::Mode(true,32,1));
    static_assert(C::Dense(0) && !C::Dense(32));
    std::mt19937 gen(531);
    unsigned checks=0;
    for(uint32_t stride:{32,64,96,128,4096})for(unsigned offset=0;offset<256;offset+=4){
        auto mode=C::Mode(true,stride,offset);
        std::vector<unsigned> dense,packed;
        for(unsigned i=0;i<39;i++){
            auto pos=offset+stride*i;
            if(gen()%7==2)continue;
            dense.resize(pos/4+1); packed.resize(C::Word(pos,mode)+1);
            packed.back()=dense.back()=gen();
        }
        auto check=[&](uint32_t k){
            const auto d=k/4<dense.size()?dense[k/4]:0;
            const auto p=(k>>5)<packed.size() && (k&28)==4*(mode-C::Base)?packed[k>>5]:0;
            assert(p==d);++checks;
        };
        for(uint32_t k=0;k<4*dense.size()+32;k++)check(k);
        check(0xffffffffu);check(0x80000000u);
    }
    std::printf("%u direct and strided lookups matched\n",checks);
}
