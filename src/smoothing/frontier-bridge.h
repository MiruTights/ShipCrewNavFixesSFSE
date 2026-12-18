#pragma once
#include "smoothing/direct-route.h"
namespace DirectRoute
{
/** @brief Search statistics for a local bridge between reachable regions. */
struct Stats
{
    unsigned anchors{}, visited{}, banned{}, narrow{}, level{}, back{}, tooFar{}, duplicate{}, invalid{},
        eligible{}, limit{};
    unsigned leave = UINT32_MAX, join = UINT32_MAX;
};

/**
 * @brief Check whether two faces can be treated as sharing a level.
 *
 * @param proof Corridor validation evidence.
 * @param start Starting elevation.
 * @param goal Destination elevation.
 */
inline bool sameLevel(const ShipCorridor::Proof &proof, float start, float goal)
{
    return proof && std::abs(start - goal) <= .20f && proof.minZ >= std::min(start, goal) - .45f &&
           proof.maxZ <= std::max(start, goal) + .45f;
}
// Keep the anchor in the search state: paths reaching the same face from
// different departure points can have different valid rejoins and floor limits.
/**
 * @brief Find a short connection around the current smoothing boundary.
 *
 * @param[in,out] seq Current sequence of detour attempts.
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param width Minimum traversable edge width in meters.
 * @param high Furthest reached corridor index.
 * @param stats Search statistics for the bridge attempt.
 */
inline Plan bridge(Sequence &seq, Faces f, Verts v, float width, unsigned high, Stats &stats)
{
    Plan best;
    best.reason = "no_bridge";
    auto &chain = seq.current;
    if (high >= chain.size() || high + 1 >= chain.size() || chain.size() < 3 || chain.size() > 768 ||
        f.size() > 65535 || !(width >= .05f && width <= 1.5f) ||
        !ShipCorridor::Validate(chain, f, v, chain.front(), chain.back()))
        return best;

    /** @brief Face and search cost considered during bridge construction. */
    struct Node
    {
        unsigned idx = UINT32_MAX, parent{}, stamp{}, depth{}, ban{}, penalty{}, tentative{}, cost{};
    };
    std::vector<Node> s(f.size());
    for (unsigned i = 0; i < chain.size(); ++i)
    {
        if (s[chain[i]].idx != UINT32_MAX)
        {
            best.reason = "repeat";
            return best;
        }
        s[chain[i]].idx = i;
    }
    for (auto edge : seq.blocked)
    {
        if (edge.face >= f.size() || edge.side >= 3)
            continue;
        unsigned n = f[edge.face].neighbors[edge.side];
        int rev = side(f, n, edge.face);
        if (rev >= 0)
        {
            s[n].ban |= 1u << rev;
            s[edge.face].ban |= 1u << edge.side;
        }
    }
    for (auto edge : seq.soft)
    {
        if (edge.face >= f.size() || edge.side >= 3)
            continue;
        unsigned n = f[edge.face].neighbors[edge.side];
        int rev = side(f, n, edge.face);
        if (rev >= 0)
        {
            s[n].penalty |= 1u << rev;
            s[edge.face].penalty |= 1u << edge.side;
        }
    }
    double rank = 1.e30;

    /** @brief Priority queue entry for bridge exploration. */
    using Item = std::pair<unsigned, unsigned>;
    std::vector<Item> queue;
    auto greater = [](Item a, Item b) { return a > b; };
    constexpr unsigned budget = 8192;
    for (unsigned offset = 0; offset <= std::min(high, 24u) && stats.visited < budget; ++offset)
    {
        unsigned left = high - offset, start = chain[left], stamp = ++stats.anchors;
        float floor = v[f[start].vertices[0]].z;
        queue.clear();
        queue.emplace_back(0, start);
        s[start].cost = 0;
        s[start].depth = 0;
        size_t head = 0;
        while (head < queue.size() && stats.visited < budget)
        {
            unsigned a;
            if (seq.soft.empty())
                a = queue[head++].second;
            else
            {
                std::pop_heap(queue.begin(), queue.end(), greater);
                auto item = queue.back();
                queue.pop_back();
                a = item.second;
                if (s[a].stamp == stamp || item.first != s[a].cost)
                    continue;
            }
            s[a].stamp = stamp;
            ++stats.visited;
            if (s[a].depth >= 40)
            {
                ++stats.tooFar;
                continue;
            }
            for (unsigned j = 0; j < 3; ++j)
            {
                unsigned b = f[a].neighbors[j];
                if (b >= f.size() || (f[b].flags & 0x28) || side(f, a, b) != int(j) || s[b].stamp == stamp)
                    continue;
                if (a == chain[high] && b == chain[high + 1])
                    continue;
                if (s[a].ban & (1u << j))
                {
                    ++stats.banned;
                    continue;
                }
                unsigned right = s[b].idx;
                if (right != UINT32_MAX && right <= high)
                {
                    ++stats.back;
                    continue;
                }
                if (right != UINT32_MAX && right - left > 48)
                {
                    ++stats.tooFar;
                    continue;
                }
                bool ok = true;
                for (auto id : f[b].vertices)
                    if (id >= v.size() || !std::isfinite(v[id].x) || !std::isfinite(v[id].y) ||
                        !(std::abs(v[id].z - floor) < .45f))
                        ok = false;
                if (!ok)
                {
                    ++stats.level;
                    continue;
                }
                auto &x = v[f[a].vertices[j]], &y = v[f[a].vertices[(j + 1) % 3]];
                if (!(std::hypot(x.x - y.x, x.y - y.y) >= width))
                {
                    ++stats.narrow;
                    continue;
                }
                if (right == UINT32_MAX)
                {
                    unsigned cost = s[a].cost + 1 + ((s[a].penalty & (1u << j)) ? 3 : 0);
                    if (s[b].tentative == stamp && cost >= s[b].cost)
                        continue;
                    s[b].tentative = stamp;
                    s[b].cost = cost;
                    s[b].parent = a;
                    s[b].depth = s[a].depth + 1;
                    queue.emplace_back(cost, b);
                    if (!seq.soft.empty())
                        std::push_heap(queue.begin(), queue.end(), greater);
                    continue;
                }
                ++seq.samples;
                Plan p;
                p.path.assign(chain.begin(), chain.begin() + left + 1);
                for (unsigned t = a; t != start; t = s[t].parent)
                    p.path.push_back(t);
                std::reverse(p.path.begin() + left + 1, p.path.end());
                p.path.insert(p.path.end(), chain.begin() + right, chain.end());
                if (!seq.unique(p))
                {
                    ++stats.duplicate;
                    continue;
                }
                if (p.path.size() > 768 || !ShipCorridor::Validate(p.path, f, v, chain.front(), chain.back()))
                {
                    ++stats.invalid;
                    continue;
                }
                ++stats.eligible;
                double cost = Sequence::score(p, f, v) + 12. * seq.reused(p, f);
                if (cost < rank)
                {
                    rank = cost;
                    stats.leave = left;
                    stats.join = right;
                    best = std::move(p);
                }
            }
        }
    }
    stats.limit = stats.visited >= budget;
    if (!best.path.empty())
    {
        best.reason = "ready";
        best.changed = best.targets = best.removed = 1;
        best.visited = stats.visited;
        seq.current = best.path;
        seq.seen.push_back(seq.current);
        seq.mode = "bridge";
    }
    return best;
}
} // namespace DirectRoute
