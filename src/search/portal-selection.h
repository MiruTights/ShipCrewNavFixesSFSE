#pragma once
#include "smoothing/direct-route.h"
namespace PortalSelection
{
using namespace DirectRoute;

/** @brief Observed transitions used to rank retry candidates. */
struct Hits
{
    std::vector<std::pair<unsigned, unsigned>> pairs;

    /**
     * @brief Record a transition observed along the current chain.
     *
     * @param path Ordered triangle indices along the corridor.
     * @param i Position of the observed transition.
     */
    void add(std::span<const unsigned> path, unsigned i)
    {
        if (i < path.size() && i + 1 < path.size())
            pairs.emplace_back(path[i], path[i + 1]);
    }
    std::vector<std::pair<unsigned, unsigned>> stalled;

    /**
     * @brief Evaluate progress associated with the directed pair.
     *
     * @param a Source face index.
     * @param b Destination face index.
     * @param before Reachable index before the attempt.
     * @param after Reachable index after the attempt.
     */
    void progress(unsigned a, unsigned b, unsigned before, unsigned after)
    {
        if (after <= before && a != UINT32_MAX && b != UINT32_MAX)
            stalled.emplace_back(a, b);
    }

    /**
     * @brief Count occurrences of a candidate transition.
     *
     * @param a Source face index.
     * @param b Destination face index.
     */
    unsigned count(unsigned a, unsigned b) const
    {
        unsigned n = 0;
        for (auto [x, y] : pairs)
            if ((x == a && y == b) || (x == b && y == a))
                ++n;
        return n;
    }
};

/** @brief Candidate portal with evidence and bypass cost. */
struct Pick
{
    unsigned i{}, hits{}, bypass{}, length{};
    float width{};
    unsigned stalled{};
};
// Necessary preflight only. Native search and smoothing still decide traversability.
/**
 * @brief Look for an alternate connection around a portal.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param start Start face of the bypass.
 * @param goal Target face of the bypass.
 * @param a Source of the transition to avoid.
 * @param b Destination of the transition to avoid.
 * @param width Minimum traversable edge width in meters.
 * @param blocked Mask of unavailable faces.
 */
inline unsigned alternative(Faces f, Verts v, unsigned start, unsigned goal, unsigned a, unsigned b, float width,
                            std::span<const unsigned char> blocked)
{
    if (start >= f.size() || goal >= f.size() || blocked.size() != f.size())
        return 0;
    std::vector<unsigned> distance(f.size()), queue{start};
    distance[start] = 1;
    for (size_t i = 0; i < queue.size(); ++i)
    {
        unsigned x = queue[i];
        for (int j = 0; j < 3; ++j)
        {
            unsigned y = f[x].neighbors[j];
            if (y >= f.size() || distance[y] || (f[y].flags & 0x28) || (blocked[x] & (1u << j)) ||
                (x == a && y == b) || (x == b && y == a) || side(f, x, y) != j)
                continue;
            auto u = f[x].vertices[j], w = f[x].vertices[(j + 1) % 3];
            if (u >= v.size() || w >= v.size() || !(std::hypot(v[u].x - v[w].x, v[u].y - v[w].y) >= width))
                continue;
            distance[y] = distance[x] + 1;
            if (y == goal)
                return distance[y];
            queue.push_back(y);
        }
    }
    return 0;
}
// Repeated stops matter, but a wide upstream edge can hide a narrow gate.
/**
 * @brief Score a candidate using the actor radius and available evidence.
 *
 * @param p Proposed retry portal and its evidence.
 * @param radius Actor radius in meters.
 */
inline float score54(const Pick &p, float radius)
{
    float clearance = std::clamp((2 * radius - p.width) / radius, 0.f, 1.f);
    return float(p.hits) + .25f * float(std::min(4u, p.stalled)) + 4.f * clearance + (p.bypass >= 32 ? 2.f : 0.f);
}
// Retry only an observed, directed transition of the original strip.
// The entry gate is eligible too. No lower bound on the number of faces in a bypass.
/**
 * @brief Gather evidence for excluding a transition from the next trial.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param chain Ordered triangle indices along the corridor.
 * @param hits Accumulated transition observations.
 * @param width Minimum traversable edge width in meters.
 * @param prior Exclusions inherited from earlier attempts.
 * @param rejected Transitions rejected during this attempt.
 * @param radius Actor radius in meters.
 * @param options Optional output list of other qualified candidates.
 */
inline Pick evidence(Faces f, Verts v, std::span<const unsigned> chain, const Hits &hits, float width,
                     std::span<const Edge> prior, std::span<const Edge> rejected, float radius = 0,
                     std::vector<Pick> *options = nullptr)
{
    if (chain.size() < 3 || hits.pairs.size() < 2 || !(width > 0))
        return {};
    std::vector<unsigned char> blocked(f.size());
    for (auto list : {prior, rejected})
        for (auto [x, s] : list)
        {
            if (x >= f.size() || s >= 3)
                return {};
            blocked[x] |= static_cast<unsigned char>(1u << s);
        }
    for (unsigned i = 0; i + 1 < chain.size(); ++i)
    {
        unsigned a = chain[i], b = chain[i + 1];
        unsigned n = unsigned(std::count(hits.pairs.begin(), hits.pairs.end(), std::pair{a, b}));
        if (n < 2)
            continue;
        int j = side(f, a, b);
        if (j < 0 || (blocked[a] & (1u << j)) || ((f[a].flags | f[b].flags) & 0x28))
            continue;
        auto u = f[a].vertices[j], w = f[a].vertices[(j + 1) % 3];
        if (u >= v.size() || w >= v.size())
            continue;
        float gap = std::hypot(v[u].x - v[w].x, v[u].y - v[w].y);
        if (!(gap >= width))
            continue;
        auto length = alternative(f, v, chain.front(), chain.back(), a, b, width, blocked);
        if (length)
        {
            auto distance = around(f, v, a, b, width, false);
            if (distance >= 2)
            {
                Pick candidate{i, n, unsigned(distance), length, gap};
                if (!options || !(radius > 0))
                    return candidate;
                candidate.stalled =
                    unsigned(std::count(hits.stalled.begin(), hits.stalled.end(), std::pair{a, b}));
                options->push_back(candidate);
            }
        }
    }
    if (options && !options->empty())
    {
        std::stable_sort(options->begin(), options->end(), [radius](auto x, auto y) {
            auto a = score54(x, radius), b = score54(y, radius);
            if (a != b)
                return a > b;
            return x.length < y.length;
        });
        return options->front();
    }
    return {};
}

/**
 * @brief Choose a portal for a retry based on the failed corridor.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param chain Ordered triangle indices along the corridor.
 * @param hits Accumulated transition observations.
 * @param width Minimum traversable edge width in meters.
 * @param radius Actor radius in meters.
 * @param prior Exclusions inherited from earlier attempts.
 * @param rejected Transitions rejected during this attempt.
 */
inline Pick choose(Faces f, Verts v, std::span<const unsigned> chain, const Hits &hits, float width, float radius,
                   std::span<const Edge> prior, std::span<const Edge> rejected)
{
    if (chain.size() < 4 || hits.pairs.size() < 2 || !(width > 0 && radius > 0))
        return {};
    std::vector<unsigned char> blocked(f.size());
    for (auto list : {prior, rejected})
        for (auto [x, s] : list)
        {
            if (x >= f.size() || s >= 3)
                return {};
            blocked[x] |= static_cast<unsigned char>(1u << s);
        }
    std::vector<Pick> options;
    for (unsigned i = 1; i + 2 < chain.size(); ++i)
    {
        unsigned a = chain[i], b = chain[i + 1];
        int j = side(f, a, b);
        if (j < 0 || (blocked[a] & (1u << j)) || ((f[a].flags | f[b].flags) & 0x28))
            continue;
        auto u = f[a].vertices[j], w = f[a].vertices[(j + 1) % 3];
        if (u >= v.size() || w >= v.size())
            continue;
        float gap = std::hypot(v[u].x - v[w].x, v[u].y - v[w].y);
        unsigned n = hits.count(a, b);
        // A long chain can stall well before the bottleneck. Only consider
        // unobserved edges narrower than a radius after repeated failures.
        if (!(gap >= width) || (n < 2 && !(gap < radius)))
            continue;
        int bypass = around(f, v, a, b, width, false);
        if (bypass < (n >= 2 ? 8 : 32))
            continue;
        options.push_back({i, n, unsigned(bypass), 0, gap});
    }
    std::stable_sort(options.begin(), options.end(), [](const Pick &x, const Pick &y) {
        auto rank = [](const Pick &p) { return (p.bypass >= 32 ? 2 : 0) + (p.hits >= 2 ? 1 : 0); };
        if (rank(x) != rank(y))
            return rank(x) > rank(y);
        if (x.hits != y.hits)
            return x.hits > y.hits;
        if (x.bypass != y.bypass)
            return x.bypass > y.bypass;
        return x.width < y.width;
    });
    for (auto p : options)
    {
        p.length = alternative(f, v, chain.front(), chain.back(), chain[p.i], chain[p.i + 1], width, blocked);
        if (p.length)
            return p;
    }
    return {};
}
} // namespace PortalSelection
