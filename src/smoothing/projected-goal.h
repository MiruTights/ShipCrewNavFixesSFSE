#pragma once
#include "smoothing/direct-route.h"
#include <cmath>
namespace ProjectedGoal
{
using DirectRoute::Faces;
using DirectRoute::Verts;

/** @brief Position used by projected goal checks. */
using Pos = std::array<float, 3>;

/**
 * @brief Check whether the current result qualifies for projection correction.
 *
 * @param requested Requested destination.
 * @param selected Position selected by native projection.
 * @param face Face selected for the goal.
 * @param tail Last face in the chain.
 * @param task Whether the task is eligible for correction.
 * @param live Whether the request remains current.
 */
inline const char *eligible(Pos requested, Pos selected, unsigned face, unsigned tail, bool task, bool live)
{
    if (!task)
        return "task";
    if (!live)
        return "request";
    if (face == 65535 || face != tail)
        return "terminal_face";
    if (!(std::abs(requested[2] - selected[2]) <= .25f))
        return "deck";
    if (!(std::hypot(requested[0] - selected[0], requested[1] - selected[1]) <= 2.5f))
        return "distance";
    return nullptr;
}
// Only for checking the native projection and measuring the unplanned tail.
// Never append a straight segment or declare the last metres collision-free.
/**
 * @brief Evaluate a candidate surface near the intended goal.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param i Candidate face index.
 * @param p Position projected onto the candidate.
 * @param pad Allowed geometric tolerance.
 */
inline bool surface(Faces f, Verts v, unsigned i, Pos p, float pad)
{
    if (i >= f.size() || (f[i].flags & 0x28))
        return false;
    for (auto id : f[i].vertices)
        if (id >= v.size())
            return false;
    auto &a = v[f[i].vertices[0]], &b = v[f[i].vertices[1]], &c = v[f[i].vertices[2]];
    auto side = [](auto &u, auto &w, float x, float y) {
        return (w.x - u.x) * (y - u.y) - (w.y - u.y) * (x - u.x);
    };
    float det = side(a, b, c.x, c.y);
    if (!(std::abs(det) > 1.e-7f))
        return false;
    float x = side(b, c, p[0], p[1]) / det, y = side(c, a, p[0], p[1]) / det, z = 1 - x - y;
    if (!(std::abs(x * a.z + y * b.z + z * c.z - p[2]) <= .12f))
        return false;
    if (x >= 0 && y >= 0 && z >= 0)
        return true;
    for (int j = 0; j < 3; ++j)
    {
        auto &u = v[f[i].vertices[j]], &w = v[f[i].vertices[(j + 1) % 3]];
        float dx = w.x - u.x, dy = w.y - u.y;
        float t = std::clamp(((p[0] - u.x) * dx + (p[1] - u.y) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
        if (std::hypot(p[0] - u.x - t * dx, p[1] - u.y - t * dy) <= pad)
            return true;
    }
    return false;
}
// Vertical ray at the exact requested XY, independent of the permitted tail height.
/** @brief Walkable surfaces found along the goal's vertical axis. */
struct Column
{
    int face = -1;
    float dz = 0;
    unsigned layers = 0;
};

/**
 * @brief Inspect faces above and below the requested location.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param goal Requested position defining the vertical query.
 */
inline Column column(Faces f, Verts v, Pos goal)
{
    Column r;
    for (unsigned i = 0; i < f.size(); ++i)
    {
        auto &t = f[i];
        if (t.flags & 0x28)
            continue;
        bool valid = true;
        for (auto id : t.vertices)
            if (id >= v.size())
                valid = false;
        if (!valid)
            continue;
        auto &a = v[t.vertices[0]], &b = v[t.vertices[1]], &c = v[t.vertices[2]];
        float dx = goal[0] - a.x, dy = goal[1] - a.y;
        float det = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (!(std::abs(det) > 1.e-7f))
            continue;
        float u = (dx * (c.y - a.y) - dy * (c.x - a.x)) / det, w = ((b.x - a.x) * dy - (b.y - a.y) * dx) / det;
        if (u < -.0001f || w < -.0001f || u + w > 1.0001f)
            continue;
        float dz = a.z + u * (b.z - a.z) + w * (c.z - a.z) - goal[2];
        if (!std::isfinite(dz))
            continue;
        if (r.face < 0 || std::abs(dz) < std::abs(r.dz))
        {
            r.face = int(i);
            r.dz = dz;
        }
        ++r.layers;
    }
    return r;
}

/** @brief Measurement of the final section of a solution. */
struct Tail
{
    int target = -1;
    unsigned count = 0, covered = 0;
};

/**
 * @brief Measure the endpoint discrepancy relative to the intended goal.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param from Last position reached by the native route.
 * @param goal Requested destination.
 */
inline Tail measure(Faces f, Verts v, Pos from, Pos goal)
{
    Tail r;
    r.count = std::clamp(unsigned(std::ceil(std::hypot(from[0] - goal[0], from[1] - goal[1]) / .05f)), 1u, 51u);
    std::array<bool, 52> hit{};
    for (unsigned i = 0; i < f.size(); ++i)
    {
        bool skip = false;
        for (auto id : f[i].vertices)
            if (id >= v.size())
                skip = true;
        if (skip)
            continue;
        for (int k = 0; k < 3; ++k)
        {
            float low = std::min(from[k], goal[k]) - .13f, high = std::max(from[k], goal[k]) + .13f;
            bool below = true, above = true;
            for (auto id : f[i].vertices)
            {
                auto &a = v[id];
                float q = k == 0 ? a.x : k == 1 ? a.y : a.z;
                below &= q < low;
                above &= q > high;
            }
            if (below || above)
            {
                skip = true;
                break;
            }
        }
        if (skip)
            continue;
        for (unsigned j = 1; j <= r.count; ++j)
        {
            if (hit[j])
                continue;
            Pos p{};
            for (unsigned k = 0; k < 3; ++k)
                p[k] = from[k] + (goal[k] - from[k]) * (float(j) / r.count);
            if (surface(f, v, i, p, .002f))
            {
                hit[j] = true;
                if (j == r.count)
                    r.target = int(i);
            }
        }
    }
    while (r.covered < r.count && hit[r.covered + 1])
        ++r.covered;
    return r;
}
} // namespace ProjectedGoal
