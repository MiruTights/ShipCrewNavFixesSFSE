// Split a long boundary edge only where shorter edges match it. Rebuild adjacency after edits so the next
// plan sees current neighbors.
#include "mesh/seam-weld.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace SeamWeld
{
namespace
{
constexpr auto kNoNeighbor = std::numeric_limits<std::uint16_t>::max();
constexpr auto kCutOrDeleted = 0x2028U;
constexpr double kLineTolerance = 0.001;
constexpr double kMinLength = 0.014;

/** @brief Coordinates used by the seam geometry tests. */
using Point = std::array<double, 3>;

/** @brief Oriented boundary edge considered for welding. */
struct Edge
{
    std::uint16_t triangle;
    std::uint8_t side;
    std::uint16_t from, to, third;
};

/** @brief Proposed subdivision of one edge against matching shorter edges. */
struct Plan
{
    Edge longEdge;
    std::vector<Edge> shortEdges;
    std::vector<std::uint16_t> touched;
    std::optional<std::uint8_t> outerReverseSide;
    double overlapMeters = 0;
    bool keepLast = false;
};

/**
 * @brief Subtract point coordinates to form a displacement.
 *
 * @param a Vertex at the head of the displacement.
 * @param b Vertex at its origin.
 */
Point Delta(const Vertex &a, const Vertex &b)
{
    return {double(a.x) - b.x, double(a.y) - b.y, double(a.z) - b.z};
}

/**
 * @brief Project one vector onto another without normalization.
 *
 * @param a Left vector.
 * @param b Right vector.
 */
double Dot(const Point &a, const Point &b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/**
 * @brief Compute the oriented cross product of two displacements.
 *
 * @param a First oriented vector.
 * @param b Second oriented vector.
 */
Point Cross(const Point &a, const Point &b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

/**
 * @brief Extract the directed edge and opposite vertex for a triangle side.
 *
 * @param triangles Mesh triangles and their neighbor links.
 * @param triangle Index of the incident triangle.
 * @param side Local side index from zero to two.
 */
Edge Side(std::span<const Triangle> triangles, std::uint16_t triangle, std::uint8_t side)
{
    const auto &v = triangles[triangle].vertices;
    return {triangle, side, v[side], v[(side + 1) % 3], v[(side + 2) % 3]};
}

/**
 * @brief Check face indices before reading vertex coordinates.
 *
 * @param triangle Face whose vertex indices need validation.
 * @param vertices Mesh vertices indexed by the faces.
 */
bool ValidVertices(const Triangle &triangle, std::span<const Vertex> vertices)
{
    return std::ranges::all_of(triangle.vertices, [&](auto index) {
        if (index >= vertices.size())
        {
            return false;
        }
        const auto &v = vertices[index];
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    });
}

/**
 * @brief Find the opposite orientation of a shared edge.
 *
 * @param mesh Mesh triangles and their neighbor links.
 * @param edge Oriented side whose reciprocal link is required.
 * @param preserved Allow a live generated neighbor only if it retains its existing triangle ID.
 */
std::optional<std::uint8_t> ReverseSide(std::span<const Triangle> mesh, const Edge &edge, bool preserved = false)
{
    const auto neighbor = mesh[edge.triangle].neighbors[edge.side];
    if (neighbor >= mesh.size() || neighbor == edge.triangle ||
        (mesh[neighbor].flags & kCutOrDeleted && !(preserved && mesh[neighbor].flags == 0x2000U)))
    {
        return std::nullopt;
    }
    for (std::uint8_t side = 0; side < 3; ++side)
    {
        const auto other = Side(mesh, neighbor, side);
        if (other.from == edge.to && other.to == edge.from && !(mesh[neighbor].flags & (1U << side)) &&
            mesh[neighbor].neighbors[side] == edge.triangle)
        {
            return side;
        }
    }
    return std::nullopt;
}

/**
 * @brief Extract coordinates from a mesh vertex.
 *
 * @param p Vertex to convert.
 */
Point XYZ(const Vertex &p)
{
    return {p.x, p.y, p.z};
}

/**
 * @brief Check point containment in the horizontal projection.
 *
 * @param p Point to test in the horizontal plane.
 * @param a First triangle vertex.
 * @param b Second triangle vertex.
 * @param c Third triangle vertex.
 */
bool InsideXY(const Point &p, const Vertex &a, const Vertex &b, const Vertex &c)
{
    const auto left = [&](const Vertex &x, const Vertex &y) {
        return (double(y.x) - x.x) * (p[1] - x.y) - (double(y.y) - x.y) * (p[0] - x.x);
    };
    return left(a, b) >= -1.e-8 && left(b, c) >= -1.e-8 && left(c, a) >= -1.e-8;
}

/**
 * @brief Prove that the two boundary pieces belong to one live fan around their shared vertex.
 *
 * @param vertices Unmodified vertex positions.
 * @param faces Current topology before subdivision.
 * @param left First short edge in long-edge order.
 * @param right Next short edge in long-edge order.
 * @param a Start of the long edge, also the reference floor elevation.
 * @param axis Direction from the start to the end of the long edge.
 * @param[in,out] plan Reserve interior faces so a concurrent plan cannot invalidate this proof.
 * @param[in,out] cover Faces allowed to cover the strip removed by subdivision.
 */
bool FollowFan(std::span<const Vertex> vertices, std::span<const Triangle> faces, const Edge &left,
               const Edge &right, const Vertex &a, const Point &axis, Plan &plan,
               std::vector<std::uint16_t> &cover)
{
    const auto joint = left.from;
    auto spoke = Side(faces, left.triangle, (left.side + 2) % 3);
    // Cross only reciprocal edges incident to this joint. Do not jump between disconnected islands.
    for (unsigned step = 0; step < 16; ++step)
    {
        const auto reverse = ReverseSide(faces, spoke);
        if (!reverse || spoke.to != joint)
            return false;
        const auto id = faces[spoke.triangle].neighbors[spoke.side];
        if (id == right.triangle)
            return *reverse == (right.side + 1) % 3;
        const auto &face = faces[id];
        if (face.flags || !ValidVertices(face, vertices) ||
            std::ranges::find(plan.touched, id) != plan.touched.end())
            return false;
        const auto radial = Side(faces, id, *reverse);
        const auto &pivot = vertices[joint];
        const auto &u = vertices[radial.to];
        const auto &v = vertices[radial.third];
        // Interior spokes point away from the long face. Bound slope and reject folded fans.
        const auto n = Cross(Delta(u, pivot), Delta(v, pivot));
        if (std::abs(u.z - a.z) > .003 || std::abs(v.z - a.z) > .003 || n[2] <= 1.e-5 ||
            n[2] < .995 * std::sqrt(Dot(n, n)) || Cross(axis, Delta(u, a))[2] >= -1.e-8 ||
            Cross(axis, Delta(v, a))[2] >= -1.e-8)
            return false;
        cover.push_back(id);
        plan.touched.push_back(id);
        spoke = Side(faces, id, (*reverse + 2) % 3);
    }
    return false;
}

/**
 * @brief Measure coverage where the two sides of a seam overlap.
 *
 * @param vertices Mesh vertices indexed by the faces.
 * @param faces Mesh triangles and their neighbor links.
 * @param[in,out] plan Subdivision and all faces that must remain stable during the edit.
 */
bool CoveredOverlap(std::span<const Vertex> vertices, std::span<const Triangle> faces, Plan &plan)
{
    const auto &edge = plan.longEdge;
    const auto &a = vertices[edge.from];
    const auto &b = vertices[edge.to];
    const auto &c = vertices[edge.third];
    // Near-level, inward overlap only. Removed XY strips must already be covered by the opposing live faces.
    // Existing vertex positions stay unchanged; at new fan vertices the old plane may differ by at most 3 mm.
    const auto normal = Cross(Delta(b, a), Delta(c, a));
    if (normal[2] < .98 * std::sqrt(Dot(normal, normal)))
        return false;
    const auto axis = Delta(b, a);
    std::vector<std::uint16_t> cover;
    const Edge *previous = nullptr;
    for (const auto &part : plan.shortEdges)
    {
        const auto &face = faces[part.triangle];
        for (auto v : face.vertices)
            if (std::abs(vertices[v].z - a.z) > .003F)
                return false;
        const auto &u = vertices[part.to];
        const auto &v = vertices[part.from];
        if (std::abs(Dot(normal, Delta(u, a))) > .003 * normal[2] ||
            std::abs(Dot(normal, Delta(v, a))) > .003 * normal[2])
            return false;
        if (!InsideXY(XYZ(u), a, b, c) || !InsideXY(XYZ(v), a, b, c) ||
            Cross(Delta(v, u), Delta(c, u))[2] <= 1.e-8)
            return false;
        if (Cross(axis, Delta(vertices[part.third], a))[2] >= -1.e-8)
            return false;
        if (previous && !FollowFan(vertices, faces, *previous, part, a, axis, plan, cover))
            return false;
        previous = &part;
        cover.push_back(part.triangle);
    }
    // Clip the entire original edge against this connected patch, including intermediate faces.
    std::vector<std::pair<double, double>> intervals;
    for (auto id : cover)
    {
        const auto &face = faces[id];
        double lo = 0, hi = 1;
        for (unsigned side = 0; side < 3 && lo <= hi; ++side)
        {
            const auto &u = vertices[face.vertices[side]];
            const auto &v = vertices[face.vertices[(side + 1) % 3]];
            const auto e = Delta(v, u);
            const auto q = Delta(a, u);
            const double c0 = e[0] * q[1] - e[1] * q[0], d = e[0] * axis[1] - e[1] * axis[0];
            if (std::abs(d) < 1.e-14)
            {
                if (c0 < -1.e-8)
                    hi = -1;
            }
            else if (d > 0)
                lo = std::max(lo, -c0 / d);
            else
                hi = std::min(hi, -c0 / d);
        }
        if (lo <= hi)
            intervals.emplace_back(lo, hi);
    }
    std::ranges::sort(intervals);
    double through = 0;
    for (auto [lo, hi] : intervals)
    {
        if (lo > through + 1.e-8)
            return false;
        through = std::max(through, hi);
    }
    return through >= 1. - 1.e-8;
}

/**
 * @brief Test whether a short boundary segment fits a longer edge.
 *
 * @param vertices Mesh vertices indexed by the faces.
 * @param triangles Mesh triangles and their neighbor links.
 * @param endingAt Boundary edges grouped by their terminal vertex.
 * @param longEdge Unsplit edge to match.
 * @param maxOverlapMeters Additional overlap allowed when matching seams, in meters.
 */
std::optional<Plan> Match(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
                          const std::vector<std::vector<Edge>> &endingAt, const Edge &longEdge,
                          double maxOverlapMeters)
{
    const auto &origin = vertices[longEdge.from];
    const auto axis = Delta(vertices[longEdge.to], origin);
    const auto length = std::sqrt(Dot(axis, axis));
    if (length < 2 * kMinLength || endingAt[longEdge.from].empty())
    {
        return std::nullopt;
    }
    const auto longNormal = Cross(axis, Delta(vertices[longEdge.third], origin));
    if (longNormal[2] < 1e-5)
    {
        return std::nullopt;
    }
    const auto project = [&](std::uint16_t index) { return Dot(Delta(vertices[index], origin), axis) / length; };

    Plan plan{longEdge, {}, {longEdge.triangle}, std::nullopt};
    auto current = longEdge.from;
    double progress = 0;
    while (current != longEdge.to)
    {
        const Edge *next = nullptr;
        double nextProgress = 0;
        for (const auto &edge : endingAt[current])
        {
            if (edge.triangle == longEdge.triangle)
            {
                continue;
            }
            const auto along = project(edge.from);
            const auto relative = Delta(vertices[edge.from], origin);
            const auto offAxis = Cross(axis, relative);
            const double offset = std::sqrt(Dot(offAxis, offAxis)) / length;
            if (along - progress < kMinLength || along > length + kLineTolerance ||
                offset > std::max(kLineTolerance, maxOverlapMeters))
                continue;
            if (offset > kLineTolerance &&
                !InsideXY(XYZ(vertices[edge.from]), origin, vertices[longEdge.to], vertices[longEdge.third]))
                continue;
            const auto normal = Cross(Delta(vertices[edge.to], vertices[edge.from]),
                                      Delta(vertices[edge.third], vertices[edge.from]));
            constexpr double minNormalDot = 0.995;
            if (normal[2] < 1e-5 ||
                Dot(normal, longNormal) <
                    minNormalDot * std::sqrt(Dot(normal, normal) * Dot(longNormal, longNormal)))
            {
                continue;
            }
            if (next || triangles[edge.triangle].flags != 0 ||
                (current == longEdge.from && edge.from == longEdge.to))
            {
                return std::nullopt;
            }
            next = &edge;
            nextProgress = along;
        }
        if (!next || std::ranges::find(plan.touched, next->triangle) != plan.touched.end())
        {
            return std::nullopt;
        }
        plan.shortEdges.push_back(*next);
        plan.touched.push_back(next->triangle);
        current = next->from;
        progress = nextProgress;
        const auto off = Cross(axis, Delta(vertices[current], origin));
        plan.overlapMeters = std::max(plan.overlapMeters, std::sqrt(Dot(off, off)) / length);
    }
    if (plan.shortEdges.size() < 2)
    {
        return std::nullopt;
    }

    if (plan.overlapMeters > kLineTolerance && !CoveredOverlap(vertices, triangles, plan))
        return std::nullopt;
    const auto &face = triangles[longEdge.triangle];
    // Keep a generated outer neighbor byte-for-byte intact. Only an ordinary neighbor can
    // have its backlink transferred to a newly appended triangle.
    const auto last = face.neighbors[(longEdge.side + 1) % 3];
    plan.keepLast =
        plan.overlapMeters > kLineTolerance && last < triangles.size() && triangles[last].flags == 0x2000U;
    for (std::uint8_t offset = 1; offset <= 2; ++offset)
    {
        const auto side = static_cast<std::uint8_t>((longEdge.side + offset) % 3);
        const auto other = face.neighbors[side];
        if (other == kNoNeighbor)
        {
            continue;
        }
        const bool preserved = (offset == 1) == plan.keepLast;
        const auto reverse = ReverseSide(triangles, Side(triangles, longEdge.triangle, side),
                                         preserved && plan.overlapMeters > kLineTolerance);
        if (!reverse || std::ranges::find(plan.touched, other) != plan.touched.end())
        {
            return std::nullopt;
        }
        plan.touched.push_back(other);
        if (!preserved)
        {
            plan.outerReverseSide = reverse;
        }
    }
    return plan;
}

/**
 * @brief Find compatible subdivisions in the current mesh topology.
 *
 * @param vertices Mesh vertices indexed by the faces.
 * @param triangles Mesh triangles and their neighbor links.
 * @param maxOverlapMeters Additional overlap allowed when matching seams, in meters.
 */
std::vector<Plan> FindPlans(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
                            double maxOverlapMeters)
{
    std::vector<std::vector<Edge>> endingAt(vertices.size());
    std::vector<Edge> candidates;
    for (std::uint16_t id = 0; id < triangles.size(); ++id)
    {
        const auto &face = triangles[id];
        if ((face.flags & kCutOrDeleted) || !ValidVertices(face, vertices))
        {
            continue;
        }
        for (std::uint8_t side = 0; side < 3; ++side)
        {
            if (face.neighbors[side] != kNoNeighbor || (face.flags & (1U << side)))
            {
                continue;
            }
            const auto edge = Side(triangles, id, side);
            endingAt[edge.to].push_back(edge);
            if (face.flags == 0)
            {
                candidates.push_back(edge);
            }
        }
    }

    std::vector<Plan> plans;
    for (const auto &edge : candidates)
    {
        if (auto plan = Match(vertices, triangles, endingAt, edge, 0))
        {
            plans.push_back(std::move(*plan));
        }
    }
    // Finish all previously supported collinear work before considering an overlapping seam.
    if (plans.empty() && maxOverlapMeters > kLineTolerance)
        for (const auto &edge : candidates)
        {
            if (auto plan = Match(vertices, triangles, endingAt, edge, maxOverlapMeters))
                plans.push_back(std::move(*plan));
        }
    return plans;
}

/**
 * @brief Split a face and reconnect the matching edges on both sides.
 *
 * @param[in,out] triangles Topology receiving the subdivision and revised neighbors.
 * @param plan Validated subdivision for the current pass.
 */
void ApplyPlan(std::vector<Triangle> &triangles, const Plan &plan)
{
    const auto &edge = plan.longEdge;
    const auto original = triangles[edge.triangle];
    const auto parts = plan.shortEdges.size();
    const auto nextId = static_cast<std::uint16_t>(triangles.size());
    const auto finalNeighbor = original.neighbors[(edge.side + 1) % 3];
    const auto firstNeighbor = original.neighbors[(edge.side + 2) % 3];
    const auto idAt = [&](std::size_t i) {
        if (plan.keepLast)
            return i + 1 == parts ? edge.triangle : static_cast<std::uint16_t>(nextId + i);
        return i == 0 ? edge.triangle : static_cast<std::uint16_t>(nextId + i - 1);
    };
    for (std::size_t i = 0; i < parts; ++i)
    {
        const auto &shortEdge = plan.shortEdges[i];
        auto face = original;
        face.vertices = {shortEdge.to, shortEdge.from, edge.third};
        face.neighbors = {shortEdge.triangle, i + 1 == parts ? finalNeighbor : idAt(i + 1),
                          i == 0 ? original.neighbors[(edge.side + 2) % 3] : idAt(i - 1)};
        if (idAt(i) == edge.triangle)
        {
            triangles[edge.triangle] = face;
        }
        else
        {
            triangles.push_back(face);
        }
        triangles[shortEdge.triangle].neighbors[shortEdge.side] = idAt(i);
    }
    if (plan.outerReverseSide)
    {
        const auto movedNeighbor = plan.keepLast ? firstNeighbor : finalNeighbor;
        triangles[movedNeighbor].neighbors[*plan.outerReverseSide] = idAt(plan.keepLast ? 0 : parts - 1);
    }
}
} // namespace

/**
 * @brief Apply seam plans in passes and reconsider conflicts against the updated topology.
 *
 * @param vertices Mesh vertices indexed by the faces.
 * @param triangles Mesh triangles and their neighbor links.
 * @param maxOverlapMeters Additional overlap allowed when matching seams, in meters.
 *
 * @note Two plans touching the same face cannot run in the same pass. Recompute candidates after each pass
 *     so later plans see the updated neighbors.
 */
Result Build(std::span<const Vertex> vertices, std::span<const Triangle> triangles, double maxOverlapMeters)
{
    Result result;
    if (!std::isfinite(maxOverlapMeters) || maxOverlapMeters < 0 || maxOverlapMeters > .05)
        maxOverlapMeters = 0;
    if (triangles.size() >= kNoNeighbor || vertices.size() >= kNoNeighbor)
    {
        return result;
    }

    for (;;)
    {
        // Plans in a round use the same topology. A plan touching a face
        // already changed in that round is reconsidered on the new mesh.
        const auto current = result.triangles.empty() ? triangles : std::span<const Triangle>(result.triangles);
        const auto plans = FindPlans(vertices, current, maxOverlapMeters);
        if (plans.empty())
        {
            return result;
        }
        std::vector<std::uint8_t> used(current.size());
        const auto before = result.joins.size();
        const auto pass = result.passes + 1;
        for (const auto &plan : plans)
        {
            const auto &edge = plan.longEdge;
            const auto parts = plan.shortEdges.size();
            const auto count = result.triangles.empty() ? triangles.size() : result.triangles.size();
            if (count + parts - 1 >= kNoNeighbor)
            {
                continue;
            }
            if (std::ranges::any_of(plan.touched, [&](auto id) { return used[id]; }))
            {
                ++result.deferredConflicts;
                continue;
            }
            if (result.triangles.empty())
            {
                result.triangles.assign(triangles.begin(), triangles.end());
            }
            ApplyPlan(result.triangles, plan);
            for (const auto id : plan.touched)
            {
                used[id] = true;
            }
            result.joins.push_back({edge.triangle, edge.from, edge.to, static_cast<std::uint16_t>(parts), pass,
                                    plan.overlapMeters > kLineTolerance ? plan.overlapMeters : 0.});
        }
        if (result.joins.size() == before)
        {
            return result;
        }
        result.passes = pass;
    }
}
} // namespace SeamWeld
