#pragma once
#include "physics/floor-overlap.h"
#include <map>
namespace FloorOpenings
{
using SeamWeld::Triangle;
using SeamWeld::Vertex;

/** @brief Coordinates shared with the floor overlap tests. */
using P = FloorOverlap::P;

/** @brief Index into a native mesh array. */
using Id = uint16_t;

/** @brief Boundary side with its incident face. */
struct Edge
{
    Id face, side, a, b;
};

/** @brief Closed opening bounded by candidate floor edges. */
struct Hole
{
    Edge edge[4]{};
    P center{};
    float half{};
};

/**
 * @brief Collect closed boundary loops that match the supported opening geometry.
 *
 * @param v Mesh vertices indexed by the faces.
 * @param f Mesh triangles and their neighbor links.
 */
inline std::vector<Hole> find(const std::vector<Vertex> &v, const std::vector<Triangle> &f)
{
    std::vector<Hole> holes;
    if (v.size() > 65535 || f.size() > 65535)
        return holes;
    std::vector<Edge> next(v.size());
    std::vector<unsigned> in(v.size()), out(v.size());
    for (unsigned i = 0; i < f.size(); ++i)
    {
        auto &t = f[i];
        if (t.flags & 0x28)
            continue;
        for (Id j = 0; j < 3; j++)
        {
            if (t.neighbors[j] != 65535)
                continue;
            auto a = t.vertices[j], b = t.vertices[(j + 1) % 3];
            if (a >= v.size() || b >= v.size())
                return {};
            next[a] = {Id(i), j, a, b};
            ++out[a];
            ++in[b];
        }
    }
    for (unsigned start = 0; start < v.size(); ++start)
    {
        Hole h;
        unsigned cur = start;
        bool ok = true;
        for (unsigned i = 0; i < 4; i++)
        {
            if (cur < start || (i && cur == start) || in[cur] != 1 || out[cur] != 1)
            {
                ok = false;
                break;
            }
            auto e = next[cur];
            h.edge[i] = e;
            auto &p = v[cur];
            h.center[0] += p.x * .25f;
            h.center[1] += p.y * .25f;
            h.center[2] += p.z * .25f;
            cur = e.b;
        }
        if (!ok || cur != start)
            continue;
        auto &a = v[start];
        h.half = std::abs(a.x - h.center[0]);
        if (!(h.half > .30f && h.half < 3))
            continue;
        for (auto e : h.edge)
        {
            auto &u = v[e.a];
            auto &w = v[e.b];
            auto &t = f[e.face];
            auto k = t.vertices[(e.side + 2) % 3];
            if (k >= v.size())
            {
                ok = false;
                break;
            }
            auto cross = [&](float x, float y) { return (w.x - u.x) * (y - u.y) - (w.y - u.y) * (x - u.x); };
            if (!(std::abs(std::abs(u.x - h.center[0]) - h.half) < .002 &&
                  std::abs(std::abs(u.y - h.center[1]) - h.half) < .002 && std::abs(u.z - h.center[2]) < .003 &&
                  std::min(std::abs(u.x - w.x), std::abs(u.y - w.y)) < .002 &&
                  cross(h.center[0], h.center[1]) * cross(v[k].x, v[k].y) < -.0001f))
                ok = false;
        }
        if (ok)
            holes.push_back(h);
    }
    return holes;
}

/** @brief Bounds used to reject unrelated floor geometry. */
struct Box
{
    P origin, localMin, localMax, low, high;
    bool upright = false;
};

/**
 * @brief Test a triangle against the opening footprint.
 *
 * @param h Opening whose footprint is being tested.
 * @param a First triangle vertex.
 * @param b Second triangle vertex.
 * @param c Third triangle vertex.
 */
inline bool overlaps(const Hole &h, const Vertex &a, const Vertex &b, const Vertex &c)
{
    if (std::max({a.z, b.z, c.z}) < h.center[2] - .12f || std::min({a.z, b.z, c.z}) > h.center[2] + 1.95f)
        return false;
    auto separate = [&](double x, double y) {
        if (x == 0 && y == 0)
            return false;
        auto d = [&](auto &p) { return (p.x - h.center[0]) * x + (p.y - h.center[1]) * y; };
        double limit = (h.half - .003) * (std::abs(x) + std::abs(y));
        return std::min({d(a), d(b), d(c)}) >= limit || std::max({d(a), d(b), d(c)}) <= -limit;
    };
    return !(separate(1, 0) || separate(0, 1) || separate(a.y - b.y, b.x - a.x) ||
             separate(b.y - c.y, c.x - b.x) || separate(c.y - a.y, a.x - c.x));
}

/**
 * @brief Check index capacity and overlap before filling a hole, returning ready on success.
 *
 * @param h Proposed floor opening.
 * @param v Mesh vertices indexed by the faces.
 * @param f Mesh triangles and their neighbor links.
 */
inline const char *check(const Hole &h, const std::vector<Vertex> &v, const std::vector<Triangle> &f)
{
    if (f.size() + 2 >= 65535)
        return "capacity";
    for (auto e : h.edge)
    {
        auto &t = f[e.face];
        if (t.flags || t.neighbors[e.side] != 65535 || t.extra != f[h.edge[0].face].extra ||
            std::abs(v[t.vertices[(e.side + 2) % 3]].z - h.center[2]) > .04)
            return "boundary";
    }
    for (auto &t : f)
    {
        if (t.flags & 0x28)
            continue;
        auto [a, b, c] = t.vertices;
        if (std::max({a, b, c}) >= v.size())
            return "indices";
        if (overlaps(h, v[a], v[b], v[c]))
            return "overlap";
    }
    return "ready";
}

/**
 * @brief Append fill triangles and attach their boundary neighbors.
 *
 * @param h Validated opening to fill.
 * @param[in,out] f Faces receiving the patch and updated neighbor links.
 */
inline void append(const Hole &h, std::vector<Triangle> &f)
{
    auto id = Id(f.size());
    f.reserve(f.size() + 2);
    for (unsigned j : {0u, 2u})
    {
        auto a = h.edge[j], b = h.edge[j + 1];
        auto t = f[a.face];
        t.vertices = {b.b, b.a, a.a};
        t.neighbors = {b.face, a.face, Id(id + (j == 0))};
        f[a.face].neighbors[a.side] = f[b.face].neighbors[b.side] = Id(f.size());
        f.push_back(t);
    }
}
} // namespace FloorOpenings
