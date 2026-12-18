#pragma once
#include "search/ship-corridor.h"
#include <utility>
namespace DirectRoute
{
/** @brief Read-only view of the corridor faces. */
using Faces = std::span<const SeamWeld::Triangle>;

/** @brief Read-only view of the mesh vertices. */
using Verts = std::span<const SeamWeld::Vertex>;

/** @brief Directed side of a triangle used for exclusions. */
struct Edge
{
    unsigned face, side;
};

/** @brief Proposed replacement chain and its transition evidence. */
struct Plan
{
    std::vector<unsigned> path;
    unsigned targets{}, removed{}, changed{}, visited{};
    const char *reason = "invalid";
};

/**
 * @brief Find the side leading from one triangle to its neighbor.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param a Source face index.
 * @param b Neighbor face index.
 */
inline int side(Faces f, unsigned a, unsigned b)
{
    if (a >= f.size() || b >= f.size() || a == b || b == 65535)
        return -1;
    for (int i = 0; i < 3; ++i)
        if (f[a].neighbors[i] == b && !(f[a].flags & (1 << i)))
            for (int k = 0; k < 3; ++k)
                if (f[b].neighbors[k] == a && !(f[b].flags & (1 << k)) &&
                    f[a].vertices[i] == f[b].vertices[(k + 1) % 3] &&
                    f[a].vertices[(i + 1) % 3] == f[b].vertices[k])
                    return i;
    return -1;
}
// Original links cost almost nothing. Detours must pay for every extra link.
// A large finite penalty keeps mandatory portals reachable when other groups can be repaired.
/**
 * @brief Build a replacement chain subject to exclusions and clearance.
 *
 * @param chain Ordered triangle indices along the corridor.
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param prior Exclusions inherited from earlier attempts.
 * @param rejected Transitions rejected during this attempt.
 * @param threshold Minimum acceptable width in meters.
 * @param soft Additional transitions to discourage.
 */
inline Plan build(std::span<const unsigned> chain, Faces f, Verts v, std::span<const Edge> prior,
                  std::span<const Edge> rejected, float threshold, std::span<const Edge> soft = {})
{
    Plan r;
    if (chain.size() < 3 || chain.size() > 768 || f.size() > 65535 || !(threshold >= .05f && threshold <= 1.5f) ||
        !ShipCorridor::Validate(chain, f, v, chain.front(), chain.back()))
        return r;

    /** @brief Intermediate search state for a detour. */
    struct State
    {
        unsigned idx = UINT32_MAX, parent = UINT32_MAX, dist = UINT32_MAX, anchor = 0, depth = 0;
        unsigned mask{}, bad{}, penalty{};
    };
    std::vector<State> s(f.size());
    for (unsigned i = 0; i < chain.size(); i++)
    {
        auto &n = s[chain[i]];
        if (n.idx != UINT32_MAX)
        {
            r.reason = "repeat";
            return r;
        }
        n.idx = i;
    }
    auto mark = [&](Edge e, bool fresh) {
        if (e.face >= f.size() || e.side >= 3)
            return;
        unsigned b = f[e.face].neighbors[e.side];
        int k = side(f, b, e.face);
        if (k < 0)
            return;
        auto &a = s[e.face], &z = s[b];
        a.mask |= 1u << e.side;
        z.mask |= 1u << k;
        if (fresh && a.idx != UINT32_MAX && z.idx != UINT32_MAX && (a.idx + 1 == z.idx || z.idx + 1 == a.idx) &&
            !(a.bad & (1u << e.side)))
        {
            ++r.targets;
            a.bad |= 1u << e.side;
            z.bad |= 1u << k;
        }
    };
    for (auto e : soft)
    {
        if (e.face >= f.size() || e.side >= 3)
            continue;
        unsigned b = f[e.face].neighbors[e.side];
        int k = side(f, b, e.face);
        if (k < 0)
            continue;
        s[e.face].penalty |= 1u << e.side;
        s[b].penalty |= 1u << k;
    }
    for (auto e : prior)
        mark(e, false);
    for (auto e : rejected)
        mark(e, true);
    if (!r.targets)
    {
        r.reason = "no_rejection_on_chain";
        return r;
    }

    /** @brief Work item used to prioritize candidate states. */
    using Item = std::pair<unsigned, unsigned>;
    std::vector<Item> q;
    auto cmp = [](Item a, Item b) { return a > b; };
    q.emplace_back(0, chain.front());
    s[chain.front()].dist = 0;
    while (!q.empty())
    {
        std::pop_heap(q.begin(), q.end(), cmp);
        auto [d, a] = q.back();
        q.pop_back();
        auto &m = s[a];
        if (d != m.dist)
            continue;
        ++r.visited;
        if (a == chain.back())
            break;
        for (unsigned j = 0; j < 3; j++)
        {
            unsigned b = f[a].neighbors[j];
            if (b >= f.size() || f[b].flags & 0x28 || side(f, a, b) != int(j))
                continue;
            auto &n = s[b];
            unsigned start = m.idx == UINT32_MAX ? m.anchor : m.idx;
            bool orig = m.idx != UINT32_MAX && n.idx == m.idx + 1;
            unsigned cost = 1;
            if (orig)
            {
                if (m.bad & (1u << j))
                    cost = 4000;
            }
            else
            {
                if (m.mask & (1u << j) || m.depth >= 40 ||
                    (n.idx != UINT32_MAX && (n.idx <= start || n.idx - start > 48)))
                    continue;
                const auto floor = v[f[chain[start]].vertices[0]].z;
                bool ok = true;
                for (auto id : f[b].vertices)
                    if (id >= v.size() || !std::isfinite(v[id].x) || !std::isfinite(v[id].y) ||
                        !(std::abs(v[id].z - floor) < .45f))
                        ok = false;
                if (!ok)
                    continue;
                const auto &x = v[f[a].vertices[j]], &y = v[f[a].vertices[(j + 1) % 3]];
                float w = std::hypot(x.x - y.x, x.y - y.y);
                if (!(w >= threshold && std::isfinite(w)))
                    continue;
                cost = 64 + (w < .38f ? 48u : 0u);
            }
            if (m.penalty & (1u << j))
                cost += 192;
            if (d + cost >= n.dist)
                continue;
            n.dist = d + cost;
            n.parent = a;
            n.anchor = start;
            n.depth = n.idx == UINT32_MAX ? m.depth + 1 : 0;
            q.emplace_back(n.dist, b);
            std::push_heap(q.begin(), q.end(), cmp);
        }
    }
    std::vector<unsigned> out;
    for (unsigned t = chain.back(); t != UINT32_MAX; t = s[t].parent)
        out.push_back(t);
    std::reverse(out.begin(), out.end());
    if (out.size() > 768 || !ShipCorridor::Validate(out, f, v, chain.front(), chain.back()))
    {
        r.reason = "invalid_detour";
        return r;
    }
    r.removed = r.targets;
    unsigned last = 0;
    bool changed = false;
    for (unsigned i = 1; i < out.size(); ++i)
    {
        auto a = out[i - 1], b = out[i];
        if (s[a].bad & (1u << side(f, a, b)))
            --r.removed;
        if (s[b].idx == UINT32_MAX)
        {
            changed = true;
            continue;
        }
        if (changed || s[b].idx != last + 1)
        {
            bool hit = false;
            for (unsigned k = last; k < s[b].idx; k++)
                if (s[chain[k]].bad & (1u << side(f, chain[k], chain[k + 1])))
                    hit = true;
            if (!hit)
            {
                r.reason = "unrelated";
                return r;
            }
            ++r.changed;
        }
        last = s[b].idx;
        changed = false;
    }
    if (!r.removed)
    {
        r.reason = "no_alternative";
        return r;
    }
    r.path = std::move(out);
    r.reason = "ready";
    return r;
}

// Keep the original strip immutable. Each accepted plan becomes the base for
// the next trial; previous mesh rejections stay forbidden off this strip.

// Shape address and tangent side identify a state within one native graph.
// Do not carry engine addresses across calls.
/** @brief Progress observed during a smoothing attempt. */
struct Reach
{
    std::vector<unsigned> faces;
    unsigned states{}, accepted{};
    bool complete{};

