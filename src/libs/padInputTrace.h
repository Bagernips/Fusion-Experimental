#pragma once

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Libs::Controller::PadInputTrace {

inline bool Enabled() {
	static const bool enabled = [] {
		const char* value = std::getenv("KYTY_FUSION_INPUT_TRACE");
		return value && std::strcmp(value, "1") == 0;
	}();
	return enabled;
}

inline long long UnixMs() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
	    std::chrono::system_clock::now().time_since_epoch()).count();
}

} // namespace Libs::Controller::PadInputTrace
