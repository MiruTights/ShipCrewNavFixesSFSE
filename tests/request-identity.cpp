#include "requests/request-identity.h"
#include <cassert>
#include <limits>
#include <iostream>
/** @brief Minimal location used to exercise request identity checks. */
struct Point
{
    float x, y, z;
    unsigned origin;
};
using namespace RequestIdentity;

/** @brief Check request matching under changed coordinates and ownership. */
int main()
{
    const Point created{-8.249735F, 4.148728F, 1.1407654F, UINT32_MAX};
    const Point moved{-4.691644F, 4.504932F, 1.1477016F, UINT32_MAX};
    const Point goal{-4.4947615F, 4.893697F, -5.8594766F, UINT32_MAX};
    const Ownership owned{true, true, true, true};
    const auto type = std::uintptr_t(0x4C1AB58);
    // Recorded request 5: native updates its start 9 seconds after creation; the old memcmp rejected it.
    assert(!Same(created, moved));
    assert(Check(created, goal, moved, goal, type, type, 9000, owned) == Match::owned_update);
    assert(Check(created, goal, moved, goal, type, type, 9000, {}) == Match::not_owned);
    assert(Check(created, goal, created, goal, type, type, 9000, {}) == Match::exact);
    // Active ownership protects a still-live request beyond the old 30-second request timeout.
    assert(Check(created, goal, moved, goal, type, type, 92000, owned) == Match::owned_update);
    assert(Check(created, goal, created, goal, type, type, 92000, {}) == Match::not_owned);
    for (unsigned missing = 0; missing < 4; ++missing)
    {
        auto bad = owned;
        if (missing == 0)
            bad.shipLocal = false;
        if (missing == 1)
            bad.held = false;
        if (missing == 2)
            bad.actor = false;
        if (missing == 3)
            bad.cell = false;
        assert(Check(created, goal, moved, goal, type, type, 9000, bad) == Match::not_owned);
    }
    auto other = goal;
    other.x += .01F;
    assert(Check(created, goal, moved, other, type, type, 9000, owned) == Match::changed_goal);
    assert(Check(created, goal, moved, goal, type, 0x4C1BA40, 9000, owned) == Match::changed_type);
    auto rebased = moved;
    rebased.origin = 0;
    assert(Check(created, goal, rebased, goal, type, type, 9000, owned) == Match::changed_space);
    auto invalid = moved;
    invalid.z = std::numeric_limits<float>::quiet_NaN();
    assert(Check(created, goal, invalid, goal, type, type, 9000, owned) == Match::invalid_point);
    // A verified child can have a fresh start while retaining exactly the same native type and goal.
    assert(Check(moved, goal, moved, goal, type, type, 0, {}) == Match::exact);
    assert(Check(moved, goal, moved, other, type, type, 0, {}) == Match::changed_goal);
    std::cout << "PASS: recorded mutable request remains scoped under verified ownership; old timeout handled "
                 "only while owned; changed goal/type/origin, invalid points, released request, wrong actor/cell "
                 "and non-ship request rejected; same-goal child identity guarded\n";
}
