#pragma once
#include "physics/obstacle-adapter.h"
#include <algorithm>
#include <cmath>
namespace StaticPanel
{
// Conservative trial for upright perimeter panels. Bounds classify, never define a cut.
inline bool Eligible(const ObstacleAdapter::Reference &r, unsigned kind, unsigned filter, unsigned flags,
                     bool embedded, const std::array<float, 3> &origin, float scale) noexcept
{
    if (r.baseType != 0x29 || (r.cellId >> 24) != 0xFF || !(r.cellFlags & 1) || kind != 1 || (filter & 127) != 1 ||
        flags != 0 || embedded || !(std::abs(scale - 1.f) < .001f))
        return false;
    for (unsigned i = 0; i < 3; ++i)
    {
        if (!std::isfinite(r.minimum[i]) || !std::isfinite(r.maximum[i]) ||
            !(std::abs(origin[i] - r.position[i]) < .01f))
            return false;
    }
    const auto &lo = r.minimum;
    const auto &hi = r.maximum;
    const float x = hi[0] - lo[0], y = hi[1] - lo[1], height = hi[2] - lo[2];
    const auto thin = x < y ? 0 : 1;
    return std::abs(r.angles[0]) < .01f && std::abs(r.angles[1]) < .01f && std::abs(lo[2]) < .15f &&
           height > 1.9f && height < 3.2f && std::min(x, y) >= .15f && std::min(x, y) <= .6f &&
           std::max(x, y) >= 2.4f && std::max(x, y) <= 6.f && lo[thin] * hi[thin] > 0;
}
} // namespace StaticPanel
