#pragma once
#include "smoothing/projected-goal.h"
#include "routes/route-guard.h"
namespace CorridorWalk
{
using namespace DirectRoute;
using RouteGuard::Point;

/** @brief Result of walking through the corridor geometry. */
struct Walk
{
    unsigned face = UINT32_MAX, samples = 0;
    Point miss{};
    const char *reason = "invalid";
    float clearanceMiss = -1;
    unsigned wall = UINT32_MAX, sideMiss = UINT32_MAX;

    /**
     * @brief Follow successive face boundaries along a proposed segment.
     *
     * @param f Mesh triangles and their neighbor links.
     * @param v Mesh vertices indexed by the faces.
     * @param path Ordered triangle indices along the corridor.
     * @param start Segment origin.
     * @param end Segment destination.
     * @param clearance Required clearance in meters.
     */
    bool trace(Faces f, Verts v, std::span<const Point> path, unsigned start = UINT32_MAX,
               unsigned end = UINT32_MAX, float clearance = 0)
    {
        if (path.size() < 2 || path.size() > 256)
            return false;
        miss = path.front();
        face = start;
        auto on = [&](unsigned t, Point x) { return ProjectedGoal::surface(f, v, t, x, .003f); };
        if (face == UINT32_MAX)
        {
            for (unsigned i = 0; i < f.size(); ++i)
                if (on(i, miss))
                {
                    face = i;
                    break;
                }
        }
        if (!on(face, miss))
        {
            reason = "no_start";
            return false;
        }
        auto step = [&](Point p, bool final) {
            ++samples;
            std::array<unsigned, 128> queue{face};
            unsigned n = 1, next = UINT32_MAX;
            for (unsigned k = 0; k < n; ++k)
            {
                unsigned t = queue[k];
                if (on(t, p) && (!final || end == UINT32_MAX || end == t))
                    next = t;
                for (unsigned j = 0; j < 3; ++j)
                {
                    auto i = f[t].vertices[j], l = f[t].vertices[(j + 1) % 3];
                    if (i >= v.size() || l >= v.size())
                        return false;
                    auto &a = v[i], &b = v[l];
                    float x = b.x - a.x, y = b.y - a.y;
                    float u = std::clamp(((p[0] - a.x) * x + (p[1] - a.y) * y) / std::max(1e-10f, x * x + y * y),
                                         0.f, 1.f);
                    float d = std::hypot(a.x + u * x - p[0], a.y + u * y - p[1]);
                    if (d > std::max(.086f, clearance))
                        continue;
                    unsigned other = f[t].neighbors[j];
                    if (side(f, t, other) != int(j) || (f[other].flags & 0x28))
                    {
                        if (d < clearance)
                        {
                            reason = "boundary";
                            wall = t;
                            sideMiss = j;
                            clearanceMiss = d;
                            return false;
                        }
                        continue;
                    }
                    if (std::abs(a.z + u * (b.z - a.z) - p[2]) > .24f)
                        continue;
                    if (std::find(queue.begin(), queue.begin() + n, other) == queue.begin() + n)
                    {
                        if (n == queue.size())
                        {
                            reason = "queue_limit";
                            return false;
                        }
                        queue[n++] = other;
                    }
                }
            }
            if (next == UINT32_MAX)
            {
                reason = "no_connected_surface";
                return false;
            }
            face = next;
            return true;
        };
        if (!step(miss, false))
            return false;
        for (unsigned i = 1; i < path.size(); ++i)
        {
            auto a = path[i - 1], b = path[i];
            float len = RouteGuard::Distance(a, b);
            if (!(len <= 50))
                return false;
            unsigned count = std::max(1u, unsigned(std::ceil(len / .08f)));
            for (unsigned j = 1; j <= count; ++j)
            {
                for (unsigned h = 0; h < 3; ++h)
                    miss[h] = std::lerp(a[h], b[h], float(j) / count);
                if (!step(miss, i + 1 == path.size() && j == count))
                    return false;
            }
        }
        reason = "clear";
        return true;
    }
};
} // namespace CorridorWalk
