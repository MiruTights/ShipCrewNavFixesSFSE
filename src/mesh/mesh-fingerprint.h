#pragma once
#include "mesh/seam-weld.h"
#include <algorithm>
#include <cmath>
#include <map>
namespace MeshFingerprint
{
using Point = std::array<int, 3>;
using Face = std::array<Point, 3>;
struct Digest
{
    uint64_t geom{}, links{};
    unsigned count{}, invalid{}, open{};
    bool operator==(const Digest &) const = default;
};
inline uint64_t mix(uint64_t x)
{
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
inline uint64_t hash(const Face &f)
{
    uint64_t h = 11;
    for (auto p : f)
        for (int x : p)
            h = mix(h ^ uint32_t(x));
    return h;
}
inline auto fingerprint(std::span<const SeamWeld::Vertex> v, std::span<const SeamWeld::Triangle> f)
{
    std::map<Point, Digest> bins;
    std::vector<Face> xyz(f.size());
    std::vector<uint64_t> ids(f.size());
    for (size_t i = 0; i < f.size(); ++i)
    {
        bool valid = true;
        for (unsigned j = 0; j < 3; ++j)
        {
            auto k = f[i].vertices[j];
            if (k >= v.size())
            {
                valid = false;
                break;
            }
            auto &p = v[k];
            if (!(std::abs(p.x) < 100000 && std::abs(p.y) < 100000 && std::abs(p.z) < 100000))
            {
                valid = false;
                break;
            }
            xyz[i][j] = {int(std::round(p.x * 1000)), int(std::round(p.y * 1000)), int(std::round(p.z * 1000))};
        }
        if (!valid)
        {
            ++bins[{}].invalid;
            continue;
        }
        auto sorted = xyz[i];
        std::sort(sorted.begin(), sorted.end());
        ids[i] = hash(sorted) | 1ULL;
    }
    for (size_t i = 0; i < f.size(); ++i)
    {
        if (!ids[i])
            continue;
        auto &t = f[i];
        auto &a = xyz[i];
        Point tile{};
        for (int j = 0; j < 3; ++j)
            tile[j] = int(std::floor((a[0][j] + a[1][j] + a[2][j]) / 12000.));
        auto &d = bins[tile];
        ++d.count;
        d.geom += ids[i];
        for (int j = 0; j < 3; ++j)
        {
            auto n = t.neighbors[j];
            auto u = a[j], w = a[(j + 1) % 3];
            if (w < u)
                std::swap(u, w);
            uint64_t neighbor = n < f.size() ? ids[n] : 0;
            if (!neighbor)
                ++d.open;
            auto flags = (t.flags & ~7u) | ((t.flags >> j) & 1);
            d.links += mix(ids[i] ^ mix(neighbor) ^ hash(Face{u, w, Point{}}) ^ mix(flags));
        }
    }
    return bins;
}
} // namespace MeshFingerprint
