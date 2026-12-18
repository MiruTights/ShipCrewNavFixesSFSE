#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
namespace RequestIdentity
{
enum class Match
{
    exact,
    owned_update,
    invalid_point,
    changed_goal,
    changed_type,
    changed_space,
    not_owned
};
struct Ownership
{
    bool shipLocal = false, held = false, actor = false, cell = false;
};
template <class Point> bool Finite(const Point &p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && std::abs(p.x) < 1.e8F &&
           std::abs(p.y) < 1.e8F && std::abs(p.z) < 1.e8F;
}
template <class Point> bool Same(const Point &a, const Point &b)
{
    static_assert(sizeof(Point) == 16);
    return std::memcmp(&a, &b, sizeof(Point)) == 0;
}
template <class Point>
Match Check(const Point &createdStart, const Point &createdGoal, const Point &liveStart, const Point &liveGoal,
            std::uintptr_t createdType, std::uintptr_t liveType, std::uint64_t age, Ownership owner)
{
    if (!Finite(liveStart) || !Finite(liveGoal))
        return Match::invalid_point;
    if (!createdType || createdType != liveType)
        return Match::changed_type;
    if (!Same(createdGoal, liveGoal))
        return Match::changed_goal;
    if (Same(createdStart, liveStart) && age <= 30000)
        return Match::exact;
    if (createdStart.origin != UINT32_MAX || liveStart.origin != createdStart.origin ||
        liveGoal.origin != UINT32_MAX)
        return Match::changed_space;
    return owner.shipLocal && owner.held && owner.actor && owner.cell ? Match::owned_update : Match::not_owned;
}
template <class Point>
bool requestDrift(const Point &start, const Point &goal, const Point &a, const Point &b, std::uint64_t age)
{
    auto close = [](const Point &p, const Point &q) {
        if (!Finite(p) || !Finite(q) || p.origin != UINT32_MAX || q.origin != p.origin)
            return false;
        const double x = double(p.x) - q.x, y = double(p.y) - q.y, z = double(p.z) - q.z;
        return x * x + y * y + z * z <= 1.e-6;
    };
    return age <= 30000 && close(start, a) && close(goal, b);
}
inline bool Accepted(Match m)
{
    return m == Match::exact || m == Match::owned_update;
}
} // namespace RequestIdentity
