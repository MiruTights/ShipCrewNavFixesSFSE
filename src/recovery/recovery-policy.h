#pragma once
#include <cstdint>
namespace WanderPolicy
{
inline bool wait(unsigned burst, std::uint64_t age, float moved2, bool same, bool installed) noexcept
{
    return same && !installed && burst >= 2 && age < 150 && moved2 >= 0 && moved2 <= 0.16f;
}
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
struct Evidence
{
    bool wander, seeded, sameStart, sameSpace, finite;
    std::uint64_t age;
    bool historical;
    constexpr bool mutableGoal() const noexcept
    {
        return wander && seeded && sameStart && sameSpace && finite && age <= (historical ? 2000u : 30000u);
    }
};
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
inline bool shifted(bool task, bool seeded, bool local, std::uint64_t age, float startGap, float actorGap,
                    float destinationGap)
{
    return task && seeded && local && age <= 2000 && startGap <= 1.5f && actorGap <= 1.5f &&
           destinationGap <= 15.f;
}
using SeamWeld::Triangle;
using SeamWeld::Vertex;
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
