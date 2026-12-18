#pragma once
#include "search/trial-input.h"
#include "routes/task-route.h"
namespace RetryHistory
{
inline bool sequential = false;
using RouteGuard::Point;

/**
 * @brief Compare the relevant tails of two corridor attempts.
 *
 * @param original Original verified path.
 * @param active Currently active path.
 */
inline unsigned suffix(std::span<const Point> original, std::span<const Point> active)
{
    auto n = TaskRoute::Match(original, active);
    if (n < 5 || active.size() - n > 2)
        return 0;
    // The only new geometry allowed is a short join to the same verified tail.
    float distance = 0;
    for (unsigned i = 0; i < active.size() - n; ++i)
        distance += RouteGuard::Distance(active[i], active[i + 1]);
    return distance <= .75f ? n : 0;
}

/**
 * @brief Check whether this alternative was tried recently.
 *
 * @param now Current monotonic tick count in milliseconds.
 * @param proof Time of the last verification in milliseconds.
 * @param oldAlong Previous distance along the route.
 * @param along Current distance along the route.
 * @param offset Lateral distance from the route.
 * @param goal Verified destination.
 * @param proposed Proposed destination.
 * @param tail Number of matching tail points.
 * @param contrary Whether newer evidence contradicts reuse.
 */
inline bool recent(uint64_t now, uint64_t proof, float oldAlong, float along, float offset, Point goal,
                   Point proposed, unsigned tail, bool contrary)
{
    return !contrary && proof && now >= proof && now - proof <= 2500 && oldAlong >= .18f && along >= oldAlong &&
           along - oldAlong <= 4.f && offset <= .24f && tail >= 5 && std::abs(goal[2] - proposed[2]) >= 1.5f;
}
using namespace TrialInput;

/**
 * @brief Look for a directed key in the specified part of the trial.
 *
 * @param t Trial whose exclusions are searched.
 * @param k Directed edge key to locate.
 * @param from First exclusion index to inspect.
 */
inline bool contains(const Trial &t, const Key &k, unsigned from)
{
    for (unsigned i = from; i < t.input.size; ++i)
        if (t.keys[i].same(k))
            return true;
    return false;
}

/**
 * @brief Detect a search that reused a previously excluded transition.
 *
 * @param t Trial containing previous exclusions.
 * @param links Transitions produced by the search.
 * @param base Start index of the relevant exclusions.
 */
inline bool repeat(const Trial &t, Array links, unsigned base)
{
    if (links.size > 16384 || links.size > links.capacity || !links.data)
        return true;
    auto ptr = reinterpret_cast<const std::byte *>(links.data);
    for (unsigned i = 0; i < links.size; ++i)
    {
        Key k{};
        std::memcpy(&k, ptr + sizeof(Key) * i, sizeof(Key));
        if (contains(t, k, base))
            return true;
    }
    return false;
}
// RequestFilter is directional. Only the initial portal is blocked both ways.
/**
 * @brief Add newly rejected transitions to the next trial.
 *
 * @param[in,out] t Trial receiving additional exclusions.
 * @param post Exclusion list after the search.
 * @param mesh Navigation mesh address.
 * @param faceCount Number of addressable faces.
 */
inline unsigned accumulate(Trial &t, Array post, uintptr_t mesh, unsigned faceCount)
{
    if (!post.data || post.size <= t.previous || post.size > post.capacity || post.size - t.previous > 16)
        return 0;
    auto old = t.input.size;
    for (unsigned i = t.previous; i < post.size; ++i)
    {
        Key k{};
        std::memcpy(&k, reinterpret_cast<const std::byte *>(post.data) + sizeof(Key) * i, sizeof(Key));
        if (k.mesh != mesh || k.face >= faceCount || k.face == 65535 || k.side >= 3 ||
            t.input.size >= t.keys.size())
        {
            t.input.size = old;
            return 0;
        }
        if (!contains(t, k, 0))
            t.keys[t.input.size++] = k;
    }
    return t.input.size - old;
}
} // namespace RetryHistory
