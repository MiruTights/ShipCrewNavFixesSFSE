#pragma once

#include "routes/route-guard.h"
#include <string_view>
namespace Adaptive
{
using RouteGuard::Point;

/** @brief Timing and endpoint history for repeated replans. */
struct Limit
{
    std::uint64_t last{}, first{};
    Point previous{};
    unsigned count{};

    /**
     * @brief Rate limit retries toward the same endpoint.
     *
     * @param now Current monotonic tick count in milliseconds.
     * @param end Endpoint used to group repeated attempts.
     */
    bool allow(std::uint64_t now, Point end)
    {
        if (count && (now < last || now - last < 3000 ||
                      (now - last < 12000 && RouteGuard::Distance(previous, end) < .55f)))
            return false;
        if (!count || now - first >= 20000)
        {
            first = now;
            count = 0;
        }
        if (count >= 3)
            return false;
        ++count;
        last = now;
        previous = end;
        return true;
    }
};

/**
 * @brief Check whether the actor is close enough to the partial endpoint to replan.
 *
 * @param here Current actor position.
 * @param start Start of the installed path.
 * @param end End of the available path.
 * @param goal Requested destination.
 * @param risk Whether the endpoint requires the risk-specific distance check.
 */
inline bool nearEnd(Point here, Point start, Point end, Point goal, bool risk)
{
    const auto distance = RouteGuard::Distance(here, end);
    return distance <= (risk ? 2.8f : 2.f) && RouteGuard::Distance(goal, end) > 1.f &&
           RouteGuard::Distance(here, goal) > 1.f &&
           (distance < .20f ||
            (RouteGuard::Distance(start, here) > .40f && distance + .20f < RouteGuard::Distance(start, end)));
}
} // namespace Adaptive
