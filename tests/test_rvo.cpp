#include "core/rng.h"
#include "sim/avoid/rvo.h"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace throng;

TEST_CASE("rvo: time to touch matches stepping the two disks") {
    std::uint32_t wrong = 0, touching = 0;
    for (std::uint32_t test = 0; test < 3000; ++test) {
        auto draw = [&, k = 0u](float lo, float hi) mutable { return rng::uniform(lo, hi, 13, test, 0, k++); };
        const Vec2 offset{draw(-3.0f, 3.0f), draw(-3.0f, 3.0f)}, relative{draw(-2.0f, 2.0f), draw(-2.0f, 2.0f)};
        if (lengthSquared(offset) < 0.26f) continue;
        const float t = rvo::timeToTouch(offset, relative, 0.5f);
        float stepped = -1.0f;
        for (float s = 0.0f; s <= 5.0f && stepped < 0.0f; s += 0.001f) {
            if (lengthSquared(offset - relative * s) < 0.25f) stepped = s;
        }
        touching += stepped >= 0.0f;
        // A graze shorter than a step may be missed by the stepping, never the other way round.
        if (stepped >= 0.0f) wrong += std::fabs(t - stepped) > 0.003f;
        else if (t < 5.0f) wrong += lengthSquared(offset - relative * (t + 0.002f)) < 0.249f;
    }
    CHECK(touching > 200);
    CHECK(wrong == 0);
}

TEST_CASE("rvo: alone it takes the wanted velocity; it slows or turns for a collision, and keeps off the walls") {
    const orca::Body self{{0.0f, 0.0f}, {1.5f, 0.0f}, 0};
    const Vec2 wanted{1.5f, 0.0f};
    CHECK(rvo::choose(self, {}, {}, wanted, 0.5f, 1.5f, 1, 1) == wanted);

    // Someone walking away: still free.
    std::vector<orca::Body> others{{{2.0f, 0.0f}, {1.5f, 0.0f}, 1}};
    CHECK(rvo::choose(self, others, {}, wanted, 0.5f, 1.5f, 1, 1) == wanted);

    // Someone coming: another velocity, with a smaller penalty, the same for the same (seed, id, tick) only.
    others[0].velocity = {-1.5f, 0.0f};
    const Vec2 v = rvo::choose(self, others, {}, wanted, 0.5f, 1.5f, 1, 1);
    CHECK_FALSE(v == wanted);
    CHECK(rvo::penalty(self, others, wanted, 0.5f, 1.5f, v) < rvo::penalty(self, others, wanted, 0.5f, 1.5f, wanted));
    CHECK(lengthSquared(v) <= 1.5f * 1.5f * 1.0001f);
    CHECK(v == rvo::choose(self, others, {}, wanted, 0.5f, 1.5f, 1, 1));
    CHECK_FALSE(v == rvo::choose(self, others, {}, wanted, 0.5f, 1.5f, 1, 2));

    // A wall that allows no more than 0.2 m/s towards +x wins over everything else.
    const std::vector<orca::HalfPlane> walls{{{-1.0f, 0.0f}, -0.2f}};
    for (std::uint32_t tick = 0; tick < 50; ++tick)
        CHECK(rvo::choose(self, others, walls, wanted, 0.5f, 1.5f, 1, tick).x <= 0.2001f);

    // Overlapping: parting costs less than staying, staying less than closing in.
    others[0] = {{0.4f, 0.0f}, {0.0f, 0.0f}, 1};
    const orca::Body still{{0.0f, 0.0f}, {0.0f, 0.0f}, 0};
    auto cost = [&](float x) { return rvo::penalty(still, others, {0.0f, 0.0f}, 0.5f, 1.5f, {x, 0.0f}); };
    CHECK(cost(-0.2f) < cost(0.0f));
    CHECK(cost(0.0f) < cost(0.2f));
}
