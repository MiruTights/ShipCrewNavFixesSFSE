#pragma once
#include "mesh/seam-weld.h"
#include <cmath>
#include <algorithm>
namespace SurfacePolicy
{
using P = std::array<float, 3>;
inline bool covers(P center, float half, P goal)
{
    return half > 0 && std::abs(center[2] - goal[2]) <= .04f &&
           std::max(std::abs(center[0] - goal[0]), std::abs(center[1] - goal[1])) <= half - .005f;
}
inline bool matches(const std::vector<SeamWeld::Triangle> &f, const std::vector<SeamWeld::Vertex> &v, unsigned i,
                    P c, float half)
{
    if (i >= f.size() || (f[i].flags & 0x28) || !(f[i].height >= 1.6f))
        return false;
    unsigned mask = 0;
    for (auto id : f[i].vertices)
    {
        if (id >= v.size())
            return false;
        auto a = v[id];
        if (!(std::abs(std::abs(a.x - c[0]) - half) < .01f && std::abs(std::abs(a.y - c[1]) - half) < .01f &&
              std::abs(a.z - c[2]) < .01f))
            return false;
        unsigned bit = 1u << ((a.x > c[0]) + 2 * (a.y > c[1]));
        if (mask & bit)
            return false;
        mask |= bit;
    }
    for (auto j : f[i].neighbors)
    {
        if (j >= f.size() || j == i || (f[j].flags & 0x28) ||
            std::ranges::find(f[j].neighbors, i) == f[j].neighbors.end())
            return false;
    }
    return true;
}
inline bool eligible(float gap, float dz)
{
    return gap > .25f && gap <= 3.f && std::abs(dz) <= .12f;
}
} // namespace SurfacePolicy

namespace SurfacePolicy
{
// A partial segment retains v65 rules. For a nominal success, require
// positive evidence that it ended at the engine's shifted descriptor.
inline const char *reject66(unsigned partial, bool found, bool allowFull, float gap, float toSelected,
                            float dz) noexcept
{
    if (partial > 1 || !std::isfinite(gap) || gap <= .25f)
        return "close_or_invalid";
    if (partial == 1)
        return nullptr;
    if (!allowFull)
        return "full_disabled";
    if (!found)
        return "not_full";
    if (!eligible(gap, dz) || gap <= .60f)
        return "full_tolerance";
    if (!(toSelected >= 0 && toSelected <= .05f))
        return "different_end";
    return nullptr;
}
} // namespace SurfacePolicy