    /**
     * @brief Find the last reachable portion of the candidate chain.
     *
     * @param path Ordered triangle indices along the corridor.
     */
    unsigned last(std::span<const unsigned> path) const
    {
        if (!complete)
            return UINT32_MAX;
        for (size_t i = path.size(); i > 0; --i)
            if (std::find(faces.begin(), faces.end(), path[i - 1]) != faces.end())
                return unsigned(i - 1);
        return UINT32_MAX;
    }

    /**
     * @brief Capture useful progress and the evidence for its boundary.
     *
     * @param s Active smoothing session with recorded arc outcomes.
     */
    template <class Session> void capture(const Session &s) noexcept
    {
        try
        {
            complete = false;
            faces.clear();
            states = accepted = 0;
            if (s.truncated || s.states.empty() || !s.states.front().source)
                return;

            /** @brief Identifier for a transition considered during a retry. */
            using Key = std::pair<uintptr_t, unsigned>;

            /** @brief Connection observed during smoothing. */
            using Arc = std::pair<Key, Key>;
            std::vector<Arc> arcs;
            for (auto &x : s.states)
                if (x.source && x.target && std::isfinite(x.result) && x.result >= 0)
                    arcs.push_back({{x.source, x.sourceIndex}, {x.target, x.index}});
            if (arcs.size() > 4096)
                return;
            accepted = unsigned(arcs.size());
            std::sort(arcs.begin(), arcs.end());
            std::vector<Key> queue{{s.states.front().source, s.states.front().sourceIndex}};
            for (size_t i = 0; i < queue.size(); ++i)
            {
                const auto k = queue[i];
                for (auto it = std::lower_bound(arcs.begin(), arcs.end(), Arc{k, {}});
                     it != arcs.end() && it->first == k; ++it)
                {
                    if (std::find(queue.begin(), queue.end(), it->second) == queue.end())
                        queue.push_back(it->second);
                }
            }
            states = unsigned(queue.size());
            std::sort(queue.begin(), queue.end());
            for (auto &x : s.shapes)
                if (x.triangle != 65535)
                {
                    auto it = std::lower_bound(queue.begin(), queue.end(), Key{x.address, 0});
                    if (it != queue.end() && it->first == x.address)
                        faces.push_back(x.triangle);
                }
            complete = true;
        }
        catch (...)
        {
            complete = false;
        }
    }
};
inline thread_local Reach *active = nullptr;

/** @brief Scoped collection of reachability evidence. */
struct Observe
{
    Reach *old;

