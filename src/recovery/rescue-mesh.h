// Rank nearby landing points by connectivity and distance. A nearby isolated face is not enough to let an
// actor walk away.
#pragma once
#include "recovery/recovery-policy.h"
namespace RescuePoint
{
/** @brief Vertex layout shared with the assembled mesh. */
using V = SeamWeld::Vertex;

/** @brief Native triangle layout used for connectivity checks. */
using T = SeamWeld::Triangle;

/** @brief Position used for local landing calculations. */
struct P
{
    float x{}, y{}, z{};

    /**
     * @brief Add a displacement to a position.
     *
     * @param q Displacement to add.
     */
    P operator+(P q) const
    {
        return {x + q.x, y + q.y, z + q.z};
    }

    /**
     * @brief Compute the displacement between positions.
     *
     * @param q Position to subtract.
     */
    P operator-(P q) const
    {
        return {x - q.x, y - q.y, z - q.z};
    }

    /**
     * @brief Scale a displacement by a scalar.
     *
     * @param v Scalar applied to each coordinate.
     */
    P operator*(float v) const
    {
        return {x * v, y * v, z * v};
    }

    /**
     * @brief Compute the scalar product of two displacements.
     *
     * @param q Vector paired with this point.
     */
    float dot(P q) const
    {
        return x * q.x + y * q.y + z * q.z;
    }

    /** @brief Measure squared length without a square root. */
    float sq() const
    {
        return dot(*this);
    }
};

/**
 * @brief Extract coordinates from a mesh vertex.
 *
 * @param v Mesh vertex to convert.
 */
inline P vertex(V v)
{
    return {v.x, v.y, v.z};
}

/**
 * @brief Find the nearest point along an edge.
 *
 * @param p Query position.
 * @param a First edge endpoint.
 * @param b Second edge endpoint.
 */
inline P line(P p, P a, P b)
{
    auto u = b - a;
    return a + u * std::clamp((p - a).dot(u) / std::max(u.sq(), 1.e-15f), 0.f, 1.f);
}

/**
 * @brief Project a position onto a triangle or its closest boundary.
 *
 * @param p Query position.
 * @param a First triangle vertex.
 * @param b Second triangle vertex.
 * @param c Third triangle vertex.
 */
inline P closest(P p, P a, P b, P c)
{
    auto u = b - a, v = c - a, w = p - a;
    float d = u.sq() * v.sq() - u.dot(v) * u.dot(v);
    if (d > 1.e-12f)
    {
        float s = (w.dot(u) * v.sq() - w.dot(v) * u.dot(v)) / d;
        float t = (w.dot(v) * u.sq() - w.dot(u) * u.dot(v)) / d;
        if (s >= 0 && t >= 0 && s + t <= 1)
            return a + u * s + v * t;
    }
    auto best = line(p, a, b);
    for (P x : {line(p, b, c), line(p, c, a)})
        if ((x - p).sq() < (best - p).sq())
            best = x;
    return best;
}

/** @brief Nearest surface point and its face identity. */
struct Hit
{
    unsigned face = UINT32_MAX;
    P q{};
    float dist = 1e9f, clearance{};
    bool normal{};
};

/** @brief Boundary segment used to measure landing clearance. */
struct Edge
{
    P a, b;
};
} // namespace RescuePoint

