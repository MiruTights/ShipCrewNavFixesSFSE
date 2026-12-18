#pragma once
#include "smoothing/direct-route.h"
namespace BranchProgress
{
using namespace DirectRoute;

/** @brief Point used to compare candidate branches. */
using P = std::array<double, 3>;

/**
 * @brief Calculate the center of a navigation face.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param face Triangle index whose centroid is needed.
 */
inline P center(Faces f, Verts v, unsigned face)
{
    P p{};
    for (auto k : f[face].vertices)
    {
        p[0] += v[k].x / 3.;
        p[1] += v[k].y / 3.;
        p[2] += v[k].z / 3.;
    }
    return p;
}

/**
 * @brief Measure separation between branch positions.
 *
 * @param a First branch position.
 * @param b Second branch position.
 */
inline double dist(P a, P b)
{
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

/** @brief Location of a point relative to a route chain. */
struct Position
{
    bool valid{}, inside{};
    unsigned left{}, right{}, hops{};
    double fraction{}, score{}, advance{}, span{};
    P point{};
};
// Coordinates are indexed from 1 to match the legacy progress counter.
/**
 * @brief Locate the nearest relevant position along the chain.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param base Reference chain before the detour.
 * @param path Candidate chain to evaluate.
 * @param h Furthest reached index in the candidate chain.
 */
inline Position locate(Faces f, Verts v, const std::vector<unsigned> &base, const std::vector<unsigned> &path,
                       unsigned h)
{
    Position p{};
    if (h >= path.size() || base.empty())
        return p;
    auto index = [&](unsigned i) { return unsigned(std::find(base.begin(), base.end(), path[i]) - base.begin()); };
    unsigned l = h, r = h;
    while (l && index(l) == base.size())
        --l;
    while (r + 1 < path.size() && index(r) == base.size())
        ++r;
    unsigned a = index(l), b = index(r);
    if (a >= base.size() || b >= base.size() || b < a || (l != r && a == b))
        return p;
    for (unsigned j = l; j <= r; ++j)
    {
        if (path[j] >= f.size())
            return {};
        for (auto id : f[path[j]].vertices)
            if (id >= v.size())
                return {};
        auto q = center(f, v, path[j]);
        if (j == h)
            p.point = q;
        if (j > l)
            p.span += dist(q, center(f, v, path[j - 1]));
        if (j == h)
            p.advance = p.span;
    }
    if (!std::isfinite(p.span) || !std::isfinite(p.advance))
        return {};
    p.inside = l != r;
    p.left = a + 1;
    p.right = b + 1;
    p.hops = h - l;
    if (p.inside && p.span < .0001)
        return {};
    p.fraction = p.inside ? p.advance / p.span : 0.;
    p.score = p.left + p.fraction * (b - a);
    p.valid = true;
    return p;
}

/** @brief Comparison of progress offered by competing branches. */
struct Decision
{
    bool restore{}, grace{};
};

/**
 * @brief Compare branches using their advancement toward the goal.
 *
 * @param old Previous position on the reference corridor.
 * @param now Position reached by the candidate.
 * @param legacy Original comparison result.
 * @param used Whether the previous result has been used.
 */
inline Decision compare(const Position &old, const Position &now, bool legacy, bool used)
{
    if (!old.valid || !now.valid)
        return {legacy, false};
    if (now.score + .0001 >= old.score)
        return {};
    // Once per native search, allow a corrective pass within a real detour
    // when the next join would recover the lost ground.
    if (!used && now.inside && now.right > old.score && now.hops >= 2 && now.advance >= .25 && now.fraction >= .08)
        return {false, true};
    return {true, false};
}

/** @brief Possible stopping point for a usable prefix. */
struct Candidate
{
    unsigned index = UINT32_MAX, face = UINT32_MAX;
    P pos{};
    double radius{};
};
// Only identify a flat gathering point for a future native prefix trial.
// Incircle clearance is conservative. No movement, no publication.
/**
 * @brief Choose a prefix that advances through the available branch.
 *
 * @param f Mesh triangles and their neighbor links.
 * @param v Mesh vertices indexed by the faces.
 * @param path Ordered triangle indices along the corridor.
 * @param high Furthest reached corridor index.
 * @param radius Actor radius in meters.
 */
inline Candidate prefix(Faces f, Verts v, const std::vector<unsigned> &path, unsigned high, float radius)
{
    if (high >= path.size() || high < 4 || !(radius > 0 && radius < 1))
        return {};
    for (unsigned i = high - 1; i >= 2; --i)
    {
        auto t = path[i];
        if (t >= f.size() || (f[t].flags & 0x28))
            continue;
        auto &ids = f[t].vertices;
        if (ids[0] >= v.size() || ids[1] >= v.size() || ids[2] >= v.size())
            continue;
        auto &a = v[ids[0]], &b = v[ids[1]], &c = v[ids[2]];
        if (std::max({a.z, b.z, c.z}) - std::min({a.z, b.z, c.z}) > .08f)
            continue;
        double u = std::hypot(b.x - c.x, b.y - c.y), w = std::hypot(a.x - c.x, a.y - c.y),
               z = std::hypot(a.x - b.x, a.y - b.y);
        double den = u + w + z;
        if (!(den > 0))
            continue;
        double R = std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) / den;
        if (!(R >= radius + .03))
            continue;
        P q{(a.x * u + b.x * w + c.x * z) / den, (a.y * u + b.y * w + c.y * z) / den,
            (a.z * u + b.z * w + c.z * z) / den};
        if (std::isfinite(q[0]) && std::isfinite(q[1]) && std::isfinite(q[2]))
            return {i, t, q, R};
    }
    return {};
}
} // namespace BranchProgress
