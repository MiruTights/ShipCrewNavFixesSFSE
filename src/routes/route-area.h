
#pragma once
#include "runtime/addresses.h"
#include "routes/route-guard.h"
#include "mesh/seam-weld.h"
#include <cstring>
namespace RouteArea
{
using RouteGuard::Point;

/** @brief Identifiers used to compare route geometry across mesh updates. */
using Keys = std::vector<std::uint64_t>;

/** @brief Spatial bounds around the relevant route section. */
struct Box
{
    Point lo, hi;
};
// Include all intersecting triangle bounds, even faces newly added since capture.
// Per-leg signatures allow already traversed portions of the path to change.
/**
 * @brief Collect mesh evidence along a path.
 *
 * @param path Retained route points in traversal order.
 * @param v Mesh vertices indexed by the faces.
 * @param f Mesh triangles and their neighbor links.
 */
inline Keys Scan(std::span<const Point> path, std::span<const SeamWeld::Vertex> v,
                 std::span<const SeamWeld::Triangle> f)
{
    if (path.size() < 2 || path.size() > 96 || v.empty() || f.empty())
        return {};
    std::vector<Box> boxes(path.size() - 1);
    for (unsigned i = 0; i < boxes.size(); ++i)
        for (unsigned j = 0; j < 3; ++j)
        {
            float margin = j == 2 ? 1.25f : 1.f;
            boxes[i].lo[j] = std::min(path[i][j], path[i + 1][j]) - margin;
            boxes[i].hi[j] = std::max(path[i][j], path[i + 1][j]) + margin;
        }
    constexpr std::uint64_t seed = 14695981039346656037ull;
    Keys keys(boxes.size(), seed);
    for (unsigned n = 0; n < f.size(); ++n)
    {
        const auto &face = f[n];
        if (face.flags & 0x28)
            continue;
        Point low{1e30f, 1e30f, 1e30f}, high{-1e30f, -1e30f, -1e30f};
        for (auto id : face.vertices)
        {
            if (id >= v.size())
                return {};
            const Point a{v[id].x, v[id].y, v[id].z};
            for (unsigned j = 0; j < 3; ++j)
            {
                if (!std::isfinite(a[j]))
                    return {};
                low[j] = std::min(low[j], a[j]);
                high[j] = std::max(high[j], a[j]);
            }
        }
        for (unsigned i = 0; i < boxes.size(); ++i)
        {
            auto &b = boxes[i];
            if (high[2] < b.lo[2] || low[2] > b.hi[2] || high[0] < b.lo[0] || low[0] > b.hi[0] ||
                high[1] < b.lo[1] || low[1] > b.hi[1])
                continue;
            auto add = [&](const auto &data) {
                auto bytes = reinterpret_cast<const unsigned char *>(&data);
                for (unsigned k = 0; k < sizeof(data); ++k)
                    keys[i] = (keys[i] ^ bytes[k]) * 1099511628211ull;
            };
            add(n);
            add(face);
            for (auto id : face.vertices)
                add(v[id]);
        }
    }
    if (std::find(keys.begin(), keys.end(), seed) != keys.end())
        return {};
    return keys;
}

/**
 * @brief Compare the recorded and current route area keys.
 *
 * @param prior Previously recorded route area keys.
 * @param live Keys read from the current mesh.
 * @param edge First relevant path edge.
 */
inline bool Same(const Keys &prior, const Keys &live, unsigned edge)
{
    return edge < prior.size() && live.size() == prior.size() &&
           std::equal(prior.begin() + edge, prior.end(), live.begin() + edge);
}

/**
 * @brief Check whether a shortened route matches the recorded path.
 *
 * @param source Original route points.
 * @param path Shortened candidate route.
 */
inline bool Short(std::span<const Point> source, std::span<const Point> path)
{
    if (source.size() != 3 || (path.size() != 3 && path.size() != 4))
        return false;
    return RouteGuard::Distance(source[0], path.front()) <= .6f &&
           RouteGuard::Distance(source[0], path[path.size() - 3]) <= .12f &&
           RouteGuard::Distance(source[1], path[path.size() - 2]) <= .08f &&
           RouteGuard::Distance(source.back(), path.back()) <= .02f;
}
} // namespace RouteArea