    /**
     * @brief Activate observation for the current smoothing pass.
     *
     * @param p Destination for reachability observations in this scope.
     */
    explicit Observe(Reach *p) : old(std::exchange(active, p)) {}

    /** @brief Restore the previous observer. */
    ~Observe()
    {
        active = old;
    }
};

// Exclude the portal in both directions and measure the shortest remaining
// route on ordinary reciprocal triangles. Relaxed scans are diagnostic only.
/**
 * @brief Look for a local route around a blocked transition.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param from Source face index.
 * @param to Destination face index.
 * @param width Minimum traversable edge width in meters.
 * @param level Require the bypass to remain on the same level.
 */
inline int around(Faces f, Verts v, unsigned from, unsigned to, float width, bool level)
{
    if (side(f, from, to) < 0)
        return -2;
    auto first = f[from].vertices[0];
    if (first >= v.size())
        return -2;
    float z = v[first].z;
    std::vector<int> distance(f.size(), -1);
    std::vector<unsigned> queue{from};
    distance[from] = 0;
    for (size_t i = 0; i < queue.size(); ++i)
    {
        unsigned t = queue[i];
        for (int j = 0; j < 3; ++j)
        {
            unsigned b = f[t].neighbors[j];
            if (b >= f.size() || distance[b] >= 0 || (t == from && b == to) || (f[b].flags & 0x28) ||
                side(f, t, b) != j)
                continue;
            bool ok = true;
            for (auto id : f[b].vertices)
                if (id >= v.size() || (level && !(std::abs(v[id].z - z) < .45f)))
                    ok = false;
            if (!ok)
                continue;
            auto &a = v[f[t].vertices[j]], &c = v[f[t].vertices[(j + 1) % 3]];
            if (!(std::hypot(a.x - c.x, a.y - c.y) >= width))
                continue;
            distance[b] = distance[t] + 1;
            if (b == to)
                return distance[b];
            queue.push_back(b);
        }
    }
    return -1;
}

/** @brief History of chains evaluated during sequential correction. */
struct Sequence
{
    std::vector<unsigned> original, current;
    std::vector<Edge> blocked, soft;
    bool adaptive{};

