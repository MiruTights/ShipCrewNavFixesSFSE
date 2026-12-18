// Compare vertical overlap over the shared footprint. A low obstacle beneath a floor must not cut a route
// above it.
#pragma once
#include "mesh/seam-weld.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <span>
namespace FloorOverlap
{
using P = std::array<float, 3>;
using Tri = std::array<P, 3>;
struct Entry
{
    std::array<float, 6> box;
    uint32_t key;
    std::vector<Tri> tris;
};
inline bool rotate = false;
inline unsigned stepCm = 0;
struct Match
{
    const Entry *entry{};
    double scale{};
};
inline double dot(P a, P b)
{
    return double(a[0]) * b[0] + double(a[1]) * b[1] + double(a[2]) * b[2];
}
inline P cross(P a, P b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline double det(P a, P b, P p)
{
    return double(b[0] - a[0]) * (p[1] - a[1]) - double(b[1] - a[1]) * (p[0] - a[0]);
}
// Clip actual 3D collider triangles against vertical planes of the navigation triangle.
// Retain vertical faces and both windings. Height difference is affine inside this polygon.
inline bool overlap(const Tri &floor, const Tri &shape, double &peak, double &area)
{
    auto d = det(floor[0], floor[1], floor[2]);
    if (std::abs(d) < 1.e-8)
        return false;
    std::array<P, 10> buf{}, tmp{};
    std::copy(shape.begin(), shape.end(), buf.begin());
    size_t n = 3;
    for (int i = 0; i < 3 && n; ++i)
    {
        size_t k = 0;
        auto dist = [&](P p) { return det(floor[i], floor[(i + 1) % 3], p) * (d > 0 ? 1. : -1.); };
        for (size_t j = 0; j < n; ++j)
        {
            auto a = buf[j], b = buf[(j + 1) % n];
            double u = dist(a), w = dist(b);
            if (k + 2 > tmp.size())
            {
                peak = 1.e6;
                return true;
            }
            if (u >= 0)
                tmp[k++] = a;
            if ((u < 0 && w > 0) || (u > 0 && w < 0))
            {
                for (int h = 0; h < 3; ++h)
                    tmp[k][h] = float(a[h] + (b[h] - a[h]) * u / (u - w));
                ++k;
            }
        }
        n = k;
        buf = tmp;
    }
    if (!n)
        return false;
    for (size_t j = 0; j < n; ++j)
    {
        double height = 0;
        for (int i = 0; i < 3; ++i)
            height += floor[i][2] * det(floor[(i + 1) % 3], floor[(i + 2) % 3], buf[j]) / d;
        peak = std::max(peak, double(buf[j][2]) - height);
        if (j >= 2)
            area += std::abs(det(buf[0], buf[j - 1], buf[j])) * .5;
    }
    return true;
}
struct Report
{
    double peak = -100., covered = 0;
    unsigned touched = 0, floorCount = 0;
};
inline const char *inspect(Match m, P origin, P x, P y, std::span<const SeamWeld::Vertex> vertices,
                           std::span<const SeamWeld::Triangle> faces, unsigned cm, Report &out)
{
    if (!m.entry || m.entry->tris.empty())
        return "unknown";
    if (!cm || cm > 20)
        return "limit";
    if (!(std::abs(dot(x, x) - 1) < .002 && std::abs(dot(y, y) - 1) < .002 && std::abs(dot(x, y)) < .002))
        return "basis";
    auto z = cross(x, y);
    // Only opt in for a static tilted close to horizontal. Normal walls and upright furniture keep native cuts.
    if (std::abs(z[2]) > .10f)
        return "upright";
    std::vector<Tri> world = m.entry->tris;
    P low{1.e6f, 1.e6f, 1.e6f}, high{-1.e6f, -1.e6f, -1.e6f};
    for (auto &t : world)
        for (auto &pt : t)
        {
            P p = pt;
            for (unsigned j = 0; j < 3; ++j)
            {
                float v = float(origin[j] + m.scale * (x[j] * p[0] + y[j] * p[1] + z[j] * p[2]));
                if (!(std::abs(v) < 1.e5f))
                    return "transform";
                low[j] = std::min(low[j], v);
                high[j] = std::max(high[j], v);
                pt[j] = v;
            }
        }
    if (high[2] - low[2] > .65f || high[0] - low[0] > 12 || high[1] - low[1] > 12)
        return "size";
    for (auto &f : faces)
    {
        if (f.flags & 0x28)
            continue;
        Tri tri;
        for (unsigned j = 0; j < 3; ++j)
        {
            if (f.vertices[j] >= vertices.size())
                return "indices";
            auto &v = vertices[f.vertices[j]];
            tri[j] = {v.x, v.y, v.z};
            for (float a : tri[j])
                if (!std::isfinite(a))
                    return "vertex";
        }
        auto range = [&](int j, float margin) {
            return std::max({tri[0][j], tri[1][j], tri[2][j]}) >= low[j] - margin &&
                   std::min({tri[0][j], tri[1][j], tri[2][j]}) <= high[j] + margin;
        };
        if (!range(0, 0) || !range(1, 0) || !range(2, 1.9f))
            continue;
        if (++out.floorCount > 2048)
            return "dense";
        double here = -100., area = 0;
        for (auto &t : world)
            overlap(tri, t, here, area);
        if (here <= -99.)
            continue;
        ++out.touched;
        out.covered += area;
        out.peak = std::max(out.peak, here);
    }
    if (out.touched < 2 || out.covered < .05 || out.peak < -.05)
        return "insufficient";
    if (out.peak > cm * .01)
        return "high";
    return "low";
}
} // namespace FloorOverlap
