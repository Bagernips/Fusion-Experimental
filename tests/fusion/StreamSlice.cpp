#include "graphics/host_gpu/renderer/streamSlice.h"
using Libs::Graphics::FusionTemporal::ValidStreamSlice;
static_assert(ValidStreamSlice(32,240,224,272));
static_assert(!ValidStreamSlice(32,240,224,271));
static_assert(!ValidStreamSlice(UINT64_MAX-32,224,224,UINT64_MAX));
static_assert(!ValidStreamSlice(0,223,224,4096));
static_assert(!ValidStreamSlice(0,480,224,4096));
static_assert(!ValidStreamSlice(0,0,0,0));
int main(){}