    /**
     * @brief Check whether a proposed chain has already been attempted.
     *
     * @param p Proposed correction to compare with earlier attempts.
     * @param f Mesh triangles and their neighbor links.
     */
    unsigned reused(const Plan &p, Faces f) const
    {
        unsigned hits = 0;
        for (size_t i = 1; i < p.path.size() && !soft.empty(); ++i)
        {
            auto a = p.path[i - 1], b = p.path[i];
            for (auto e : soft)
                if (e.side < 3 &&
                    ((e.face == a && f[a].neighbors[e.side] == b) || (e.face == b && f[b].neighbors[e.side] == a)))
                {
                    ++hits;
                    break;
                }
        }
        return hits;
    }
    std::vector<std::vector<unsigned>> seen;
    unsigned samples{};
    const char *mode = "initial";

    /**
     * @brief Initialize the correction sequence with the starting corridor.
     *
     * @param source Starting corridor for sequential corrections.
     * @param prior Previously excluded transitions.
     */
    Sequence(const std::vector<unsigned> &source, const std::vector<Edge> &prior)
        : original(source), current(source), blocked(prior)
    {
    }

    /**
     * @brief Test whether the proposed alternative adds a distinct route.
     *
     * @param p Candidate plan to compare with attempted chains.
     */
    bool unique(const Plan &p) const
    {
        return !p.path.empty() && p.path != original && std::find(seen.begin(), seen.end(), p.path) == seen.end();
    }
    // Approximate bend cost using portal midpoints, not actual movement points.
    /**
     * @brief Rank a proposed correction by its progress.
     *
     * @param p Proposed detour to rank.
     * @param f Mesh triangles and their neighbor links.
     * @param v Mesh vertices indexed by the faces.
     */
    static double score(const Plan &p, Faces f, Verts v)
    {
        double sum = 0, x = 0, y = 0, ux = 0, uy = 0;
        for (size_t i = 1; i < p.path.size(); i++)
        {
            unsigned t = p.path[i - 1];
            int k = side(f, t, p.path[i]);
            if (k < 0)
                return 1e15;
            auto &a = v[f[t].vertices[k]], &b = v[f[t].vertices[(k + 1) % 3]];
            double w = std::hypot(a.x - b.x, a.y - b.y);
            double mx = (double(a.x) + b.x) * .5, my = (double(a.y) + b.y) * .5;
            sum += .08 + .16 / std::max(.05, w);
            if (i > 1)
            {
                double dx = mx - x, dy = my - y, d = std::hypot(dx, dy);
                sum += d;
                if (d > .001)
                {
                    dx /= d;
                    dy /= d;
                    if (ux || uy)
                        sum += .55 * (1. - std::clamp(dx * ux + dy * uy, -1., 1.));
                    ux = dx;
                    uy = dy;
                }
            }
            x = mx;
            y = my;
        }
        return sum;
    }

