#include "graphics/host_gpu/renderer/temporalHistory.h"

#include <cassert>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace Libs::Graphics::FusionTemporal;

static HistoryInput Sample(unsigned n) {
    constexpr int cycle[8][2] = {{28,-28},{12,28},{-28,-4},{4,-12},{-20,20},{-12,-20},{20,4},{-4,12}};
    HistoryInput s{n, 0x10000, 0x4000, 1280,720,1920,1080,
                   1920,1080,1.f/1920,1.f/1080,1280,720,1.f/1280,1.f/720,
                   50,1.f/n,0,0,50,1.f/50};
    if (n == 2) { s.offset_x = 10.f/64; s.offset_y = 2.f/64; }
    if (n == 3) { s.offset_x = -3.f/64; s.offset_y = 9.f/64; }
    if (n >= 4) {
        s.offset_x = cycle[(n-4)%8][0] / 64.f;
        s.offset_y = cycle[(n-4)%8][1] / 64.f;
    }
    return s;
}

static void Verify() {
    const auto tracked = [] {
        ShadowHistory state;
        for (unsigned n = 1; n <= 35; ++n) {
            const auto verdict = state.Observe(Sample(n));
            assert(verdict.continuous == (n >= 11) && verdict.age == n);
        }
        return state;
    };
    auto fail = [&](HistoryInput sample, const char* why) {
        auto state = tracked();
        const auto v = state.Observe(sample);
        assert(!v.continuous && std::string(v.reason) == why);
        assert(!state.Observe(Sample(37)).continuous);
    };
    fail(Sample(1),"age_one");
    fail(Sample(37),"age_gap");
    auto s = Sample(36); s.request = 35; fail(s,"duplicate");
    s = Sample(36); s.request = 37; fail(s,"request_gap");
    s = Sample(36); s.inverse_input_y = 0; fail(s,"dimensions");
    s = Sample(36); s.history = 0; fail(s,"history");
    s = Sample(36); s.history = UINT64_MAX; fail(s,"history");
    s = Sample(36); s.history += 64; fail(s,"changed");
    s = Sample(36); s.offset_x = std::numeric_limits<float>::quiet_NaN(); fail(s,"offset");
    s = Sample(36); s.offset_y = 0; fail(s,"offset");
    s = Sample(36); s.inverse_scale *= 2; fail(s,"scale");
    s = Sample(36); s.weight = 1.f / 35.5f; fail(s,"weight");
    s = Sample(36); s.weight = 0; fail(s,"weight");
    s = Sample(36); s.weight = std::numeric_limits<float>::quiet_NaN(); fail(s,"weight");
    s = Sample(36); s.input_x = s.width = 1024; s.inverse_input_x = 1.f/1024; fail(s,"changed");
    std::cout << "phase, reset and corruption checks passed\n";
}

// Coordinates alone contain no addresses. Replaying with a constant sentinel
// isolates the scalar checks. Runtime layout and identity checks stay separate.
static int Replay(const char* path) {
    std::ifstream file(path);
    std::string line;
    if (!std::getline(file,line) ||
        !line.starts_with("steady_ns,requests,submit,seq,status,width,height,out_w,out_h,descriptor_bytes,"
                          "c20,c21,c22,c23,c24,c25,c26,c27,c40,c41,c42,c43,c46,c47,c49,c50")) return 1;
    ShadowHistory state;
    std::map<std::string,unsigned> results;
    unsigned count = 0;
    while (std::getline(file,line)) {
        std::istringstream stream(line);
        std::vector<std::string> fields;
        std::string value;
        while (std::getline(stream,value,',')) fields.push_back(value);
        if (fields.size() < 5) return 2;
        ++count;
        if (fields[4] != "sample") {
            ++results[state.Clear("unavailable").reason];
            continue;
        }
        if (fields.size() < 26) return 2;
        const auto c = [&](int i) { return std::stof(fields[i]); };
        const auto u = [&](int i) { return static_cast<uint32_t>(std::stoul(fields[i])); };
        HistoryInput sample{std::stoull(fields[1]),0x10000,0x4000,
                            u(5),u(6),u(7),u(8),c(10),c(11),c(12),c(13),c(14),c(15),c(16),c(17),
                            c(20),c(21),c(22),c(23),c(24),c(25)};
        ++results[state.Observe(sample).reason];
    }
    std::cout << "scalar-only replay, fixed history sentinel, samples " << count << '\n';
    for (const auto& [key,n] : results) std::cout << key << " " << n << '\n';
    return count ? 0 : 3;
}

int main(int argc,char** argv) {
    Verify();
    return argc == 2 ? Replay(argv[1]) : 0;
}
