#pragma once
#include "corridor-feedback.h"
#include "ship-corridor.h"
namespace LocalBranch
{
using Portal = CorridorFeedback::Portal;
struct Result
{
    Portal edge{};
    float width = 0;
    unsigned steps = 0, join = 0;
};
inline Result Select(std::uintptr_t mesh, std::span<const unsigned> path,
                     std::span<const SeamWeld::Triangle> faces, std::span<const SeamWeld::Vertex> vertices,
                     std::span<const Portal> rejected, float radius, float z)
{
    if (!mesh || rejected.empty() || path.size() < 5 || path.size() > 16384 || faces.size() > 65535 ||
        !(radius >= .15f && radius <= .65f) ||
        !ShipCorridor::Validate(path, faces, vertices, path.front(), path.back()))
        return {};
    auto blocked = [&](unsigned u, unsigned j, unsigned v, unsigned k) {
        for (auto &p : rejected)
            if (p.mesh == mesh && ((u == p.triangle && j == p.side) || (v == p.triangle && k == p.side)))
                return true;
        return false;
    };
    auto link = [&](unsigned u, unsigned j, Portal &e, float &width) {
        const auto &a = faces[u];
        unsigned v = a.neighbors[j];
        if (v >= faces.size() || (a.flags & (1u << j)) || (faces[v].flags & 0x28))
            return false;
        auto x = a.vertices[j], y = a.vertices[(j + 1) % 3];
        if (x >= vertices.size() || y >= vertices.size())
            return false;
        auto &A = vertices[x];
        auto &B = vertices[y];
        if (!(std::abs(A.z - z) < .35f && std::abs(B.z - z) < .35f))
            return false;
        width = std::hypot(A.x - B.x, A.y - B.y);
        if (!std::isfinite(width))
            return false;
        auto &b = faces[v];
        for (unsigned k = 0; k < 3; ++k)
            if (b.neighbors[k] == u && b.vertices[k] == y && b.vertices[(k + 1) % 3] == x &&
                !(b.flags & (1u << k)))
            {
                e = {mesh, u, j, v, k};
                return true;
            }
        return false;
    };
    unsigned last = UINT32_MAX;
    Result r;
    for (unsigned i = 0; i + 1 < path.size(); ++i)
    {
        auto u = path[i], v = path[i + 1];
        for (unsigned j = 0; j < 3; ++j)
            if (faces[u].neighbors[j] == v)
            {
                Portal e;
                float width = 0;
                if (!link(u, j, e, width))
                    continue;
                if (blocked(u, j, v, e.reverseSide))
                {
                    last = i;
                    r = {};
                }
                else if (last != UINT32_MAX && i <= last + 6 && width < radius &&
                         (!r.edge.mesh || width < r.width))
                {
                    e.pathIndex = i;
                    e.reason = 3;
                    r.edge = e;
                    r.width = width;
                }
            }
    }
    if (!r.edge.mesh)
        return {};
    // A bounded search is a connectivity test only. The engine builds and validates the actual route.
    std::vector<unsigned> depth(faces.size());
    std::vector<unsigned> q{path[last]};
    depth[q.front()] = 1;
    for (size_t h = 0; h < q.size() && h < 512; ++h)
    {
        unsigned u = q[h];
        for (unsigned i = r.edge.pathIndex + 1; i < path.size() && i <= last + 18; ++i)
            if (u == path[i])
            {
                r.steps = depth[u] - 1;
                r.join = i;
                return r;
            }
        if (depth[u] > 22)
            continue;
        for (unsigned j = 0; j < 3; ++j)
        {
            Portal e;
            float width = 0;
            if (!link(u, j, e, width) || width < radius || depth[e.reverseTriangle] ||
                blocked(u, j, e.reverseTriangle, e.reverseSide))
                continue;
            depth[e.reverseTriangle] = depth[u] + 1;
            q.push_back(e.reverseTriangle);
        }
    }
    return {};
}
} // namespace LocalBranch