namespace RouteArea
{
// Native updates can prepend a new start and two almost coincident tangent points.
// Only a short, local, forward prefix can differ. Match directly to an original
// smoothed solution, never chain the tolerances across generations.
/**
 * @brief Compare the shared prefix of two paths.
 *
 * @param source Saved route points.
 * @param active Currently installed points.
 * @param[out] tail Number of matching points at the end of both routes.
 * @param[out] reason Explanation when the prefix cannot be matched.
 */
inline unsigned PrefixMatch(std::span<const Point> source, std::span<const Point> active, unsigned &tail,
                            const char *&reason)
{
    tail = 0;
    auto fail = [&](const char *why) {
        reason = why;
        return 0u;
    };
    const unsigned n = unsigned(active.size()), m = unsigned(source.size());
    if (n < 7 || m < 7 || n > 256 || m > 256)
        return fail("size");
    while (tail < n && tail < m && RouteGuard::Distance(source[m - 1 - tail], active[n - 1 - tail]) <= .02f)
        ++tail;
    if (tail < 5 || n - tail > 4 || m - tail > 3)
        return fail("suffix");
    if (!(RouteGuard::Distance(source.front(), active.front()) <= 1.25f))
        return fail("start");
    float oldLength = 0, newLength = 0;
    for (unsigned j = 0; j < m - tail; ++j)
        oldLength += RouteGuard::Distance(source[j], source[j + 1]);
    if (!(oldLength <= 9.f))
        return fail("nonlocal");
    float prior = 0;
    for (unsigned i = 0; i < n - tail; ++i)
    {
        float best = RouteGuard::Distance(active[i], source.front()), at = 0, walk = 0;
        for (unsigned j = 0; j < m - tail; ++j)
        {
            auto a = source[j], b = source[j + 1];
            float len = RouteGuard::Distance(a, b);
            if (len < .0001f)
                continue;
            float dot = 0;
            for (unsigned c = 0; c < 3; ++c)
                dot += (active[i][c] - a[c]) * (b[c] - a[c]);
            float t = std::clamp(dot / (len * len), 0.f, 1.f);
            for (unsigned c = 0; c < 3; ++c)
                a[c] += (b[c] - a[c]) * t;
            float off = RouteGuard::Distance(a, active[i]);
            if (off < best)
            {
                best = off;
                at = walk + t * len;
            }
            walk += len;
        }
        if (!(best <= (i == 0 ? .65f : .45f)) || at + .12f < prior)
            return fail("deviation");
        prior = at;
        auto len = RouteGuard::Distance(active[i], active[i + 1]);
        if (!(len <= 5.f))
            return fail("long_leg");
        newLength += len;
    }
    if (!(newLength <= oldLength + 1.f && oldLength <= newLength + 1.5f))
        return fail("length");
    reason = "matched";
    return tail;
}
} // namespace RouteArea

namespace RouteArea
{
// Reacquire current arrays from a stable mesh identity. The first portal of
// the original A* chain can be behind the actor or removed by a later cut.
/**
 * @brief Refresh route evidence using the supplied live mesh reader.
 *
 * @param prior Recorded mesh stamp.
 * @param path Retained route points in traversal order.
 * @param baseline Saved per-edge geometry keys.
 * @param edge First edge of the remaining route.
 * @param read Reader for current mesh geometry.
 * @param[out] why Reason for the revalidation outcome.
 */
template <class Stamp, class Reader>
inline bool Refresh(const Stamp &prior, std::span<const Point> path, const Keys &baseline, unsigned edge,
                    Reader read, const char *&why)
{
    if (!prior.mesh || !prior.info ||
        (!baseline.empty() && (baseline.size() + 1 != path.size() || edge >= baseline.size())))
    {
        why = "missing_baseline";
        return false;
    }
    auto get = [&](std::uintptr_t address, auto &dst) { return read(address, &dst, sizeof(dst)); };
    auto header = [&](Stamp &s) {
        s.mesh = prior.mesh;
        return get(s.mesh + AL::abi.OffsetViewInfo, s.info) && s.info == prior.info &&
               get(s.info + AL::abi.OffsetMeshInfoIdentity, s.meshId) && s.meshId == prior.meshId &&
               get(s.mesh + AL::abi.OffsetViewVertexCount, s.vertexCount) && s.vertexCount &&
               s.vertexCount <= 65535 && get(s.mesh + AL::abi.OffsetViewFaceCount, s.faceCount) && s.faceCount &&
               s.faceCount <= 65535 && get(s.mesh + AL::abi.OffsetViewVertices, s.vertices) && s.vertices &&
               get(s.mesh + AL::abi.OffsetViewFaces, s.faces) && s.faces;
    };
    Stamp first{};
    if (!header(first))
    {
        why = "identity";
        return false;
    }
    std::vector<SeamWeld::Vertex> verts(first.vertexCount);
    std::vector<SeamWeld::Triangle> faces(first.faceCount);
    for (int pass = 0; pass < 2; ++pass)
    {
        if (!read(first.vertices, verts.data(), verts.size() * sizeof(verts[0])) ||
            !read(first.faces, faces.data(), faces.size() * sizeof(faces[0])))
        {
            why = "arrays";
            return false;
        }
        Stamp check{};
        if (!header(check) || check != first)
        {
            why = "unstable";
            return false;
        }
        if (baseline.empty())
        {
            auto hash = 14695981039346656037ull;
            auto add = [&](const auto &data) {
                auto *bytes = reinterpret_cast<const unsigned char *>(data.data());
                for (std::size_t i = 0; i < data.size() * sizeof(data[0]); ++i)
                    hash = (hash ^ bytes[i]) * 1099511628211ull;
            };
            add(verts);
            add(faces);
            if (hash != prior.hash)
            {
                why = "global_change";
                return false;
            }
            continue;
        }
        auto keys = Scan(path.subspan(edge), verts, faces);
        if (keys.size() != baseline.size() - edge ||
            !std::equal(keys.begin(), keys.end(), baseline.begin() + edge))
        {
            why = "local_change";
            return false;
        }
    }
    why = baseline.empty() ? "whole_verified" : "remaining_verified";
    return true;
}
} // namespace RouteArea
