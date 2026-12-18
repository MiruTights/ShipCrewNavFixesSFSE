// Diagnostic flood only. Compare connectivity at the configured width with a zero threshold. Never change
// the engine width here.
#pragma once
#include "mesh/seam-weld.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace Connectivity
{
using SeamWeld::Triangle;
using SeamWeld::Vertex;

/** @brief Reachability summary for a diagnostic mesh traversal. */
struct Flood
{
    std::vector<unsigned> nodes;
    std::vector<unsigned char> seen;
    unsigned border{}, complex{}, inactive{}, missing{}, narrow{}, bad{}, mismatch{};
};

/**
 * @brief Check whether a face can participate in the preview.
 *
 * @param t Face under consideration.
 * @param v Mesh vertices indexed by the faces.
 */
inline bool valid(const Triangle &t, std::span<const Vertex> v)
{
    if (t.flags & 0x28)
        return false;
    for (auto k : t.vertices)
        if (k >= v.size() || !std::isfinite(v[k].x) || !std::isfinite(v[k].y) || !std::isfinite(v[k].z))
            return false;
    return true;
}

/**
 * @brief Measure the length of a candidate portal.
 *
 * @param a First edge endpoint.
 * @param b Second edge endpoint.
 */
inline float distance(const Vertex &a, const Vertex &b)
{
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}

/**
 * @brief Explore connected faces under a hypothetical width limit without changing the search.
 *
 * @param v Mesh vertices indexed by the faces.
 * @param t Mesh triangles and their neighbor links.
 * @param seed Face where traversal begins.
 * @param width Minimum traversable edge width in meters.
 */
inline Flood flood(std::span<const Vertex> v, std::span<const Triangle> t, unsigned seed, float width)
{
    Flood r;
    r.seen.resize(t.size());
    if (seed >= t.size() || !valid(t[seed], v))
        return r;
    r.nodes.push_back(seed);
    r.seen[seed] = 1;
    for (size_t i = 0; i < r.nodes.size(); ++i)
    {
        const auto id = r.nodes[i];
        auto &a = t[id];
        for (unsigned k = 0; k < 3; ++k)
        {
            auto n = a.neighbors[k];
            if (a.flags & (1u << k))
            {
                ++r.complex;
                continue;
            }
            if (n == UINT16_MAX)
            {
                ++r.border;
                continue;
            }
            if (n >= t.size() || n == id)
            {
                ++r.bad;
                continue;
            }
            auto &b = t[n];
            if (!valid(b, v))
            {
                ++r.inactive;
                continue;
            }
            unsigned j = 0;
            while (j < 3 && b.neighbors[j] != id)
                ++j;
            if (j == 3)
            {
                ++r.missing;
                continue;
            }
            if (b.flags & (1u << j))
            {
                ++r.complex;
                continue;
            }
            auto &x = v[a.vertices[k]];
            auto &y = v[a.vertices[(k + 1) % 3]];
            if (distance(x, v[b.vertices[(j + 1) % 3]]) > .01f || distance(y, v[b.vertices[j]]) > .01f)
                ++r.mismatch;
            if (distance(x, y) < width)
            {
                ++r.narrow;
                continue;
            }
            if (!r.seen[n])
            {
                r.nodes.push_back(n);
                r.seen[n] = 1;
            }
        }
    }
    return r;
}
} // namespace Connectivity

namespace WidthPreview
{
/**
 * @brief Estimate the width cap needed to connect the endpoint faces in the preview.
 *
 * @param v Mesh vertices indexed by the faces.
 * @param t Mesh triangles and their neighbor links.
 * @param a Start face index.
 * @param b Destination face index.
 * @param cap Upper bound for the trial width in meters.
 */
inline float limit(std::span<const SeamWeld::Vertex> v, std::span<const SeamWeld::Triangle> t, unsigned a,
                   unsigned b, float cap)
{
    if (!(cap > .05f && cap <= 1.f) || a >= t.size() || b >= t.size() || a == b)
        return 0;
    // Largest passable whole centimetre, bounded below by 5 cm.
    int low = 5, high = int(std::ceil(cap * 100)) - 1, best = 0;
    while (low <= high)
    {
        auto mid = (low + high) / 2;
        auto r = Connectivity::flood(v, t, a, mid * .01f);
        if (r.seen[b])
        {
            best = mid;
            low = mid + 1;
        }
        else
            high = mid - 1;
    }
    return best && best * .01f < cap ? best * .01f : 0;
}
} // namespace WidthPreview