    /**
     * @brief Locate the reachable boundary for the next correction.
     *
     * @param f Mesh triangles and their neighbor links.
     * @param v Mesh vertices indexed by the faces.
     * @param width Minimum traversable edge width in meters.
     * @param high Furthest reached corridor index.
     * @param upstream Allow a correction before the current boundary.
     */
    Plan frontier(Faces f, Verts v, float width, unsigned high, bool upstream = false)
    {
        Plan best;
        best.reason = "no_frontier_branch";
        samples = 0;
        mode = upstream ? "upstream" : "frontier";
        if (high >= current.size() || high + 1 >= current.size() || current.size() < 3)
            return best;
        if (!ShipCorridor::Validate(current, f, v, current.front(), current.back()))
            return best;
        double rank = 1e30;
        // Prefer a branch crossing the frontier, then a change in the angle of approach.
        constexpr int local[] = {0, -1, -2, -3, -5, -7, -9, -12, 1, 2, 3};
        for (int pass = 0; pass < (upstream ? 16 : 11); ++pass)
        {
            int delta = upstream ? -1 - pass : local[pass];
            int i = int(high) + delta;
            if (i < 0 || size_t(i + 1) >= current.size())
                continue;
            unsigned a = current[i], b = current[i + 1];
            int k = side(f, a, b);
            if (k < 0)
                continue;
            Edge e{a, unsigned(k)};
            auto p = build(current, f, v, blocked, std::span<const Edge>(&e, 1), width, soft);
            ++samples;
            if (!unique(p))
                continue;
            size_t lo = 0, right = current.size(), end = p.path.size();
            while (lo < right && lo < end && current[lo] == p.path[lo])
                ++lo;
            while (right > lo && end > lo && current[right - 1] == p.path[end - 1])
            {
                --right;
                --end;
            }
            if (!lo || right >= current.size() || lo > high + 3 ||
                (upstream ? (right > high || right + 16 < high) : right + 3 < high))
                continue;
            double cost = score(p, f, v) + 12. * reused(p, f) +
                          ((lo <= high + 1 && right >= high + 1) ? 0. : 10.) + .25 * std::abs(delta);
            if (cost < rank)
            {
                rank = cost;
                best = std::move(p);
            }
        }
        if (!best.path.empty())
        {
            current = best.path;
            seen.push_back(current);
        }
        return best;
    }

    /**
     * @brief Produce another detour using the latest failure evidence.
     *
     * @param f Mesh triangles and their neighbor links.
     * @param v Mesh vertices indexed by the faces.
     * @param fresh Newly rejected edges from this attempt.
     * @param width Minimum traversable edge width in meters.
     * @param sequential Allow successive corrections to one chain.
     * @param alternatives Allow alternate bypass candidates.
     */
    Plan next(Faces f, Verts v, const std::vector<Edge> &fresh, float width, bool sequential, bool alternatives)
    {
        samples = 0;
        Plan p;
        bool first = seen.empty();
        mode = first ? "initial" : "correction";
        if (first || (sequential && !fresh.empty()))
        {
            p = build(current, f, v, blocked, fresh, width, soft);
            auto &history = adaptive ? soft : blocked;
            history.insert(history.end(), fresh.begin(), fresh.end());
            if (!unique(p))
                p.path.clear();
        }
        else
            p.reason = "no_new_edges";
        if (p.path.empty() && !first && alternatives)
        {
            mode = "alternative";
            // Try changing one of the new links at a time, spread across all detours.
            std::vector<unsigned> index(f.size(), UINT32_MAX);
            for (unsigned i = 0; i < original.size(); ++i)
                index[original[i]] = i;
            std::vector<Edge> options;
            for (unsigned i = 1; i < current.size(); ++i)
            {
                unsigned a = current[i - 1], b = current[i];
                if (index[a] != UINT32_MAX && index[b] == index[a] + 1)
                    continue;
                int k = side(f, a, b);
                if (k >= 0)
                    options.push_back({a, unsigned(k)});
            }
            double best = 1e16;
            p.reason = "no_distinct_detour";
            unsigned limit = std::min(10u, unsigned(options.size()));
            for (unsigned i = 0; i < limit; i++)
            {
                auto e = options[limit == 1 ? 0 : i * (options.size() - 1) / (limit - 1)];
                auto variant = build(current, f, v, blocked, std::span<const Edge>(&e, 1), width, soft);
                ++samples;
                if (!unique(variant))
                    continue;
                auto cost = score(variant, f, v) + 12. * reused(variant, f);
                if (cost < best)
                {
                    best = cost;
                    p = std::move(variant);
                }
            }
        }
        if (!p.path.empty())
        {
            current = p.path;
            seen.push_back(current);
        }
        return p;
    }
};
} // namespace DirectRoute
