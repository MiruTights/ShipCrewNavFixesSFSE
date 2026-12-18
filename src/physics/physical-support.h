#pragma once
#include "physics/havok-transform.h"
namespace PhysicalSupport
{
inline bool enabled = false;

/** @brief Resolve the player reference used to locate the physics world. */
uintptr_t player() noexcept;

/**
 * @brief Capture a reference for later physics queries.
 *
 * @param actor Actor used to locate the active physics world.
 */
void sample(uintptr_t actor) noexcept;

/** @brief Sample position in ship coordinates. */
using P = FloorOverlap::P;

/** @brief Coverage and clearance samples over a possible floor opening. */
struct Grid
{
    unsigned hits = 0;
    double zMin = 1e6, zMax = -1e6;
};
// Vertical segment intersections on COPIED triangles. No native world calls.
/**
 * @brief Measure support coverage and the height range of samples across a floor opening.
 *
 * @param faces Collision triangles in ship space.
 * @param center Center of the support grid.
 * @param half Half extent of the sampled region.
 */
inline Grid grid(const std::vector<FloorOverlap::Tri> &faces, P center, float half)
{
    Grid out;
    for (int i = -2; i <= 2; i++)
        for (int j = -2; j <= 2; j++)
        {
            double x = center[0] + i * .44 * half, y = center[1] + j * .44 * half, z = -1e6;
            for (const auto &t : faces)
            {
                auto [a, b, c] = t;
                double dx = b[0] - a[0], dy = b[1] - a[1], ex = c[0] - a[0], ey = c[1] - a[1];
                double d = dx * ey - dy * ex;
                if (!(std::abs(d) > 1e-9))
                    continue;
                double u = ((x - a[0]) * ey - (y - a[1]) * ex) / d, v = (dx * (y - a[1]) - dy * (x - a[0])) / d;
                if (u < -1e-6 || v < -1e-6 || u + v > 1.000001)
                    continue;
                double h = a[2] + u * (b[2] - a[2]) + v * (c[2] - a[2]) - center[2];
                if (std::abs(h) <= .35)
                    z = std::max(z, h);
            }
            if (z > -1e6)
            {
                ++out.hits;
                out.zMin = std::min(out.zMin, z);
                out.zMax = std::max(out.zMax, z);
            }
        }
    return out;
}

// Convex upper-face hypothesis. Only use bounded point sequences. No navigation
// decisions depend on the candidate layout or the result of this test.
/**
 * @brief Sample a transformed convex shape across the proposed floor.
 *
 * @param points Convex hull vertices.
 * @param radius Convex shape radius.
 * @param m Shape transform.
 * @param center Center of the support grid.
 * @param half Half extent of the sampled region.
 */
inline Grid convex(std::span<const P> points, float radius, const HavokTransform::Matrix &m, P center, float half)
{
    if (points.size() < 6 || points.size() > 256 || !(radius >= 0 && radius <= .04f) ||
        !HavokTransform::valid(m) || !(m[10] > .99999f) || !(half > 0))
        return {};
    double top = -1e6;
    for (auto p : points)
    {
        for (float x : p)
            if (!(std::abs(x) < 8))
                return {};
        top = std::max(top, double(p[2]));
    }
    std::vector<P> face;
    for (auto p : points)
        if (p[2] >= top - .001)
            face.push_back({m[12] + m[15] * (p[0] * m[0] + p[1] * m[4]),
                            m[13] + m[15] * (p[0] * m[1] + p[1] * m[5]), float(m[14] + m[15] * (top + radius))});
    if (face.size() < 4)
        return {};
    std::sort(face.begin(), face.end());
    std::vector<P> hull;
    auto append = [&](P p, size_t start) {
        while (hull.size() >= start + 2)
        {
            auto a = hull[hull.size() - 2], b = hull.back();
            if ((b[0] - a[0]) * (p[1] - a[1]) > (b[1] - a[1]) * (p[0] - a[0]))
                break;
            hull.pop_back();
        }
        hull.push_back(p);
    };
    for (auto p : face)
        append(p, 0);
    auto split = hull.size() - 1;
    for (size_t i = face.size() - 1; i > 0; i--)
        append(face[i - 1], split);
    std::vector<FloorOverlap::Tri> fan;
    for (size_t i = 2; i + 1 < hull.size(); i++)
        fan.push_back({hull[0], hull[i - 1], hull[i]});
    return grid(fan, center, half);
}
} // namespace PhysicalSupport
