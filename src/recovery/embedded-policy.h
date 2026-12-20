#pragma once
#include <cstring>
#include "recovery/rescue-physics.h"

// Recovery policy for a supported actor who cannot leave their current position.
namespace Embedded
{
using namespace Rescue;

/** @brief One native failure, keyed to an actor and its live movement agent. */
struct Sample
{
    uintptr_t actor{}, agent{}, cell{}, mesh{};
    unsigned form{}, ship{}, failures{}, body{}, island{};
    uint64_t tick{};
    P pos{};
};

/**
 * @brief Require a real static surface at least four centimetres inside the reference envelope.
 * @param shape Decoded Havok part. Layer 1 is COL_LAYER::kStatic.
 * @param pos Position of the actor's feet.
 */
inline bool deep(const Shape &shape, P pos)
{
    if (shape.layer != 1 || shape.boundsOnly || shape.pts.empty() || shape.hi.z < pos.z + .20f ||
        shape.lo.z > pos.z + 1.78f)
        return false;
    std::array<P, 2> core{pos + P{0, 0, .441f}, pos + P{0, 0, 1.43f}};
    return contact(shape, core, .341f) == Test::hit;
}

/**
 * @brief Identify a disconnected surface only when every supporting face belongs to the same island.
 * @param map Raw connectivity before applying any clearance threshold.
 * @param pos Current foot position.
 */
inline unsigned islandAt(const Map &map, P pos)
{
    if (!map.raw.main || map.raw.label.size() != map.t.size())
        return 0;
    unsigned island = 0;
    for (size_t i = 0; i < map.t.size(); ++i)
    {
        auto &f = map.t[i];
        if (!map.raw.label[i])
            continue;
        auto [a, b, c] = f.vertices;
        if (!RecoveryPolicy::floor(pos, map.v[a], map.v[b], map.v[c]))
            continue;
        unsigned id = map.raw.label[i];
        if (id == map.raw.main || (island && island != id))
            return 0;
        island = id;
    }
    return island;
}

/**
 * @brief Confirm the same obstruction across independent native failures, allowing route replacement.
 * @param a Previous observation for the same actor slot.
 * @param b Current observation, with a monotonically increasing failure counter.
 */
inline bool repeated(const Sample &a, const Sample &b)
{
    if (!a.actor || a.actor != b.actor || a.form != b.form || a.agent != b.agent || a.cell != b.cell ||
        a.ship != b.ship || a.mesh != b.mesh || b.failures <= a.failures || b.tick < a.tick ||
        b.tick - a.tick < 1500 || b.tick - a.tick > 30000 || !((a.pos - b.pos).sq() <= .12f * .12f))
        return false;
    return (b.body && a.body == b.body) || (b.island && b.island == a.island);
}

/**
 * @brief Restrict an additional recovery to a nearby point on the same deck.
 * @param pos Trapped position.
 * @param q Proposed point on the main connected surface.
 * @param radius User-configured local search radius.
 */
inline bool nearby(P pos, P q, float radius)
{
    const float d = (pos - q).sq();
    return std::abs(pos.z - q.z) <= .45f && d >= .01f && d <= radius * radius;
}
/** @brief Validate an engine binding without acquiring or replacing its owned references.
 * @param nativeFace Original triangle, or the unprojected sentinel.
 * @param info Native target's mesh metadata.
 * @param expected Live metadata of the checked landing.
 * @param count Face count for that mesh.
 * @param landing Candidate triangle.
 */
inline bool binding(unsigned nativeFace, uintptr_t info, uintptr_t expected, unsigned count, unsigned landing)
{
    if (!expected || !count || count > UINT16_MAX || landing >= count)
        return false;
    if (nativeFace == UINT16_MAX)
        return !info || info == expected;
    return info == expected && nativeFace < count;
}

/** @brief Update only XYZ and the face of an existing binding. Keep unbound locations unprojected.
 * @param out Private engine copy of the target location.
 * @param pos Checked world position in the ship frame.
 * @param bound Whether the target already carries mesh metadata.
 * @param face Validated replacement index, or the invalid sentinel for a cancelled landing.
 */
inline void writeTarget(void *out, P pos, bool bound, uint16_t face)
{
    const float xyz[]{pos.x, pos.y, pos.z};
    std::memcpy(out, xyz, sizeof(xyz));
    if (bound)
        std::memcpy(static_cast<unsigned char *>(out) + 0x20, &face, sizeof(face));
}

} // namespace Embedded
