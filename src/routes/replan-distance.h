#pragma once

#include "routes/route-guard.h"
#include <string_view>
namespace Adaptive
{
using RouteGuard::Point;
struct Limit
{
    std::uint64_t last{}, first{};
    Point previous{};
    unsigned count{};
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
inline bool nearEnd(Point here, Point start, Point end, Point goal, bool risk)
{
    const auto distance = RouteGuard::Distance(here, end);
    return distance <= (risk ? 2.8f : 2.f) && RouteGuard::Distance(goal, end) > 1.f &&
           RouteGuard::Distance(here, goal) > 1.f &&
           (distance < .20f ||
            (RouteGuard::Distance(start, here) > .40f && distance + .20f < RouteGuard::Distance(start, end)));
}
} // namespace Adaptive
