#pragma once

#include "core/clock.h"

#include <cstdint>

namespace throng {

// Starts one tick every 1/hz s, as in a game, instead of one after the other. It waits without sleeping: a sleep on Windows can last 15 ms too long,
// and in a game this thread would be busy with something else. A late tick moves the next ones: no burst to catch up. hz = 0: no wait.
class Pacer {
public:
    explicit Pacer(std::uint32_t hz) : period_(hz == 0 ? 0 : 1'000'000'000 / hz), next_(nowNs()) {}
    void wait() {
        if (period_ == 0) return;
        std::int64_t now = nowNs();
        while (now < next_) now = nowNs();
        next_ = now + period_;
    }

private:
    std::int64_t period_, next_;
};

} // namespace throng
