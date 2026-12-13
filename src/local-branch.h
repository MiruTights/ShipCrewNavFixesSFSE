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

namespace LocalBranch
{
inline Result AroundGroup(std::uintptr_t mesh, std::span<const unsigned> path,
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

    // Native bad keys already exclude the crossing itself. Find a different
    // entry BEFORE the group, with a verified way back onto the route beyond it.
    std::vector<unsigned> hits;
    for (unsigned i = 0; i + 1 < path.size(); ++i)
    {
        auto u = path[i];
        for (unsigned j = 0; j < 3; ++j)
            if (faces[u].neighbors[j] == path[i + 1])
            {
                Portal e;
                float w;
                if (link(u, j, e, w) && blocked(u, j, path[i + 1], e.reverseSide))
                    hits.push_back(i);
            }
    }
    if (hits.empty())
        return {};
    std::vector<unsigned> seen(faces.size());
    unsigned search = 0;
    for (unsigned n = 0; n < hits.size() && search < 24;)
    {
        unsigned first = hits[n], last = first;
        while (++n < hits.size() && hits[n] <= last + 5)
            last = hits[n];
        for (unsigned gap = 1; gap <= 12 && gap <= first && search < 24; ++gap)
        {
            unsigned start = first - gap, u = path[start];
            Portal entry{};
            float width = 0;
            for (unsigned j = 0; j < 3; ++j)
                if (faces[u].neighbors[j] == path[start + 1] && link(u, j, entry, width))
                    break;
            if (!entry.mesh)
                continue;
            ++search;
            std::vector<std::pair<unsigned, unsigned>> queue{{u, 0}};
            seen[u] = search;
            if (start)
                seen[path[start - 1]] = search;
            for (unsigned k = start + 1; k <= last; ++k)
                seen[path[k]] = search;
            for (unsigned h = 0; h < queue.size() && h < 384; ++h)
            {
                auto [cur, d] = queue[h];
                if (d >= 32)
                    continue;
                for (unsigned j = 0; j < 3; ++j)
                {
                    Portal e;
                    float w;
                    if (!link(cur, j, e, w) || w < radius || seen[e.reverseTriangle] == search ||
                        blocked(cur, j, e.reverseTriangle, e.reverseSide))
                        continue;
                    auto v = e.reverseTriangle;
                    seen[v] = search;
                    for (unsigned join = last + 1; join < path.size() && join <= last + 16; ++join)
                        if (v == path[join])
                        {
                            entry.pathIndex = start;
                            entry.reason = 3;
                            return {entry, width, d + 1, join};
                        }
                    queue.emplace_back(v, d + 1);
                }
            }
        }
    }
    return {};
}
} // namespace LocalBranch
