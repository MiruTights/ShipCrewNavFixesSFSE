#pragma once
#include "mesh/seam-weld.h"
namespace BoundaryCheck
{
/** @brief Counts of transition conditions along a corridor boundary. */
struct Counts
{
    unsigned open{}, occupied{}, inactive{}, height{}, complex{};
    bool valid{};
};

/**
 * @brief Classify boundary edges that can limit movement between faces.
 *
 * @param faces Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param face Incident triangle index.
 * @param side Local side index from zero to two.
 * @param report Callback receiving boundary observations.
 */
template <class Report>
Counts inspect(std::span<const SeamWeld::Triangle> faces, std::span<const SeamWeld::Vertex> v, unsigned face,
               unsigned side, Report report)
{
    Counts r{};
    if (face >= faces.size() || side >= 3)
        return r;
    auto &f = faces[face];
    for (auto id : f.vertices)
        if (id >= v.size())
            return r;
    auto &a = v[f.vertices[side]], &b = v[f.vertices[(side + 1) % 3]];
    float dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
    if (!(len > .003f))
        return r;
    dx /= len;
    dy /= len;
    auto offset = [&](auto &p) { return (p.y - a.y) * dx - (p.x - a.x) * dy; };
    auto along = [&](auto &p) { return (p.x - a.x) * dx + (p.y - a.y) * dy; };
    float origin = offset(v[f.vertices[(side + 2) % 3]]);
    if (!(std::abs(origin) > .00001f))
        return r;
    r.valid = true;
    for (unsigned j = 0; j < faces.size(); ++j)
    {
        if (j == face)
            continue;
        auto &g = faces[j];
        if (g.vertices[0] >= v.size() || g.vertices[1] >= v.size() || g.vertices[2] >= v.size())
            continue;
        for (unsigned k = 0; k < 3; ++k)
        {
            auto &x = v[g.vertices[k]], &y = v[g.vertices[(k + 1) % 3]];
            if (!(std::abs(offset(x)) <= .02f && std::abs(offset(y)) <= .02f &&
                  origin * offset(v[g.vertices[(k + 2) % 3]]) < 0))
                continue;
            float u = along(x), w = along(y), lo = std::max(0.f, std::min(u, w)),
                  hi = std::min(len, std::max(u, w));
            if (!(hi - lo > .003f))
                continue;
            auto dz = [&](float t) {
                return std::abs(std::lerp(x.z, y.z, (t - u) / (w - u)) - std::lerp(a.z, b.z, t / len));
            };
            float gap = std::max(dz(lo), dz(hi));
            if (!(gap <= .05f))
            {
                ++r.height;
                continue;
            }
            if (g.flags & 0x28)
                ++r.inactive;
            else if (g.flags & (1u << k))
                ++r.complex;
            else if (g.neighbors[k] == 65535)
                ++r.open;
            else
                ++r.occupied;
            report(j, k, g.flags, g.neighbors[k], lo, hi, gap,
                   g.vertices[k] == f.vertices[(side + 1) % 3] && g.vertices[(k + 1) % 3] == f.vertices[side]);
        }
    }
    return r;
}
} // namespace BoundaryCheck
