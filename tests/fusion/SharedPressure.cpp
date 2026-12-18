#include "graphics/host_gpu/renderer/cache/pressureState.h"
#include <cassert>
#include <cstdio>
using Libs::Graphics::FusionResidency::Pressure;
int main() {
    constexpr auto GiB=Pressure::GiB;
    for (uint64_t m=1;m<=65536;m+=7) {
        auto b=m<<20;
        Pressure p{b*2,b};
        assert(p.BufferTrigger()>=GiB && p.BufferCritical()>=2*GiB);
        assert(p.BufferBudget()>=p.BufferCritical());
        assert(p.ImageTrigger()<=p.ImagePressure() && p.ImagePressure()<=b);
        p.Retire(b);assert(p.projected==b && p.observed==2*b);
        p.Retire(UINT64_MAX);assert(!p.projected && p.observed==2*b);
        Pressure next{2*b,b};
        assert(next.projected==p.observed);
    }
    std::puts("Shared pressure, credit expiry and saturation OK");
}
