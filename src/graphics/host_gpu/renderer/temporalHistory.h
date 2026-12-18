#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace Libs::Graphics::FusionTemporal {

// Validation only. Does not encode DLSS/FSR parameters or decide guest execution.
// No predicted jitter is exported. The pattern only *rejects* inconsistent inputs.
struct HistoryInput {
    uint64_t request{}, history{}, history_bytes{};
    uint32_t width{}, height{}, out_width{}, out_height{};
    float output_x{}, output_y{}, inverse_output_x{}, inverse_output_y{};
    float input_x{}, input_y{}, inverse_input_x{}, inverse_input_y{};
    float scale{}, weight{}, offset_x{}, offset_y{}, scale_copy{}, inverse_scale{};
};

struct HistoryCheck {
    const char* reason;
    uint32_t age;
    unsigned consecutive;
    bool continuous;
};

class ShadowHistory {
    HistoryInput prior{};
    uint32_t age = 0;
    unsigned streak = 0;

    static bool Unit(double value) {
        return std::abs(value - 1.0) <= 0.000002;
    }
    static bool Axis(uint32_t extent, float dimension, float inverse) {
        return extent > 0 && extent <= 16384 && float(extent) == dimension &&
               Unit(double(extent) * inverse);
    }
    static bool OffsetMatches(const HistoryInput& in, uint32_t n) {
        // Measured in sixty-fourths of an input pixel. The first dispatch
        // after a cut has variable phase. It can never qualify for reuse.
        constexpr std::array<std::array<int,2>,8> cycle{{
            {28,-28}, {12,28}, {-28,-4}, {4,-12}, {-20,20}, {-12,-20}, {20,4}, {-4,12}
        }};
        if (n == 1) return std::abs(in.offset_x) <= 0.5f && std::abs(in.offset_y) <= 0.5f;
        const auto expected = n == 2 ? std::array{10,2} :
                              n == 3 ? std::array{-3,9} : cycle[(n-4) % cycle.size()];
        return std::abs(in.offset_x*64 - expected[0]) <= 0.0001f &&
               std::abs(in.offset_y*64 - expected[1]) <= 0.0001f;
    }
public:
    HistoryCheck Clear(const char* reason) {
        prior = {};
        age = streak = 0;
        return {reason, 0, 0, false};
    }
    HistoryCheck Observe(const HistoryInput& in) {
        if (!in.history || !in.history_bytes || in.history > UINT64_MAX-in.history_bytes)
            return Clear("history");
        if (!Axis(in.out_width,in.output_x,in.inverse_output_x) ||
            !Axis(in.out_height,in.output_y,in.inverse_output_y) ||
            !Axis(in.width,in.input_x,in.inverse_input_x) ||
            !Axis(in.height,in.input_y,in.inverse_input_y) ||
            in.width >= in.out_width || in.height >= in.out_height)
            return Clear("dimensions");
        if (!(in.scale > 0) || in.scale_copy != in.scale || !Unit(double(in.scale)*in.inverse_scale))
            return Clear("scale");
        if (!(in.weight >= 1.0f/65536 && in.weight <= 1)) return Clear("weight");
        const auto n = static_cast<uint32_t>(0.5 + 1.0/double(in.weight));
        if (!Unit(double(n)*in.weight)) return Clear("weight");
        if (!OffsetMatches(in,n)) return Clear("offset");

        // Check age before request because the game can issue age 1 and 2 at
        // the same flip. A duplicate is observed, never reused.
        const char* reset = nullptr;
        if (n == 1) reset = "age_one";
        else if (age == 0) reset = "start";
        else if (prior.history != in.history || prior.history_bytes != in.history_bytes ||
                 prior.width != in.width || prior.height != in.height ||
                 prior.out_width != in.out_width || prior.out_height != in.out_height)
            reset = "changed";
        else if (age+1 != n) reset = "age_gap";
        else if (in.request == prior.request) reset = "duplicate";
        else if (in.request <= prior.request || in.request-prior.request != 1) reset = "request_gap";
        age = n;
        prior = in;
        if (reset || n < 4) {
            streak = 0;
            return {reset ? reset : "ramp", n, 0, false};
        }
        if (streak < 8) ++streak;
        return {streak == 8 ? "cycle" : "observing", n, streak, streak == 8};
    }
};

} // namespace Libs::Graphics::FusionTemporal
