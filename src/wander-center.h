#pragma once
#include <cmath>
#include <cstdint>
namespace WanderCenter
{
struct Position
{
    float x, y, z;
};
static_assert(sizeof(Position) == 12);
inline bool Supported(unsigned package) noexcept
{
    return package == 0x279291 || package == 0x225B31;
}
inline bool Eligible(unsigned area, unsigned local, Position center, Position sample, Position actor) noexcept
{
    // Point, sphere and the two axial primitives have the same XYZ prefix.
    // A transform or a composite may have a shared backing allocation.
    if ((area != 1 && area != 2 && area != 4 && area != 6) || local != 2)
        return false;
    auto valid = [](Position p) {
        return std::abs(p.x) < 100000.f && std::abs(p.y) < 100000.f && std::abs(p.z) < 100000.f;
    };
    auto square = [](float d) { return d * d; };
    if (!valid(center) || !valid(sample) || !valid(actor))
        return false;
    float error = square(sample.x - actor.x) + square(sample.y - actor.y) + square(sample.z - actor.z);
    return error <= .25f && std::abs(sample.x - center.x) < 500.f && std::abs(sample.y - center.y) < 500.f &&
           std::abs(sample.z - center.z) < 100.f;
}
} // namespace WanderCenter
