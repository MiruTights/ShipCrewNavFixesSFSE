#pragma once
#include "recovery/rescue-mesh.h"
namespace Rescue
{
enum class Test
{
    miss,
    hit,
    uncertain
};
struct Shape
{
    std::vector<P> pts;
    unsigned body{}, layer{};
    float radius{};
    P lo{}, hi{};
    bool boundsOnly{};
};
inline Test contact(const Shape &s, std::span<const P> axis, float radius)
{
    if (s.pts.empty() || axis.empty())
        return Test::uncertain;
    float rad = radius + s.radius;
    P nearest = s.pts.front() - axis.front();
    P simplex[4]{nearest};
    int count = 1;
    for (int pass = 0; pass < 24; pass++)
    {
        float len = std::sqrt(nearest.sq());
        if (len <= rad + .00005f)
            return Test::hit;
        auto dir = nearest * (1.f / len);
        P a = s.pts[0], b = axis[0];
        for (auto x : s.pts)
            if (x.dot(dir) < a.dot(dir))
                a = x;
        for (auto x : axis)
            if (x.dot(dir) > b.dot(dir))
                b = x;
        auto p = a - b;
        if (p.dot(dir) > rad + .00005f)
            return Test::miss;
        if (len - p.dot(dir) < 1.e-6f)
            return Test::uncertain;
        simplex[count++] = p;
        P kept[3]{};
        int nk = 0;
        float best = 1e30f;
        auto keep = [&](P q, int n, P x, P y = P{}, P z = P{}) {
            auto d = q.sq();
            if (d < best)
            {
                best = d;
                nearest = q;
                nk = n;
                kept[0] = x;
                kept[1] = y;
                kept[2] = z;
            }
        };
        for (int i = 0; i < count; ++i)
            keep(simplex[i], 1, simplex[i]);
        for (int i = 0; i < count; i++)
            for (int j = i + 1; j < count; j++)
            {
                auto x = simplex[i], y = simplex[j];
                keep(line({}, x, y), 2, x, y);
            }
        if (count == 4)
        {
            auto x = simplex[0], u = simplex[1] - x, v = simplex[2] - x, w = simplex[3] - x;
            auto det = u.dot(cross(v, w));
            if (std::abs(det) > 1.e-10f)
            {
                float l = -x.dot(cross(v, w)) / det, m = -x.dot(cross(w, u)) / det, n = -x.dot(cross(u, v)) / det;
                if (l >= 0 && m >= 0 && n >= 0 && l + m + n <= 1)
                    return Test::hit;
            }
        }
        for (int i = 0; i < count; i++)
            for (int j = i + 1; j < count; j++)
                for (int k = j + 1; k < count; k++)
                {
                    auto x = simplex[i], y = simplex[j], z = simplex[k];
                    keep(closest({}, x, y, z), 3, x, y, z);
                }
        if (!nk)
            return Test::uncertain;
        count = nk;
        std::copy_n(kept, count, simplex);
    }
    return Test::uncertain;
}
struct Check
{
    unsigned support{}, block{}, wall{}, unknown{}, initial{}, later{}, uncertainSweep{}, boundBlock{};
    bool viable() const
    {
        return support == 31 && !block && !unknown;
    }
    int rank() const
    {
        if (!viable())
            return 99;
        if (!wall && !uncertainSweep)
            return 0;
        return later || uncertainSweep ? 2 : 1;
    }
    bool pass() const
    {
        return rank() == 0;
    }
};
inline Check check(const std::vector<Shape> &shapes, P actor, P q)
{
    Check r;
    // Conservative humanoid envelope. Raised base tolerates floor contacts.
    P bottom{0, 0, .441f}, top{0, 0, 1.43f};
    std::array<P, 2> capsule{q + bottom, q + top};
    std::array<P, 4> transit{actor + bottom, actor + top, q + bottom, q + top};
    constexpr P offsets[] = {{}, {.16f, 0, 0}, {-.16f, 0, 0}, {0, .16f, 0}, {0, -.16f, 0}};
    for (auto &s : shapes)
    {
        auto radius = .381f + s.radius;
        if (s.hi.x < std::min(actor.x, q.x) - radius || s.lo.x > std::max(actor.x, q.x) + radius ||
            s.hi.y < std::min(actor.y, q.y) - radius || s.lo.y > std::max(actor.y, q.y) + radius ||
            s.hi.z < std::min(actor.z, q.z) - .3f - s.radius || s.lo.z > std::max(actor.z, q.z) + 1.85f + s.radius)
            continue;
        if (!s.boundsOnly && s.layer != 26 && s.layer != 27 && s.layer != 35 && s.lo.z <= q.z + .19f + s.radius &&
            s.hi.z >= q.z - .19f - s.radius)
            for (int j = 0; j < 5; j++)
                if (!(r.support & (1u << j)))
                {
                    auto f = q + offsets[j];
                    std::array<P, 2> ray{f + P{0, 0, .18f}, f - P{0, 0, .18f}};
                    if (contact(s, ray, .003f) == Test::hit)
                        r.support |= 1u << j;
                }
        auto end = contact(s, capsule, .381f);
        if (end == Test::uncertain)
            ++r.unknown;
        if (end == Test::hit)
            r.block = s.body ? s.body : UINT32_MAX;
        auto sweep = contact(s, transit, .381f);
        if (s.boundsOnly && end != Test::miss)
            r.boundBlock = s.body ? s.body : UINT32_MAX;
        if (sweep == Test::uncertain)
            ++r.uncertainSweep;
        if (sweep == Test::hit)
        {
            r.wall = s.body ? s.body : UINT32_MAX;
            std::array<P, 2> start{actor + bottom, actor + top};
            if (contact(s, start, .381f) == Test::hit)
                r.initial = r.wall;
            else
                r.later = r.wall;
        }
    }
    return r;
}
inline bool eligible(bool outside, bool forced, bool dispatch, bool sameRequest, unsigned state, unsigned face,
                     uint64_t elapsed, float drift, float nativeDistance, float localDistance)
{
    return outside && !forced && dispatch && sameRequest && state == 0 && face == UINT16_MAX && elapsed <= 1000 &&
           drift <= .15f && localDistance >= .1f && localDistance <= radiusMeters &&
           nativeDistance > localDistance + .05f;
}
} // namespace Rescue
