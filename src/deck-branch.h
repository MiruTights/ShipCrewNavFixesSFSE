#pragma once
#include "corridor-feedback.h"
#include "ship-corridor.h"
#include <vector>
namespace DeckBranch
{
struct Candidate
{
    CorridorFeedback::Portal portal{};
    unsigned length = 0;
    const char *reason = "no_ramp";
};
// A hint for one retry, never a substitute for engine filters or smoothing.
inline Candidate Select(std::uintptr_t mesh, std::span<const unsigned> path,
                        std::span<const SeamWeld::Triangle> faces, std::span<const SeamWeld::Vertex> vertices,
                        float startZ, float endZ, float width, unsigned specific = UINT32_MAX)
{
    Candidate out;
    if (!mesh || path.size() < 3 || faces.size() > 65535 || !std::isfinite(width) ||
        !(std::abs(endZ - startZ) > 1.5f) ||
        !ShipCorridor::Validate(path, faces, vertices, path.front(), path.back()))
        return out;
    const float mid = (startZ + endZ) * .5f;
    float best = 0;
    for (unsigned i = 0; i + 1 < path.size(); ++i)
    {
        auto u = path[i], v = path[i + 1];
        if (u == v)
            continue;
        auto &f = faces[u];
        auto &g = faces[v];
        for (unsigned j = 0; j < 3; ++j)
            if (f.neighbors[j] == v)
            {
                const auto &a = vertices[f.vertices[j]];
                const auto &b = vertices[f.vertices[(j + 1) % 3]];
                const float rise = std::abs(a.z - b.z);
                if (specific != UINT32_MAX
                        ? i != specific
                        : (rise < .4f || rise <= best || std::min(a.z, b.z) > mid || std::max(a.z, b.z) < mid))
                    continue;
                for (unsigned k = 0; k < 3; ++k)
                    if (g.neighbors[k] == u && g.vertices[k] == f.vertices[(j + 1) % 3] &&
                        g.vertices[(k + 1) % 3] == f.vertices[j] && !(g.flags & (1u << k)) &&
                        !(f.flags & (1u << j)))
                    {
                        out.portal = {mesh, u, j, v, k, i};
                        out.portal.reason = 2;
                        best = std::max(.001f, rise);
                    }
            }
    }
    if (!best)
        return out;
    out.reason = "no_alternate";
    const auto &block = out.portal;
    std::vector<unsigned> depth(faces.size());
    std::vector<unsigned> queue{path.front()};
    depth[path.front()] = 1;
    for (size_t h = 0; h < queue.size(); ++h)
    {
        unsigned u = queue[h];
        auto &f = faces[u];
        if (u == path.back())
        {
            out.length = depth[u];
            out.reason = "alternate_connected";
            break;
        }
        if (depth[u] >= path.size() * 2 + 16)
            continue;
        for (unsigned j = 0; j < 3; ++j)
        {
            auto v = f.neighbors[j];
            if (v >= faces.size() || depth[v] || (f.flags & (1u << j)) ||
                (u == block.triangle && v == block.reverseTriangle) ||
                (v == block.triangle && u == block.reverseTriangle))
                continue;
            const auto &g = faces[v];
            if (g.flags & 0x28)
                continue;
            auto ai = f.vertices[j], bi = f.vertices[(j + 1) % 3];
            if (ai >= vertices.size() || bi >= vertices.size())
                continue;
            auto &a = vertices[ai];
            auto &b = vertices[bi];
            if (!(std::hypot(a.x - b.x, a.y - b.y) >= width) || !std::isfinite(a.z) || !std::isfinite(b.z))
                continue;
            for (unsigned k = 0; k < 3; ++k)
                if (g.neighbors[k] == u && g.vertices[k] == bi && g.vertices[(k + 1) % 3] == ai &&
                    !(g.flags & (1u << k)))
                {
                    depth[v] = depth[u] + 1;
                    queue.push_back(v);
                    break;
                }
        }
    }
    return out;
}
} // namespace DeckBranch

namespace DeckBranch
{
inline Candidate OtherRamp(std::uintptr_t mesh, std::span<const unsigned> path,
                           std::span<const SeamWeld::Triangle> faces, std::span<const SeamWeld::Vertex> verts,
                           float from, float to, float width, unsigned skip)
{
    Candidate result;
    if (!mesh || path.size() > 16384 || !(std::abs(from - to) > 1.5f) ||
        !ShipCorridor::Validate(path, faces, verts, path.front(), path.back()))
        return result;
    struct Option
    {
        unsigned i;
        float z, rise;
    };
    std::vector<Option> options;
    for (unsigned i = 0; i + 1 < path.size(); ++i)
    {
        if (i == skip || path[i] == path[i + 1])
            continue;
        auto &f = faces[path[i]];
        for (unsigned j = 0; j < 3; ++j)
            if (f.neighbors[j] == path[i + 1])
            {
                auto &a = verts[f.vertices[j]];
                auto &b = verts[f.vertices[(j + 1) % 3]];
                float z = (a.z + b.z) * .5f, rise = std::abs(a.z - b.z);
                float t = (z - from) / (to - from);
                if (rise >= .12f && t > 0 && t < 1)
                    options.push_back({i, z, rise});
            }
    }
    std::stable_sort(options.begin(), options.end(), [](auto a, auto b) { return a.rise > b.rise; });
    std::vector<float> tried;
    for (auto opt : options)
    {
        if (std::any_of(tried.begin(), tried.end(), [&](float z) { return std::abs(opt.z - z) < .60f; }))
            continue;
        tried.push_back(opt.z);
        result = Select(mesh, path, faces, verts, from, to, width, opt.i);
        if (result.length || tried.size() >= 4)
            break;
    }
    return result;
}
} // namespace DeckBranch
