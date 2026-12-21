#include "runtime/addresses.h"
#pragma once
#include "physics/physical-support.h"
#include <memory>
namespace Geometry
{
/** @brief Point in shape coordinates. */
using P = FloorOverlap::P;

/** @brief Transform used to place a collision shape. */
using M = HavokTransform::Matrix;
inline bool enabled = false, repairSurfaces = false;
/** @brief Incremental native indexing of verified floor repairs during finalization. */
inline bool indexSurfaces = false;
inline bool filterByShape = false, repairBeforeComponents = false;

/** @brief World and body identity used to reject stale geometry. */
struct BodyIdentity
{
    uintptr_t shape{};
    unsigned id{}, flags{};
    M matrix{};
};

/** @brief Evidence that a live shape supports an opening. */
struct SurfaceProof
{
    P center;
    float half;
    BodyIdentity body{};
};

/**
 * @brief Decide whether local shape data is usable.
 *
 * @param start Failure counter before the query.
 * @param end Failure counter after the query.
 * @param positives Number of positive shape matches.
 * @param supported Whether the geometry passed the support test.
 */
inline bool useLocalShape(unsigned start, unsigned end, unsigned positives, bool supported)
{
    return start == end && positives == 1 && supported;
}

/**
 * @brief Check whether sampled geometry supports the proposed fill.
 *
 * @param pts Convex shape points.
 * @param radius Shape radius.
 * @param m Transform into ship space.
 * @param pos Opening center.
 * @param half Half extent of the opening.
 */
inline bool supportsOpening(const std::vector<P> &pts, float radius, const M &m, P pos, float half)
{
    if (!(half > .30f && half < 3 && m[10] > .99999f && radius >= 0 && radius <= .04f) ||
        !HavokTransform::nearPoint(pos, HavokTransform::axis(m, 3), .012f))
        return false;
    auto level = [](auto g) { return g.hits == 25 && g.zMin >= -.012 && g.zMax <= .012; };
    if (!level(PhysicalSupport::convex(pts, radius, m, pos, half)))
        return false;
    // Check four axial extremes and corners of the usable core. Rounded rim
    // margins are bounded as in v57. Only a single convex top may support it.
    for (unsigned j = 0; j < 2; ++j)
        for (float sign : {-1.f, 1.f})
        {
            P p = pos;
            p[j] += sign * (half - .035f);
            if (!level(PhysicalSupport::convex(pts, radius, m, p, .001f)))
                return false;
        }
    return level(PhysicalSupport::convex(pts, radius, m, pos, (half - std::min(.10f, half * .125f)) / .88f));
}

/** @brief Child shape and placement within a compound. */
struct Child
{
    std::array<float, 4> q;
    P translation;
    unsigned flags;
    P scale;
    unsigned info;
    uintptr_t shape, extra;
};
static_assert(sizeof(Child) == 64 && offsetof(Child, shape) == 48);

/**
 * @brief Apply a shape transform to a point.
 *
 * @param c Child shape placement.
 * @param p Point in child coordinates.
 */
inline bool transform(const Child &c, P &p)
{
    auto [x, y, z, w] = c.q;
    if (!(std::abs(x * x + y * y + z * z + w * w - 1) < .002f))
        return false;
    P q{x, y, z};
    for (int j = 0; j < 3; j++)
    {
        if (!(std::abs(c.scale[j]) >= .01 && std::abs(c.scale[j]) <= 20))
            return false;
        p[j] *= c.scale[j];
    }
    auto t = FloorOverlap::cross(q, p), u = FloorOverlap::cross(q, t);
    for (int j = 0; j < 3; j++)
    {
        p[j] += 2 * (w * t[j] + u[j]) + c.translation[j];
        if (!(std::abs(p[j]) < 100))
            return false;
    }
    return true;
}

/** @brief Convex hull data extracted from the physics shape. */
struct Hull
{
    std::vector<P> points;
    float radius{};
    bool boundsOnly{};
};

/** @brief Decoded collision geometry for support and obstacle tests. */
struct Geometry
{
    bool hasLod = false, recovery = false;
    FloorOverlap::Entry mesh{};
    std::vector<Hull> hulls;
    unsigned nodes{}, children{};
    Child first{};
    uintptr_t firstType{};
};

/**
 * @brief Read shape geometry through the supplied bounded reader.
 *
 * @param[in,out] g Destination for decoded shape data.
 * @param read Callback for reading native memory.
 * @param image Image base for resolving shape types.
 * @param shape Native shape address.
 * @param depth Current compound nesting depth.
 */
template <class Reader>
const char *decode(Geometry &g, Reader read, uintptr_t image, uintptr_t shape, unsigned depth = 0)
{
    if (shape < 65536 || depth > 5 || ++g.nodes > 48)
        return "limit";
    auto get = [&](uintptr_t addr, auto &x) { return addr > 65535 && read(addr, &x, sizeof(x)); };
    uintptr_t vt{};
    if (!get(shape, vt))
        return "unreadable";
    if (vt == image + AL::at<294615>)
    {
        PackGeometry::Mesh m;
        auto result = PackGeometry::Decode(m, read, 0, 0, image, true, false, true, shape, g.recovery);
        // Recovery-only conservative blocker. Never invent support from missing primitives.
        if (g.recovery && m.tree &&
            (std::string_view(result) == "shared" || std::string_view(result) == "faces" ||
             std::string_view(result) == "extent" || std::string_view(result) == "arrays" ||
             (std::string_view(result) == "ok" && g.mesh.tris.size() + m.faces.size() > 4096)))
        {
            P lo{}, hi{};
            uintptr_t again{};
            if (!get(m.tree + 48, lo) || !get(m.tree + 64, hi) || !get(shape + 0x40, again) || again != m.tree)
                return "bounds_changed";
            for (int k = 0; k < 3; k++)
                if (!(lo[k] <= hi[k] && lo[k] > -64 && hi[k] < 64))
                    return "bounds_invalid";
            Hull box;
            box.boundsOnly = true;
            for (int bits = 0; bits < 8; bits++)
                box.points.push_back(
                    {bits & 1 ? hi[0] : lo[0], bits & 2 ? hi[1] : lo[1], bits & 4 ? hi[2] : lo[2]});
            g.hulls.push_back(std::move(box));
            return "ok";
        }

        if (std::string_view(result) != "ok")
            return result;
        if (g.mesh.tris.size() + m.faces.size() > 4096)
            return "faces";
        g.mesh.tris.insert(g.mesh.tris.end(), m.faces.begin(), m.faces.end());
    }
    else if (vt == image + AL::at<299459> || vt == image + AL::at<299465>)
    {
        // hknpConvexShape constructor 0x3041D00: relative byte displacement + packed float3.
        std::array<unsigned, 2> block{}, after{};
        Hull h;
        if (!get(shape + 0x3c, block) || !get(shape + 0x20, h.radius) || !(h.radius >= 0 && h.radius < 1) ||
            block[0] < 8 || block[0] > 4096 || block[0] % 4 || block[1] < 4 || block[1] > 256)
            return "convex_header";
        h.points.resize(block[1]);
        if (!read(shape + 0x3c + block[0], h.points.data(), block[1] * 12) || !get(shape + 0x3c, after) ||
            block != after)
            return "convex_changed";
        for (auto p : h.points)
            for (float x : p)
                if (!(std::abs(x) < 100))
                    return "convex_vertex";
        g.hulls.push_back(std::move(h));
    }
    else if (vt == image + AL::at<296814>)
    {
        uintptr_t child{}, again{};
        P scale{}, bias{};
        if (!get(shape + 0x38, child) || !child || !get(shape + 0x40, scale) || !get(shape + 0x50, bias))
            return "scaled_header";
        auto first = g.hulls.size(), nt = g.mesh.tris.size();
        auto r = decode(g, read, image, child, depth + 1);
        if (std::string_view(r) != "ok")
            return r;
        if (g.hulls.size() == first || g.mesh.tris.size() != nt)
            return "scaled_type";
        for (auto i = first; i < g.hulls.size(); i++)
        {
            auto &hull = g.hulls[i];
            hull.radius = 0;
            if (!get(shape + 0x20, hull.radius) || !(hull.radius >= 0 && hull.radius < 1))
                return "radius";
            for (auto &p : hull.points)
                for (int j = 0; j < 3; j++)
                {
                    p[j] = scale[j] * p[j] + bias[j];
                    if (!(std::abs(p[j]) < 100 && std::abs(scale[j]) > .0001))
                        return "scaled_bounds";
                }
        }
        if (!get(shape + 0x38, again) || again != child)
            return "scaled_changed";
    }
    else if (vt == image + AL::at<295172>)
    {
        g.hasLod = true;
        // First populated LOD for observation only. Never merge alternate representations.
        std::array<uintptr_t, 8> slots{}, again{};
        if (!get(shape + 0x40, slots))
            return "lod_header";
        auto it = std::find_if(slots.begin(), slots.end(), [](auto s) { return s != 0; });
        if (it == slots.end())
            return "lod_empty";
        auto r = decode(g, read, image, *it, depth + 1);
        if (std::string_view(r) != "ok")
            return r;
        if (!get(shape + 0x40, again) || again != slots)
            return "lod_changed";
    }
    else if (vt == image + AL::at<299268>)
    {
        PackGeometry::Array a{}, after{};
        if (!get(shape + 0x40, a) || !a.count || a.count > 64 || a.count > (a.capacity & 0x3fffffff) ||
            a.data < 65536)
            return "compound_header";
        std::vector<Child> children(a.count);
        if (!read(a.data, children.data(), a.count * sizeof(Child)))
            return "children";
        unsigned used = 0;
        for (auto &c : children)
        {
            if (!c.shape)
                continue;
            if (!g.children++)
            {
                g.first = c;
                uintptr_t t{};
                if (get(c.shape, t))
                    g.firstType = t - image;
            }
            ++used;
            auto start = g.mesh.tris.size(), hs = g.hulls.size();
            auto reason = decode(g, read, image, c.shape, depth + 1);
            if (std::string_view(reason) != "ok")
                return reason;
            for (size_t i = start; i < g.mesh.tris.size(); i++)
                for (auto &p : g.mesh.tris[i])
                    if (!transform(c, p))
                        return "child_transform";
            for (size_t i = hs; i < g.hulls.size(); i++)
            {
                auto &h = g.hulls[i];
                for (auto &p : h.points)
                    if (!transform(c, p))
                        return "child_transform";
                if (h.radius && (c.scale[0] != c.scale[1] || c.scale[0] != c.scale[2]))
                    return "nonuniform_radius";
                h.radius *= std::abs(c.scale[0]);
            }
        }
        if (!used)
            return "empty";
        if (!get(shape + 0x40, after) || a.data != after.data || a.count != after.count)
            return "compound_changed";
        std::vector<Child> verify(a.count);
        if (!read(a.data, verify.data(), a.count * sizeof(Child)) ||
            memcmp(verify.data(), children.data(), a.count * sizeof(Child)))
            return "child_changed";
    }
    else
        return "unsupported";
    uintptr_t check{};
    return get(shape, check) && check == vt ? "ok" : "changed";
}

/** @brief Location associated with a geometry query. */
struct Site
{
    P pos, x, y;
    uintptr_t box{};
};

/** @brief Geometry retained for a set of related queries. */
struct Scene
{
    std::vector<Site> cuts;
    std::vector<SeamWeld::Vertex> verts;
    std::vector<SeamWeld::Triangle> faces;
};
} // namespace Geometry
