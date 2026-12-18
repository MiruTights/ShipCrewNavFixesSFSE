#pragma once
#include "smoothing/direct-route.h"
namespace TriangleFan
{
using DirectRoute::Faces;
using DirectRoute::Verts;

/**
 * @brief Measure squared horizontal edge length or report an invalid vertex.
 *
 * @param v Mesh vertices indexed by the faces.
 * @param a First vertex index.
 * @param b Second vertex index.
 */
inline float length2(Verts v, unsigned a, unsigned b)
{
    if (a >= v.size() || b >= v.size())
        return -1;
    auto dx = v[a].x - v[b].x, dy = v[a].y - v[b].y;
    return dx * dx + dy * dy;
}

/**
 * @brief Detect a fan with different clearance conditions around the shared vertex.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param a Incident triangle index.
 * @param j Local side index from zero to two.
 * @param cap Width cap in meters.
 */
inline bool mixed(Faces f, Verts v, unsigned a, unsigned j, float cap)
{
    if (a >= f.size() || j >= 3 || !(cap > 0))
        return false;
    unsigned x = f[a].vertices[j], y = f[a].vertices[(j + 1) % 3];
    auto sq = length2(v, x, y);
    return sq > 0 && sq < cap * cap && ((v[x].flags ^ v[y].flags) & 1);
}
// The three reciprocal faces must tile a level parent without a fold or an open side.
/**
 * @brief Check a connection through an intermediate face in the fan.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param a Incident triangle index.
 * @param j Local side index from zero to two.
 * @param cap Width cap in meters.
 */
inline unsigned via(Faces f, Verts v, unsigned a, unsigned j, float cap)
{
    if (!mixed(f, v, a, j, cap) || f[a].flags != 0x2000)
        return UINT32_MAX;
    unsigned b = f[a].neighbors[j];
    if (DirectRoute::side(f, a, b) != int(j) || f[b].flags != 0x2000)
        return UINT32_MAX;
    for (unsigned k = 0; k < 3; ++k)
    {
        unsigned c = f[a].neighbors[k];
        if (j == k || c >= f.size() || c == b || c == a || f[c].flags != 0x2000 ||
            DirectRoute::side(f, a, c) != int(k))
            continue;
        int l = DirectRoute::side(f, c, b);
        if (l < 0)
            continue;
        unsigned p = f[a].vertices[(j + 1) % 3 == k ? k : j];
        bool ok = true;
        double sign = 0;
        for (auto t : {a, b, c})
        {
            auto ids = f[t].vertices;
            bool center = false;
            for (auto id : ids)
            {
                if (id >= v.size() || !(std::abs(v[id].z - v[p].z) <= .002f))
                    return UINT32_MAX;
                center |= id == p;
            }
            auto &x = v[ids[0]];
            auto &y = v[ids[1]];
            auto &z = v[ids[2]];
            double area = (y.x - x.x) * (z.y - x.y) - (z.x - x.x) * (y.y - x.y);
            if (!center || !std::isfinite(area) || std::abs(area) < 1e-7 || sign * area < 0)
                ok = false;
            sign = area;
        }
        auto wide = [&](unsigned t, unsigned s) {
            auto &r = f[t].vertices;
            return (r[s] == p || r[(s + 1) % 3] == p) && length2(v, r[s], r[(s + 1) % 3]) >= cap * cap;
        };
        if (ok && wide(a, k) && wide(c, l))
            return c;
    }
    return UINT32_MAX;
}
} // namespace TriangleFan
