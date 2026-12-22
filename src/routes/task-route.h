#pragma once
#include "routes/route-guard.h"

namespace TaskRoute
{
using RouteGuard::Point;

/** @brief Identity of the movement task that owns a route. */
struct Key
{
    std::uintptr_t actor{}, package{}, type{};
    unsigned form{}, cell{}, ship{}, packageId{}, target{};
    int procedure{-1};
    bool once{};
    Point goal{};
#if defined(CREW_DEV) || defined(CREW_PROBE)
    // Preserve the failed read stage even when registration predates the first replan.
    const char *capture{"unset"};
#endif

    /**
     * @brief Compare task fields relevant to route inheritance.
     *
     * @param b Task identity to compare with this key.
     */
    bool matches(const Key &b) const
    {
        return actor && actor == b.actor && form && form == b.form && cell && cell == b.cell && ship &&
               ship == b.ship && type && type == b.type && package && package == b.package && packageId &&
               packageId == b.packageId && target == b.target && procedure == b.procedure && once == b.once &&
               RouteGuard::Distance(goal, b.goal) <= .015f;
    }

    /**
     * @brief Compare tasks only for preserving an already installed route.
     * @param b Other captured task, with its original package and goal.
     * @param relax Allow a change between two known procedure indices.
     * @return False for missing ownership, package changes or different targets.
     */
    bool permitsRetention(const Key &b, bool relax) const
    {
        if (!relax || procedure == b.procedure)
            return matches(b);
        if (procedure < 0 || b.procedure < 0)
            return false;
        Key sameProcedure = b;
        sameProcedure.procedure = procedure;
        return matches(sameProcedure);
    }
};
// A new native solution can prepend local knots. Do not trust the goal alone.
// Require the entire tail in order and keep the local connector close to its source.
/**
 * @brief Count matching tail points while checking the local connector to the saved path.
 *
 * @param source Saved route points.
 * @param live Live path including any new local connector.
 */
inline unsigned Match(std::span<const Point> source, std::span<const Point> live)
{
    if (source.size() < 2 || live.size() < 2)
        return 0;
    unsigned tail = 0;
    while (tail < source.size() && tail < live.size() &&
           RouteGuard::Distance(source[source.size() - 1 - tail], live[live.size() - 1 - tail]) <= .02f)
        ++tail;
    if (tail == live.size() && tail == source.size())
        return tail;
    if (tail < 3 || live.size() - tail > 2)
        return 0;
    for (size_t i = 0; i < live.size() - tail; ++i)
    {
        if (!(RouteGuard::Distance(live[i], live[i + 1]) <= 5.f))
            return 0;
        float best = 1e9f;
        size_t end = source.size() - tail;
        for (size_t j = end > 2 ? end - 2 : 0; j <= end; ++j)
            best = std::min(best, RouteGuard::Distance(source[j], live[i]));
        if (best > .48f)
            return 0;
    }
    return tail;
}

/**
 * @brief Evaluate whether the task permits reusing route state.
 *
 * @param source Saved route points.
 * @param active Currently installed route points.
 * @param here Current actor position.
 * @param goal Requested destination.
 * @param incoming Endpoint of the proposed replacement route.
 * @param[in,out] progress Progress history retained between replans.
 * @param now Current monotonic tick count in milliseconds.
 * @param limit Maximum permitted offset from the retained path in meters.
 */
inline RouteGuard::Decision evaluate(std::span<const Point> source, std::span<const Point> active, Point here,
                                     Point goal, Point incoming, RouteGuard::Progress &progress, std::uint64_t now,
                                     float limit = .48f)
{
    auto next = progress;
    auto check = RouteGuard::Check(source, here, goal, goal, incoming, next, now, limit);
    if (!check.keep)
        return check;
    RouteGuard::Progress current{0, now};
    auto live = RouteGuard::Check(active, here, goal, goal, incoming, current, now, limit);
    if (!live.keep)
    {
        check.keep = false;
        check.reason = "live_off_route";
        return check;
    }
    if (!Match(source, active))
    {
        check.keep = false;
        check.reason = "tail_changed";
        return check;
    }
    progress = next;
    return check;
}
} // namespace TaskRoute
