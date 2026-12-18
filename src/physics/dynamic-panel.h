#pragma once
#include "physics/panel-parts.h"
#include "physics/pack-geometry.h"
namespace PanelParts
{
// Project clipped collision faces, never the render bounds or the model name.
/**
 * @brief Derive panel geometry from live collision data.
 *
 * @param mesh Decoded collision faces.
 * @param[out] output Dimensions inferred from the panel geometry.
 * @param[out] yaw Rotation inferred for the panel.
 */
inline const char *Analyze(const PackGeometry::Mesh &mesh, Profile &output, float &yaw)
{
    const auto &lo = mesh.bounds.lo;
    const auto &hi = mesh.bounds.hi;
    if (!std::isfinite(yaw) || std::abs(std::sin(2 * yaw)) > .002f)
        return "rotation";
    const bool swap = hi[0] - lo[0] > hi[1] - lo[1];
    const int across = swap ? 1 : 0;
    const float length = hi[1 - across] - lo[1 - across], depth = hi[across] - lo[across];
    if (!(length >= 2.39f && length <= 6.01f && depth > .14f && depth < .61f && std::abs(lo[2]) < .11f &&
          hi[2] > 1.9f && hi[2] < 3.3f))
        return "extent";

    /** @brief Contiguous portion of the sampled panel profile. */
    struct Strip
    {
        float start, end, nearX, farX;
    };
    std::vector<Strip> strips;
    strips.reserve(mesh.faces.size());
    for (const auto &face : mesh.faces)
    {
        Strip s{1e9f, -1e9f, 1e9f, -1e9f};
        auto include = [&](float x, float y) {
            if (swap)
            {
                const float tmp = x;
                x = y;
                y = -tmp;
            }
            s.start = std::min(s.start, y);
            s.end = std::max(s.end, y);
            s.nearX = std::min(s.nearX, x);
            s.farX = std::max(s.farX, x);
        };
        for (unsigned i = 0; i < 3; ++i)
        {
            const auto &a = face[i];
            const auto &b = face[(i + 1) % 3];
            if (a[2] >= .40f && a[2] <= 1.65f)
                include(a[0], a[1]);
            for (float z : {.40f, 1.65f})
                if (std::min(a[2], b[2]) < z && z < std::max(a[2], b[2]))
                {
                    const float t = (z - a[2]) / (b[2] - a[2]);
                    include(std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t));
                }
        }
        if (s.start <= s.end)
            strips.push_back(s);
    }
    std::sort(strips.begin(), strips.end(), [](auto &a, auto &b) { return a.start < b.start; });
    std::array<Strip, 2> bands{};
    unsigned count = 0;
    for (auto s : strips)
    {
        if (!count || s.start > bands[count - 1].end + .003f)
        {
            if (count == 2)
                return "multiple_openings";
            bands[count++] = s;
        }
        else
        {
            auto &last = bands[count - 1];
            last.end = std::max(last.end, s.end);
            last.nearX = std::min(last.nearX, s.nearX);
            last.farX = std::max(last.farX, s.farX);
        }
    }
    if (count != 2)
        return "no_opening";
    const auto &a = bands[0];
    const auto &b = bands[1];
    if (b.start - a.end < .8f || a.end - a.start < .12f || b.end - b.start < .12f || a.farX - a.nearX < .05f ||
        b.farX - b.nearX < .05f || std::abs(a.start - (swap ? -hi[0] : lo[1])) > .06f ||
        std::abs(b.end - (swap ? -lo[0] : hi[1])) > .06f)
        return "unsupported_outline";
    output = {lo[across], hi[across], a.start, a.end, b.start, b.end, a.nearX, a.farX, b.nearX, b.farX};
    if (swap)
        yaw -= 1.57079632679f;
    return "ok";
}
} // namespace PanelParts
