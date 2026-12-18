#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
namespace RequestIdentity
{
/** @brief Classification of a live request against a saved snapshot. */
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

/** @brief Evidence linking an actor, request and controller. */
struct Ownership
{
    bool shipLocal = false, held = false, actor = false, cell = false;
};

/**
 * @brief Check that all location components are finite.
 *
 * @param p Position whose coordinates must be finite.
 */
template <class Point> bool Finite(const Point &p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && std::abs(p.x) < 1.e8F &&
           std::abs(p.y) < 1.e8F && std::abs(p.z) < 1.e8F;
}

/**
 * @brief Compare positions using the request identity tolerance.
 *
 * @param a First location.
 * @param b Second location.
 */
template <class Point> bool Same(const Point &a, const Point &b)
{
    static_assert(sizeof(Point) == 16);
    return std::memcmp(&a, &b, sizeof(Point)) == 0;
}

/**
 * @brief Classify a request using its current and recorded fields.
 *
 * @param createdStart Start recorded at submission.
 * @param createdGoal Goal recorded at submission.
 * @param liveStart Current native start.
 * @param liveGoal Current native goal.
 * @param createdType Original request type.
 * @param liveType Current request type.
 * @param age Elapsed time since submission in milliseconds.
 * @param owner Evidence of controller ownership.
 */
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

/**
 * @brief Measure how far the request has moved from its recorded coordinates.
 *
 * @param start Recorded starting location.
 * @param goal Recorded destination.
 * @param a Live starting location.
 * @param b Live destination.
 * @param age Elapsed time since submission in milliseconds.
 */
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

/**
 * @brief Decide whether the identity match permits using cached state.
 *
 * @param m Result of checking the live request.
 */
inline bool Accepted(Match m)
{
    return m == Match::exact || m == Match::owned_update;
}
} // namespace RequestIdentity
