#pragma once
#include <array>
#include <span>
#include <cmath>
#include <algorithm>
#include <cstdint>
namespace RouteGuard
{
/** @brief Route position in ship coordinates. */
using Point = std::array<float, 3>;

/**
 * @brief Measure separation of route points.
 *
 * @param a First route position.
 * @param b Second route position.
 */
inline float Distance(Point a, Point b)
{
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
// Only a native local splice may replace the first two knots. No missing or reordered interior knots.
/**
 * @brief Locate the remaining route relative to the actor.
 *
 * @param source Original route points.
 * @param active Currently installed route points.
 */
inline unsigned Suffix(std::span<const Point> source, std::span<const Point> active)
{
    auto n = active.size(), m = source.size();
    if (n < 4 || m < 4 || n > 256 || m > 256)
        return 0;
    unsigned tail = 0;
    while (tail < n && tail < m && Distance(active[n - 1 - tail], source[m - 1 - tail]) <= .02f)
        ++tail;
    if (tail < 3 || n - tail > 2)
        return 0;
    for (size_t i = 0; i < n - tail; ++i)
        if (!(Distance(active[i], active[i + 1]) <= 5.f))
            return 0;
    return tail;
}

/** @brief Measured advancement along a retained path. */
struct Progress
{
    float along = 0;
    std::uint64_t tick = 0;
};

/** @brief Outcome of comparing an incoming route with saved progress. */
struct Decision
{
    bool keep = false;
    const char *reason = "invalid";
    float offset = 1e9f, along = 0, remaining = 0;
    unsigned edge = 0;
    Point nearest{};
};

/**
 * @brief Check whether the existing route can safely survive a replan.
 *
 * @param path Retained route points in traversal order.
 * @param actor Current actor position.
 * @param goal Requested destination.
 * @param original Destination recorded with the retained route.
 * @param incoming Endpoint of the proposed replacement route.
 * @param[in,out] state Progress history retained between replans.
 * @param now Current monotonic tick count in milliseconds.
 * @param limit Maximum lateral distance from the retained path in meters.
 */
inline Decision Check(std::span<const Point> path, Point actor, Point goal, Point original, Point incoming,
                      Progress &state, std::uint64_t now, float limit = .48f)
{
    Decision d;
    auto fail = [&](const char *why) {
        d.reason = why;
        return d;
    };
    if (path.size() < 2 || !(Distance(goal, original) <= .015f))
        return fail("goal_changed");
    if (!(Distance(path.back(), goal) <= .24f))
        return fail("old_end");
    if (!(Distance(incoming, goal) > .5f))
        return fail("new_end_near_goal");
    float total = 0;
    for (unsigned i = 1; i < path.size(); ++i)
    {
        auto a = path[i - 1], b = path[i];
        float len = Distance(a, b);
        if (!std::isfinite(len) || len > 50)
            return fail("invalid_leg");
        if (len < .0001f)
            continue;
        float dot = 0;
        for (int j = 0; j < 3; ++j)
            dot += (actor[j] - a[j]) * (b[j] - a[j]);
        float t = std::clamp(dot / (len * len), 0.f, 1.f);
        for (int j = 0; j < 3; ++j)
            a[j] += t * (b[j] - a[j]);
        float off = Distance(actor, a);
        if (off < d.offset)
        {
            d.offset = off;
            d.nearest = a;
            d.along = total + t * len;
            d.edge = i - 1;
        }
        total += len;
    }
    d.remaining = total - d.along;
    if (!(d.offset <= limit) || !(d.remaining > .35f))
        return fail("off_path_or_done");
    if (now < state.tick || d.along + .30f < state.along)
        return fail("regressed");
    if (d.along >= state.along + .18f)
        state = {d.along, now};
    if (now - state.tick > 3000)
        return fail("stalled");
    d.keep = true;
    d.reason = "verified_remaining";
    return d;
}
} // namespace RouteGuard

namespace RouteGuard
{
// The partial endpoint is only a progress reference. Never relabel a path as complete.
/**
 * @brief Compare the useful progress of two incomplete paths.
 *
 * @param path Retained route points in traversal order.
 * @param here Current actor position.
 * @param goal Requested destination.
 * @param original Destination recorded with the retained route.
 * @param incoming Endpoint of the proposed replacement route.
 * @param[in,out] progress Progress history retained between replans.
 * @param now Current monotonic tick count in milliseconds.
 */
inline Decision Partial(std::span<const Point> path, Point here, Point goal, Point original, Point incoming,
                        Progress &progress, std::uint64_t now)
{
    Decision d{};
    if (path.size() < 6 || !(Distance(goal, original) <= .015f))
    {
        d.reason = "partial_identity";
        return d;
    }
    const auto end = path.back();
    // Prefer a route reaching the correct deck over a dead end below it.
    // Also catch a large regression after reaching the landing.
    const float left = Distance(end, goal), other = Distance(incoming, goal);
    const float dz = std::abs(incoming[2] - goal[2]);
    const bool wrongDeck = dz >= 1.5f && left <= other + dz && left < Distance(here, goal);
    const bool retreat = std::abs(here[2] - goal[2]) < .8f && other > left + 3.f && other > left * 1.5f &&
                         other >= Distance(here, goal) - 3.f;
    if (!(std::abs(end[2] - goal[2]) <= .45f && (wrongDeck || retreat)))
    {
        d.reason = "partial_not_downgrade";
        return d;
    }
    d = Check(path, here, end, end, incoming, progress, now);
    if (d.keep &&
        (d.remaining < 1.f || (d.along < .18f && now - progress.tick > 450) || now - progress.tick > 1600))
    {
        d.keep = false;
        d.reason = "partial_no_progress";
    }
    return d;
}
} // namespace RouteGuard
