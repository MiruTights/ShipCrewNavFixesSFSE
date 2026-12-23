#pragma once
#include "requests/request-identity.h"

namespace TravelPolicy
{
inline constexpr std::uint64_t windowMs = 2000;

/**
 * @brief Limit pre-install drift from both the original start and the observed actor.
 * @param anchor Stored setup position, never advanced by a successful comparison.
 * @param start Live request position.
 * @param position Actor position in the same cell.
 * @param age Milliseconds since setup.
 */
template <class P> bool nearStart(const P &anchor, const P &start, const P &position, std::uint64_t age)
{
    auto withinRadius = [&](const P &p, double radius) {
        const double x = double(start.x) - p.x, y = double(start.y) - p.y, z = double(start.z) - p.z;
        return p.origin == UINT32_MAX && RequestIdentity::Finite(p) && std::abs(z) <= .25 &&
               x * x + y * y + z * z <= radius * radius;
    };
    return age <= windowMs && start.origin == UINT32_MAX && RequestIdentity::Finite(start) &&
           withinRadius(anchor, .50) && withinRadius(position, .75);
}

/** @brief Count independent setup generations without treating their derived copies as new tasks. */
struct Selection
{
    std::uint64_t latest{}, selected{};
    unsigned count{};

    /**
     * @brief Observe a registration from the actor history in any storage order.
     * @param serial Unique setup generation.
     * @param parent Parent generation, zero for original setup.
     * @param matches Whether this original is recent and matches the requested task.
     */
    void observe(std::uint64_t serial, std::uint64_t parent, bool matches)
    {
        if (!serial || parent)
            return;
        if (serial > latest)
            latest = serial;
        if (matches)
        {
            selected = serial;
            ++count;
        }
    }

    /** @brief Only the newest, unique original can vouch for a new copy. */
    bool accepted() const
    {
        return count == 1 && selected == latest;
    }
};
} // namespace TravelPolicy
