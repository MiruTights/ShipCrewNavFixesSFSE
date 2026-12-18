#pragma once
#include <cstdint>
namespace WanderPolicy
{
/**
 * @brief Decide whether a duplicate request should wait for an outstanding result.
 *
 * @param burst Number of closely spaced requests.
 * @param age Elapsed time since submission in milliseconds.
 * @param moved2 Squared displacement since submission.
 * @param same Whether the requests represent the same movement.
 * @param installed Whether a solution has already been installed.
 */
inline bool wait(unsigned burst, std::uint64_t age, float moved2, bool same, bool installed) noexcept
{
    return same && !installed && burst >= 2 && age < 150 && moved2 >= 0 && moved2 <= 0.16f;
}

/**
 * @brief Check whether recent movement still permits the width override.
 *
 * @param age Elapsed time since submission in milliseconds.
 * @param drift2 Squared change in the projected start.
 * @param nearby2 Squared distance from actor to saved start.
 * @param owned Whether the follower owns the request.
 * @param same Whether the task identity still matches.
 * @param current Current target identifier.
 * @param target Recorded furniture target identifier.
 * @param occupied Current furniture occupancy indicator.
 */
inline bool width(std::uint64_t age, float drift2, float nearby2, bool owned, bool same, unsigned current,
                  unsigned target, unsigned occupied) noexcept
{
    return owned && same && age <= 500 && drift2 > 0 && drift2 <= 12.25f && nearby2 >= 0 && nearby2 <= 1.f &&
           current && current != UINT32_MAX && current == target && !occupied;
}
} // namespace WanderPolicy

#include "mesh/seam-weld.h"
#include <cmath>
#include <algorithm>
#include <span>
namespace RecoveryPolicy
{
/** @brief Request identity and position evidence for a mutable Wander goal. */
struct Evidence
{
    bool wander, seeded, sameStart, sameSpace, finite;
    std::uint64_t age;
    bool historical;

    /** @brief Check whether native goal selection explains the observed change. */
    constexpr bool mutableGoal() const noexcept
    {
        return wander && seeded && sameStart && sameSpace && finite && age <= (historical ? 2000u : 30000u);
    }
};

/**
 * @brief Test whether a triangle provides walkable support beneath the actor.
 *
 * @param p Actor position to support.
 * @param a First triangle vertex.
 * @param b Second triangle vertex.
 * @param c Third triangle vertex.
 */
template <class P>
bool floor(const P &p, const SeamWeld::Vertex &a, const SeamWeld::Vertex &b, const SeamWeld::Vertex &c)
{
    float x = b.x - a.x, y = b.y - a.y, u = c.x - a.x, w = c.y - a.y, det = x * w - y * u;
    if (!(std::abs(det) > 1.e-6f))
        return false;
    float s = ((p.x - a.x) * w - (p.y - a.y) * u) / det, r = ((p.y - a.y) * x - (p.x - a.x) * y) / det;
    if (!(s >= 0 && r >= 0 && s + r <= 1))
        return false;
    auto dz = p.z - (a.z + s * (b.z - a.z) + r * (c.z - a.z));
    return dz >= -.12f && dz <= .50f;
}

/**
 * @brief Recognize a Wander request whose start shifted with the actor.
 *
 * @param task Whether task identity permits Wander updates.
 * @param seeded Whether the request was seeded.
 * @param local Whether both endpoints use local coordinates.
 * @param age Elapsed time since submission in milliseconds.
 * @param startGap Distance between saved and live starts.
 * @param actorGap Distance from the actor to the live start.
 * @param destinationGap Distance from the actor to the current destination.
 */
inline bool shifted(bool task, bool seeded, bool local, std::uint64_t age, float startGap, float actorGap,
                    float destinationGap)
{
    return task && seeded && local && age <= 2000 && startGap <= 1.5f && actorGap <= 1.5f &&
           destinationGap <= 15.f;
}
using SeamWeld::Triangle;
using SeamWeld::Vertex;

/**
 * @brief Check face indices and traversal flags before evaluating support.
 *
 * @param t Face under consideration.
 * @param v Mesh vertices indexed by the faces.
 */
inline bool valid(const Triangle &t, std::span<const Vertex> v)
{
    if (t.flags & 0x28)
        return false;
    for (auto k : t.vertices)
        if (k >= v.size() || !std::isfinite(v[k].x) || !std::isfinite(v[k].y) || !std::isfinite(v[k].z))
            return false;
    return true;
}
} // namespace RecoveryPolicy
