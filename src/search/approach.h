#pragma once
#include "smoothing/corridor-feedback.h"
#include "search/ship-corridor.h"

namespace Approach
{
/** @brief Directed transition identified by smoothing feedback. */
using Portal = CorridorFeedback::Portal;

/** @brief Alternative approach selected for a rejected transition. */
struct Choice
{
    Portal avoid{};
    unsigned pivot = UINT32_MAX, entry = UINT32_MAX, join = UINT32_MAX, oldSteps = 0, newSteps = 0;
};
// Work only on a validated, single-mesh chain. Look for a shorter way around the
// same vertex immediately before a cluster of narrow edges. Never change the mesh.
/**
 * @brief Choose an approach that bypasses the rejected portion of the corridor.
 *
 * @param mesh Navigation mesh address.
 * @param path Ordered triangle indices along the corridor.
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param radius Actor radius in meters.
 * @param floor Floor elevation used to reject transitions on another deck.
 */
inline Choice Select(std::uintptr_t mesh, std::span<const unsigned> path, std::span<const SeamWeld::Triangle> f,
                     std::span<const SeamWeld::Vertex> v, float radius, float floor)
{
    if (!mesh || path.size() < 9 || path.size() > 16384 || !(radius >= .15f && radius <= .65f) ||
        !ShipCorridor::Validate(path, f, v, path.front(), path.back()))
        return {};

    /** @brief Connection explored while evaluating alternative approaches. */
    struct Link
    {
        Portal key;
        unsigned a, b;
        float width;
    };
    auto read = [&](unsigned u, unsigned j, Link &out) {
        auto &a = f[u];
        unsigned n = a.neighbors[j], x = a.vertices[j], y = a.vertices[(j + 1) % 3];
        if (n == 65535 || n >= f.size() || x >= v.size() || y >= v.size() || x == y || (a.flags & (1u << j)) ||
            (f[n].flags & 0x28))
            return false;
        if (!(std::abs(v[x].z - floor) < .25f && std::abs(v[y].z - floor) < .25f))
            return false;
        const float w = std::hypot(v[x].x - v[y].x, v[x].y - v[y].y);
        if (!std::isfinite(w) || w <= 0)
            return false;
        for (unsigned k = 0; k < 3; k++)
            if (f[n].neighbors[k] == u && f[n].vertices[k] == y && f[n].vertices[(k + 1) % 3] == x &&
                !(f[n].flags & (1u << k)))
            {
                out = {{mesh, u, j, n, k}, x, y, w};
                return true;
            }
        return false;
    };
    std::vector<Link> edges(path.size() - 1);
    for (unsigned i = 0; i < edges.size(); ++i)
    {
        auto u = path[i];
        for (unsigned j = 0; j < 3; ++j)
            if (f[u].neighbors[j] == path[i + 1] && read(u, j, edges[i]))
                break;
    }
    for (unsigned i = 4; i + 3 < edges.size(); ++i)
    {
        auto narrow = [&](unsigned s) { return edges[s].key.mesh && edges[s].width < radius; };
        if (!narrow(i) || !narrow(i + 1) || (!narrow(i + 2) && !narrow(i + 3)))
            continue;
        for (unsigned gap = 1; gap <= 6 && gap + 5 <= i; gap++)
        {
            const unsigned end = i - gap;
            for (unsigned pivot : {edges[end - 1].a, edges[end - 1].b})
            {
                unsigned base = end;
                while (base && edges[base - 1].key.mesh &&
                       (edges[base - 1].a == pivot || edges[base - 1].b == pivot))
                    --base;
                if (end - base < 5 || end - base > 12)
                    continue;
                unsigned u = path[base], prev = path[base + 1], entry = UINT32_MAX;
                for (unsigned step = 1; step < end - base; ++step)
                {
                    Link next{};
                    bool ok = false;
                    for (unsigned j = 0; j < 3; ++j)
                    {
                        if (f[u].neighbors[j] == prev || !read(u, j, next) || next.width < radius ||
                            (next.a != pivot && next.b != pivot))
                            continue;
                        ok = true;
                        break;
                    }
                    if (!ok)
                        break;
                    prev = u;
                    u = next.key.reverseTriangle;
                    if (step == 1)
                        entry = u;
                    if (u == path[end])
                    {
                        auto e = edges[end - 1].key;
                        e.pathIndex = end - 1;
                        e.reason = 4;
                        return {e, pivot, entry, u, end - base, step};
                    }
                    if (std::find(path.begin(), path.end(), u) != path.end())
                        break;
                }
            }
        }
    }
    return {};
}
} // namespace Approach