#include <cwchar>
#include <cstring>
#include <memory>
#include <mutex>
namespace Rescue
{
using namespace RescuePoint;

inline bool localEnabled = false;
inline float radiusMeters = 2.f;

/**
 * @brief Parse the local search radius in meters with range checks.
 *
 * @param text Radius setting in meters as read from the INI.
 */
inline float parseRadius(const wchar_t *text)
{
    if (!text)
        return 2.f;
    wchar_t *tail{};
    auto x = std::wcstof(text, &tail);
    return tail != text && !*tail && x >= .5f && x <= 3.f ? x : 2.f;
}

/**
 * @brief Compute an oriented area for the projection test.
 *
 * @param a First vector in the horizontal plane.
 * @param b Second vector in the horizontal plane.
 */
inline P cross(P a, P b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

/** @brief One connected set of usable triangles. */
struct Part
{
    double area{};
    unsigned count{};
    float low = 1e8f, high = -1e8f;
};

/** @brief Component membership and statistics for the mesh. */
struct Groups
{
    std::vector<unsigned> label;
    std::vector<Part> parts{Part{}};
    unsigned main{};
};

/**
 * @brief Reject invalid or excluded faces before traversal.
 *
 * @param f Face to validate.
 * @param v Mesh vertices indexed by the faces.
 */
inline bool usable(const T &f, std::span<const V> v)
{
    if (!RecoveryPolicy::valid(f, v))
        return false;
    auto [i, j, k] = f.vertices;
    auto n = cross(vertex(v[j]) - vertex(v[i]), vertex(v[k]) - vertex(v[i]));
    return std::isfinite(n.sq()) && std::abs(n.z) > 1e-8f;
}

/**
 * @brief Check adjacency between two walkable faces.
 *
 * @param i Source face index.
 * @param side Local side index from zero to two.
 * @param v Mesh vertices indexed by the faces.
 * @param t Mesh triangles and their neighbor links.
 * @param width Minimum traversable edge width in meters.
 */
inline bool linked(unsigned i, unsigned side, std::span<const V> v, std::span<const T> t, float width)
{
    auto &f = t[i];
    auto n = f.neighbors[side];
    if (n >= t.size() || n == i || (f.flags & (1u << side)) || !usable(t[n], v))
        return false;
    auto x = vertex(v[f.vertices[side]]), y = vertex(v[f.vertices[(side + 1) % 3]]);
    if ((x - y).sq() < width * width)
        return false;
    auto &other = t[n];
    for (unsigned k = 0; k < 3; ++k)
        if (other.neighbors[k] == i && !(other.flags & (1u << k)))
        {
            auto a = vertex(v[other.vertices[k]]), b = vertex(v[other.vertices[(k + 1) % 3]]);
            if ((x - b).sq() < .0001f && (y - a).sq() < .0001f && (a - b).sq() >= width * width)
                return true;
        }
    return false;
}

/**
 * @brief Group walkable faces by connectivity.
 *
 * @param v Mesh vertices indexed by the faces.
 * @param t Mesh triangles and their neighbor links.
 * @param width Minimum traversable edge width in meters.
 */
inline Groups components(std::span<const V> v, std::span<const T> t, float width)
{
    Groups g;
    g.label.resize(t.size());
    std::vector<unsigned> q;
    for (unsigned seed = 0; seed < t.size(); ++seed)
    {
        if (g.label[seed] || !usable(t[seed], v))
            continue;
        auto id = unsigned(g.parts.size());
        g.parts.emplace_back();
        auto &p = g.parts.back();
        q.clear();
        q.push_back(seed);
        g.label[seed] = id;
        for (size_t j = 0; j < q.size(); ++j)
        {
            auto i = q[j];
            auto &f = t[i];
            auto [a, b, c] = f.vertices;
            p.area += .5 * std::sqrt(cross(vertex(v[b]) - vertex(v[a]), vertex(v[c]) - vertex(v[a])).sq());
            ++p.count;
            for (unsigned k = 0; k < 3; ++k)
            {
                auto z = v[f.vertices[k]].z;
                p.low = std::min(p.low, z);
                p.high = std::max(p.high, z);
                auto n = f.neighbors[k];
                if (n < t.size() && !g.label[n] && linked(i, k, v, t, width))
                {
                    g.label[n] = id;
                    q.push_back(n);
                }
            }
        }
        if (p.area > g.parts[g.main].area)
            g.main = id;
    }
    return g;
}

/** @brief Connectivity analysis retained for candidate selection. */
struct Map
{
    uintptr_t mesh{};
    float width{};
    std::vector<V> v;
    std::vector<T> t;
    Groups raw, normal, adaptive;
};
inline std::mutex mutex;
inline std::shared_ptr<const Map> saved;

/**
 * @brief Analyze the current mesh and identify the main walkable region.
 *
 * @param mesh Navigation mesh address.
 * @param v Mesh vertices indexed by the faces.
 * @param t Mesh triangles and their neighbor links.
 * @param width Minimum traversable edge width in meters.
 * @param[out] reuse Whether the cached connectivity analysis was reused.
 */
inline std::shared_ptr<const Map> analyze(uintptr_t mesh, std::span<const V> v, std::span<const T> t, float width,
                                          bool &reuse)
{
    reuse = false;
    {
        std::lock_guard lock(mutex);
        if (saved && saved->mesh == mesh && saved->width == width && saved->v.size() == v.size() &&
            saved->t.size() == t.size() && !std::memcmp(saved->v.data(), v.data(), v.size_bytes()) &&
            !std::memcmp(saved->t.data(), t.data(), t.size_bytes()))
        {
            reuse = true;
            return saved;
        }
    }
    auto m = std::make_shared<Map>();
    m->mesh = mesh;
    m->width = width;
    m->v.assign(v.begin(), v.end());
    m->t.assign(t.begin(), t.end());
    m->raw = components(v, t, 0);
    m->normal = components(v, t, width);
    m->adaptive = components(v, t, std::min(.05f, width));
    // Select the widest connected core inside the dominant physical region.
    for (auto *g : {&m->normal, &m->adaptive})
    {
        g->main = 0;
        for (size_t i = 0; i < t.size(); ++i)
            if (m->raw.label[i] == m->raw.main && g->parts[g->label[i]].area > g->parts[g->main].area)
                g->main = g->label[i];
    }
    std::lock_guard lock(mutex);
    saved = m;
    return m;
}

/** @brief Possible recovery point with its distance and clearance evidence. */
struct Candidate
{
    P point{};
    unsigned face{};
    float dist{}, gap{};
    bool normal{};
};

/** @brief Constraints for the local landing search. */
struct Options
{
    std::vector<Candidate> choices;
};

/**
 * @brief Rank nearby points on usable connected surfaces for physical validation.
 *
 * @param m Mesh connectivity and component membership.
 * @param actor Actor position around which to search.
 */
inline Options candidates(const Map &m, P actor)
{
    Options r;
    auto &v = m.v;
    auto &t = m.t;
    std::vector<unsigned> local;
    std::vector<Edge> walls;
    for (unsigned i = 0; i < t.size(); i++)
    {
        if (!m.raw.label[i])
            continue;
        auto &f = t[i];
        auto [ia, ib, ic] = f.vertices;
        auto a = vertex(v[ia]), b = vertex(v[ib]), c = vertex(v[ic]);
        if (m.raw.label[i] != m.raw.main)
            continue;
        bool normal = m.normal.label[i] == m.normal.main;
        if (!normal && m.adaptive.label[i] != m.adaptive.main)
            continue;
        if ((closest(actor, a, b, c) - actor).sq() <= radiusMeters * radiusMeters)
            local.push_back(i);
        for (unsigned k = 0; k < 3; ++k)
        {
            if (linked(i, k, v, t, 0))
                continue;
            auto x = vertex(v[f.vertices[k]]), y = vertex(v[f.vertices[(k + 1) % 3]]);
            if ((line(actor, x, y) - actor).sq() < (radiusMeters + 1) * (radiusMeters + 1))
                walls.push_back({x, y});
        }
    }

    if (local.size() > 768 || walls.size() > 768)
    {

        return r;
    }
    std::vector<Candidate> pool;
    for (auto i : local)
    {
        auto [ia, ib, ic] = t[i].vertices;
        auto a = vertex(v[ia]), b = vertex(v[ib]), c = vertex(v[ic]);
        auto consider = [&](P q) {
            auto delta = q - actor;
            float d = std::sqrt(delta.sq());
            if (!(d >= .1f && d <= radiusMeters && std::abs(delta.z) <= 1.5f))
                return;

            float gap = 4.f;
            for (auto edge : walls)
            {
                auto x = edge.a, y = edge.b;
                if (std::min(x.z, y.z) > q.z + .5f || std::max(x.z, y.z) < q.z - .5f)
                    continue;
                x.z = y.z = q.z;
                gap = std::min(gap, (line(q, x, y) - q).sq());
                if (gap < .381f * .381f)
                    return;
            }
            pool.push_back({q, i, d, std::sqrt(gap), m.normal.label[i] == m.normal.main});
        };
        consider(closest(actor, a, b, c));
        consider((a + b + c) * (1.f / 3));
        for (int j = 0; j <= 8; j++)
            for (int k = 0; j + k <= 8; ++k)
                consider(a + (b - a) * (j / 8.f) + (c - a) * (k / 8.f));
    }
    std::sort(pool.begin(), pool.end(), [](const Candidate &a, const Candidate &b) {
        return a.normal != b.normal ? a.normal : a.dist < b.dist;
    });
    for (auto x : pool)
    {
        if (std::none_of(r.choices.begin(), r.choices.end(),
                         [&](auto y) { return (x.point - y.point).sq() < .0144f; }))
            r.choices.push_back(x);
        if (r.choices.size() >= 24)
            break;
    }
    return r;
}
} // namespace Rescue
