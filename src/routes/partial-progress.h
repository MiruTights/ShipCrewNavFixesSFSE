// Evaluate progress along the remaining path. Straight-line distance alone can increase while approaching
// stairs.
#pragma once
#include "routes/route-guard.h"
namespace PartialProgress
{
using namespace RouteGuard;

/**
 * @brief Evaluate progress offered by a partial path toward the goal.
 *
 * @param path Retained route points in traversal order.
 * @param here Current actor position.
 * @param goal Requested destination.
 * @param incoming Endpoint of the proposed replacement route.
 * @param[in,out] state Progress history retained between replans.
 * @param now Current monotonic tick count in milliseconds.
 * @param protectCrossDeck Enable protection of useful progress between decks.
 */
inline Decision evaluate(std::span<const Point> path, Point here, Point goal, Point incoming, Progress &state,
                         std::uint64_t now, bool protectCrossDeck = false)
{
    if (path.size() < 6)
        return {false, "short_path"};
    auto end = path.back();
    auto next = state;
    auto d = Check(path, here, end, end, incoming, next, now);
    if (!d.keep)
        return d;
    auto release = [&](const char *reason) {
        d.keep = false;
        d.reason = reason;
        return d;
    };
    if (!(d.remaining > 3.f && Distance(here, end) > 2.8f))
        return release("continuation");
    if (!(d.along >= .18f))
        return release("no_progress");
    // Preserve v66 on the destination deck. En route, only veto a clear
    // downgrade while the actor is still making progress on this exact path.
    const float hereZ = std::abs(here[2] - goal[2]);
    if (!(std::abs(end[2] - goal[2]) <= .45f && std::abs(incoming[2] - goal[2]) >= 1.5f))
        return release("no_deck_loss");
    if (hereZ <= .70f)
    {
        state = next;
        d.reason = "deck_loss";
        return d;
    }
    if (!protectCrossDeck)
        return release("no_deck_loss");
    const float oldGap = Distance(end, goal), newGap = Distance(incoming, goal);
    if (!(std::isfinite(newGap) && newGap >= oldGap + 1.5f && Distance(here, goal) > oldGap))
        return release("cross_gap");
    if (!(d.offset <= .32f && now - next.tick <= 1600))
        return release("cross_not_advancing");
    state = next;
    d.reason = "cross_deck_progress";
    return d;
}

/**
 * @brief Identify collision layers occupied by moving actors.
 *
 * @param layer Collision layer identifier.
 */
inline bool actorLayer(unsigned layer)
{
    // Biped, CharController, BipedNoCC, LivingAndDeadActors and CharBumper (COL_LAYER).
    switch (layer)
    {
    case 8:
    case 30:
    case 33:
    case 52:
    case 56:
        return true;
    default:
        return false;
    }
}
} // namespace PartialProgress

// Secondary classification for diagnostic sweeps only. Never remove vertical faces.
namespace CastCalibration
{
/**
 * @brief Recognize low supporting contacts from the surface normal and foot height.
 *
 * @param normalZ Vertical component of the contact normal.
 * @param footDelta Height of the contact relative to the actor's feet.
 */
inline bool lowSupport(float normalZ, float footDelta) noexcept
{
    return normalZ >= .70f && normalZ <= 1.01f && std::abs(footDelta) <= .12f;
}
} // namespace CastCalibration
