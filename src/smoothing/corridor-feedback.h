#pragma once
#include "mesh/seam-weld.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace CorridorFeedback
{
/** @brief Circular corner constraint associated with a mesh location. */
struct Circle
{
    std::uint64_t address = 0, mesh = 0;
    unsigned vertex = UINT32_MAX, type = UINT32_MAX;
    double x = 0, y = 0, z = 0, radius = 0;
};

/** @brief Accepted connection to a target smoothing shape. */
struct Accepted
{
    std::uint64_t target = 0;
    unsigned index = UINT32_MAX, pad = 0;
};

/** @brief Directed pair of smoothing nodes. */
struct Pair
{
    std::uint64_t source = 0, target = 0;
    unsigned sourceIndex = UINT32_MAX, event = UINT32_MAX;
};

/** @brief Transition between adjacent corridor faces. */
struct Portal
{
    std::uintptr_t mesh = 0;
    unsigned triangle = UINT16_MAX, side = UINT32_MAX, reverseTriangle = UINT16_MAX, reverseSide = UINT32_MAX,
             pathIndex = UINT32_MAX;
    unsigned sourceIndex = UINT32_MAX, event = UINT32_MAX;
    std::uintptr_t source = 0, target = 0;
    double gap = 0;
    unsigned reason = 0, evidence = 0;

    /**
     * @brief Construct the directed exclusion key for either orientation.
     *
     * @param reverse Select the reciprocal direction when true.
     */
    std::array<std::byte, 24> Key(bool reverse = false) const noexcept
    {
        std::array<std::byte, 24> out{};
        const auto tri = static_cast<std::uint16_t>(reverse ? reverseTriangle : triangle);
        const unsigned slot = reverse ? reverseSide : side;
        std::memcpy(out.data(), &mesh, 8);
        std::memcpy(out.data() + 8, &tri, 2);
        std::memcpy(out.data() + 16, &slot, 4);
        return out;
    }
};

/**
 * @brief Identify a candidate portal from the captured failed smoothing run.
 *
 * @param failed Whether native smoothing failed.
 * @param completeCapture Whether all required observations were captured.
 * @param mesh Navigation mesh address.
 * @param path Ordered triangle indices along the corridor.
 * @param faces Mesh triangles and their neighbor links.
 * @param circles Corner constraints associated with the chain.
 * @param accepted Accepted graph connections.
 * @param rejected Rejected node pairs.
 * @param minimumPathIndex Earliest corridor index eligible for a retry.
 */
inline std::optional<Portal> Select(bool failed, bool completeCapture, std::uintptr_t mesh,
                                    std::span<const unsigned> path, std::span<const SeamWeld::Triangle> faces,
                                    std::span<const Circle> circles, std::span<const Accepted> accepted,
                                    std::span<const Pair> rejected, unsigned minimumPathIndex = 1)
{
    if (!failed || !completeCapture || !mesh || path.size() < 4 || minimumPathIndex >= path.size() - 2)
        return {};
    std::unordered_map<std::uint64_t, const Circle *> nodes;
    for (const auto &c : circles)
        nodes[c.address] = &c;
    std::unordered_map<std::uint64_t, std::unordered_set<unsigned>> reached;
    for (const auto &s : accepted)
        reached[s.target].insert(s.index);
    std::optional<Portal> best;
    for (const auto &p : rejected)
    {
        const auto reach = reached.find(p.source);
        if (reach == reached.end() || !reach->second.contains(p.sourceIndex) || reached.contains(p.target))
            continue;
        const auto ia = nodes.find(p.source), ib = nodes.find(p.target);
        if (ia == nodes.end() || ib == nodes.end())
            continue;
        const auto &a = *ia->second;
        const auto &b = *ib->second;
        if (a.type > 3 || b.type > 3 || a.mesh != mesh || b.mesh != mesh || a.vertex == UINT32_MAX ||
            b.vertex == UINT32_MAX || a.vertex == b.vertex || !std::isfinite(a.radius) ||
            !std::isfinite(b.radius) || a.radius < .15 || a.radius > .65 || b.radius < .15 || b.radius > .65 ||
            !std::isfinite(a.z) || !std::isfinite(b.z) || std::abs(a.z - b.z) > .03)
            continue;
        const double gap = std::hypot(a.x - b.x, a.y - b.y) - (a.radius + b.radius);
        if (!std::isfinite(gap) || gap >= -1.e-5)
            continue;
        for (unsigned i = std::max(1u, minimumPathIndex); i + 2 < path.size(); ++i)
        {
            if (best && i >= best->pathIndex)
                break;
            const auto t = path[i], n = path[i + 1];
            if (t >= faces.size() || n >= faces.size() || t == n)
                continue;
            const auto &f = faces[t];
            const auto &g = faces[n];
            if ((f.flags | g.flags) & 0x28)
                continue;
            for (unsigned s = 0; s < 3; ++s)
            {
                const auto v = f.vertices[s], w = f.vertices[(s + 1) % 3];
                if (f.neighbors[s] != n || (f.flags & (1u << s)) ||
                    !((v == a.vertex && w == b.vertex) || (w == a.vertex && v == b.vertex)))
                    continue;
                for (unsigned back = 0; back < 3; ++back)
                    if (g.neighbors[back] == t && !(g.flags & (1u << back)) && g.vertices[back] == w &&
                        g.vertices[(back + 1) % 3] == v)
                    {
                        best = Portal{mesh,
                                      t,
                                      s,
                                      n,
                                      back,
                                      i,
                                      p.sourceIndex,
                                      p.event,
                                      static_cast<std::uintptr_t>(p.source),
                                      static_cast<std::uintptr_t>(p.target),
                                      gap};
                    }
            }
        }
    }
    return best;
}

/** @brief Reachable shape and its position along the corridor. */
struct Arrival
{
    std::uint64_t shape = 0;
    unsigned index = UINT32_MAX, triangle = UINT16_MAX;
    double x = 0, y = 0, z = 0;
};

/** @brief Turn between source and destination shapes. */
struct Turn
{
    std::uint64_t source = 0, target = 0;
    unsigned sourceIndex = UINT32_MAX, mask = 0, evaluation = UINT32_MAX, accepted = 0;
};

/** @brief Failed ray associated with a smoothing evaluation. */
struct RayFailure
{
    unsigned evaluation = UINT32_MAX, triangle = UINT16_MAX;
    std::array<double, 3> from{}, to{};
};

/**
 * @brief Describe the evidence behind a portal selection.
 *
 * @param p Portal and recorded cause of rejection.
 */
inline const char *Reason(const Portal &p)
{
    return p.reason == 3   ? "wider_local_branch"
           : p.reason == 2 ? "alternate_deck_branch"
           : p.reason == 1 ? "blocked_entry_arc"
                           : "overlapping_circles";
}

/**
 * @brief Find the furthest corridor position reached by accepted arrivals.
 *
 * @param path Ordered triangle indices along the corridor.
 * @param arrivals Reachable smoothing states mapped to corridor faces.
 */
inline unsigned Furthest(std::span<const unsigned> path, std::span<const Arrival> arrivals)
{
    unsigned furthestIndex = UINT32_MAX;
    for (const auto &a : arrivals)
        for (unsigned i = 0; i < path.size(); ++i)
            if (path[i] == a.triangle && (furthestIndex == UINT32_MAX || i > furthestIndex))
                furthestIndex = i;
    return furthestIndex;
}
// Request-local search feedback, never a permanent claim that an edge is physically impassable.
/**
 * @brief Select a retry transition near the limit of reachable arcs.
 *
 * @param failed Whether native smoothing failed.
 * @param complete Whether the recorded evidence is complete.
 * @param mesh Navigation mesh address.
 * @param path Ordered triangle indices along the corridor.
 * @param faces Mesh triangles and their neighbor links.
 * @param circles Captured corner constraints.
 * @param arrivals Reachable graph states.
 * @param turns Observed changes of direction.
 * @param rays Failed navigation ray checks.
 */
inline std::optional<Portal> SelectArcFrontier(bool failed, bool complete, std::uintptr_t mesh,
                                               std::span<const unsigned> path,
                                               std::span<const SeamWeld::Triangle> faces,
                                               std::span<const Circle> circles, std::span<const Arrival> arrivals,
                                               std::span<const Turn> turns, std::span<const RayFailure> rays)
{
    if (!failed || !complete || !mesh)
        return {};
    const auto furthestIndex = Furthest(path, arrivals);
    if (furthestIndex == UINT32_MAX || furthestIndex < 1 || furthestIndex + 2 >= path.size())
        return {};
    const auto t = path[furthestIndex], n = path[furthestIndex + 1];
    if (t >= faces.size() || n >= faces.size() || (faces[t].flags | faces[n].flags) & 0x28)
        return {};
    unsigned side = 3, back = 3;
    for (unsigned k = 0; k < 3; ++k)
        if (faces[t].neighbors[k] == n && !(faces[t].flags & (1u << k)))
        {
            if (side != 3)
                return {};
            side = k;
        }
    if (side == 3)
        return {};
    const auto v = faces[t].vertices[side], w = faces[t].vertices[(side + 1) % 3];
    for (unsigned k = 0; k < 3; ++k)
        if (faces[n].neighbors[k] == t && !(faces[n].flags & (1u << k)) && faces[n].vertices[k] == w &&
            faces[n].vertices[(k + 1) % 3] == v)
        {
            if (back != 3)
                return {};
            back = k;
        }
    if (back == 3)
        return {};
    std::unordered_map<std::uint64_t, const Circle *> shapes;
    for (const auto &c : circles)
        shapes[c.address] = &c;
    std::unordered_map<unsigned, const RayFailure *> rayByEvaluation;
    for (const auto &r : rays)
    {
        if (r.triangle >= faces.size() || faces[r.triangle].flags & 0x28)
            continue;
        const auto d = std::hypot(r.to[0] - r.from[0], r.to[1] - r.from[1]);
        if (!std::isfinite(d) || d < .005 || d > .15 || !std::isfinite(r.from[2]) || !std::isfinite(r.to[2]) ||
            std::abs(r.to[2] - r.from[2]) > .1)
            continue;
        rayByEvaluation.try_emplace(r.evaluation, &r);
    }
    for (const auto &arrival : arrivals)
    {
        if (arrival.triangle != t)
            continue;
        const auto it = shapes.find(arrival.shape);
        if (it == shapes.end())
            continue;
        const auto &a = *it->second;
        if (a.mesh != mesh || a.type > 3 || (a.vertex != v && a.vertex != w) || !std::isfinite(a.radius) ||
            a.radius < .15 || a.radius > .65)
            continue;
        const auto peer = a.vertex == v ? w : v;
        const Circle *target = nullptr;
        for (const auto &b : circles)
            if (b.mesh == mesh && b.type <= 3 && b.vertex == peer)
            {
                target = &b;
                break;
            }
        if (!target || std::ranges::any_of(arrivals, [&](const auto &r) { return r.shape == target->address; }))
            continue;
        bool disqualified = false;
        unsigned examined = 0, proofs = 0, first = UINT32_MAX;
        std::unordered_set<std::uint64_t> targets;
        for (const auto &turn : turns)
            if (turn.source == a.address && turn.sourceIndex == arrival.index)
            {
                ++examined;
                if (turn.accepted || turn.mask != 1)
                {
                    disqualified = true;
                    break;
                }
                const auto rp = rayByEvaluation.find(turn.evaluation);
                if (rp == rayByEvaluation.end())
                    continue;
                const auto &r = *rp->second;
                if (std::hypot(r.from[0] - arrival.x, r.from[1] - arrival.y) > .003 ||
                    std::abs(r.from[2] - arrival.z) > .003)
                    continue;
                const auto &f = faces[r.triangle];
                if (std::ranges::find(f.vertices, a.vertex) == f.vertices.end())
                    continue;
                ++proofs;
                targets.insert(turn.target);
                first = std::min(first, turn.evaluation);
            }
        if (disqualified || examined < 2 || proofs != examined || targets.size() < 2)
            continue;
        Portal result{mesh,
                      t,
                      side,
                      n,
                      back,
                      furthestIndex,
                      arrival.index,
                      first,
                      static_cast<std::uintptr_t>(a.address),
                      static_cast<std::uintptr_t>(target->address),
                      0.};
        result.reason = 1;
        result.evidence = proofs;
        return result;
    }
    return {};
}

} // namespace CorridorFeedback
