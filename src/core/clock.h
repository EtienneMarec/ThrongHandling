#pragma once

#include <chrono>
#include <cstdint>

namespace throng {

// Monotonic clock for tick timing (QueryPerformanceCounter on MSVC, CLOCK_MONOTONIC elsewhere).
inline std::int64_t nowNs() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

} // namespace throng
