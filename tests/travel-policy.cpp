#include "requests/travel-policy.h"
#include <cassert>
#include <limits>

/** @brief Minimal ship-local point used by the policy without engine dependencies. */
struct Point
{
    float x{}, y{}, z{};
    std::uint32_t origin = UINT32_MAX;
};

/** @brief Replay the lower-deck start adjustment and reject stale or ambiguous evidence. */
int main()
{
    using namespace TravelPolicy;
    const Point anchor{.0560f, 6.0869f, -5.8595f}, projected{-.1153f, 6.0829f, -5.8595f};
    assert(nearStart(anchor, projected, Point{-.120f, 6.083f, -5.859f}, 281));
    assert(!nearStart(anchor, projected, projected, 2001));
    assert(!nearStart(anchor, projected, Point{}, 281));
    assert(!nearStart(Point{}, Point{0, 0, .26f}, Point{}, 1));
    assert(!nearStart(Point{}, Point{0, 0, 0, 1}, Point{}, 1));
    assert(!nearStart(Point{}, Point{std::numeric_limits<float>::infinity()}, Point{}, 1));
    assert(nearStart(Point{}, Point{.5f}, Point{}, 2000));
    assert(!nearStart(Point{}, Point{.6f}, Point{.3f}, 100));
    Selection history{};
    assert(!history.accepted());
    history.observe(99, 0, true);
    history.observe(91, 0, false);
    history.observe(100, 99, true);
    assert(history.accepted());
    history.observe(101, 0, false);
    assert(!history.accepted());
    history.observe(102, 0, true);
    assert(!history.accepted());
}
