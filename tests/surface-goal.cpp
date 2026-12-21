#include "smoothing/surface-goal.h"
#include <cassert>
#include <limits>
#include <cstdio>
/** @brief Check publication of corrected goals on supported surfaces. */
int main()
{
    using SurfacePolicy::reject66;
    // Recorded v65 endpoints. Only the publication policy is under test.
    auto distance = [](float x, float y, float z) { return std::hypot(x, y, z); };
    auto gap = distance(8.206765f - 8.162705f, 10.291577f - 12.3772135f, -5.8594747f + 5.8712244f);
    assert(!reject66(0, true, true, gap, .000001f, .01175f)); // 2513
    assert(reject66(0, true, false, gap, .000001f, .01175f));
    assert(!reject66(1, false, false, 2.030733f, 0, 0)); // 540
    assert(!reject66(1, false, true, .26f, .2f, 0));
    assert(reject66(0, true, true, .00001f, 2, 0)); // 2343
    assert(reject66(0, true, true, .60f, 0, 0));
    assert(reject66(0, true, true, 2, .051f, 0));
    assert(reject66(0, true, true, 2, 0, .13f));
    assert(reject66(0, true, true, 3.01f, 0, 0));
    assert(reject66(0, false, true, 2, 0, 0));
    assert(reject66(2, true, true, 2, 0, 0));
    assert(reject66(1, true, true, .25f, 0, 0));
    assert(reject66(0, true, true, 2, std::numeric_limits<float>::quiet_NaN(), 0));
    assert(reject66(1, true, true, std::numeric_limits<float>::infinity(), 0, 0));
    // A displaced start may produce a complete route that doubles back across the room.
    using SurfacePolicy::improvesStart;
    assert(improvesStart(6.7f, 2.2f, .1f, .01f));
    assert(!improvesStart(2.5f, 2.25f, .1f, .01f));
    assert(!improvesStart(6.7f, 2.2f, .26f, .01f));
    assert(!improvesStart(6.7f, 2.2f, .1f, .13f));
    assert(!improvesStart(6.7f, std::numeric_limits<float>::quiet_NaN(), .1f, .01f));
    assert(!improvesStart(std::numeric_limits<float>::infinity(), 2.2f, .1f, .01f));
    puts("Surface publication: 14 goal and 6 start checks OK");
}
