#pragma once
#include "smoothing/branch-progress.h"
#include "routes/route-guard.h"
namespace ProgressiveSmoothing
{
using RouteGuard::Distance;
using RouteGuard::Point;

/** @brief History of recently attempted prefix endpoints. */
struct History
{
    Point start{}, end{};
    uint64_t time{};

    /**
     * @brief Reject an endpoint that would repeat a recent attempt.
     *
     * @param a Proposed prefix start.
     * @param b Proposed prefix endpoint.
     * @param now Current monotonic tick count in milliseconds.
     */
    bool blocks(Point a, Point b, uint64_t now) const
    {
        if (!time || now - time > 18000)
            return false;
        return Distance(b, start) < 1.5f || Distance(b, end) < 1.5f ||
               (Distance(a, end) < 2.5f && Distance(b, start) < Distance(a, start) * .5f);
    }
};

/**
 * @brief Check that a partial route offers useful additional progress.
 *
 * @param prior Distance covered by the existing result.
 * @param proposed Distance from the start to the proposed endpoint.
 * @param left Distance from the proposed endpoint to the goal.
 */
inline bool improves(float prior, float proposed, float left)
{
    return std::isfinite(prior) && std::isfinite(proposed) && std::isfinite(left) && proposed >= 4.f &&
           proposed >= prior + 2.f && left >= 2.f;
}
// Work backwards along the verified original strip. A failed long strip may
// report high=3 even when a fresh, shorter native query crosses that frontier.
/**
 * @brief Enumerate intermediate goals along the original chain.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param chain Ordered triangle indices along the corridor.
 * @param radius Actor radius in meters.
 * @param start Requested start position.
 * @param goal Final requested destination.
 */
inline auto candidates(DirectRoute::Faces f, DirectRoute::Verts v, const std::vector<unsigned> &chain,
                       float radius, Point start, Point goal)
{
    std::vector<BranchProgress::Candidate> out;
    if (chain.size() < 12 || chain.size() > 768)
        return out;
    unsigned limit = std::min(96u, unsigned(chain.size()) - 3);
    while (limit >= 5 && out.size() < 4)
    {
        auto q = BranchProgress::prefix(f, v, chain, limit, radius);
        if (q.index == UINT32_MAX)
            break;
        limit = q.index;
        Point b{float(q.pos[0]), float(q.pos[1]), float(q.pos[2])};
        if (!improves(0, Distance(b, start), Distance(b, goal)))
            continue;
        out.push_back(q);
        limit = std::min(limit, unsigned(q.index * 3 / 4));
    }
    return out;
}
} // namespace ProgressiveSmoothing
