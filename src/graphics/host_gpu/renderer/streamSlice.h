#pragma once
#include <cstdint>
namespace Libs::Graphics::FusionTemporal {
// NativeStorageBuffer rounds an offset down and extends the descriptor by
// exactly that adjustment. Subtract before adding to avoid wrapping offsets.
constexpr bool ValidStreamSlice(uint64_t aligned,uint64_t range,uint64_t size,uint64_t mapped) {
    return size && size<=range && range-size<256 && aligned<=mapped && range<=mapped-aligned;
}
}
