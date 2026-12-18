#pragma once
#include "physics/floor-overlap.h"
#include "physics/pack-geometry.h"
#include <string_view>
namespace HavokTransform
{

/** @brief Point in shape or ship coordinates. */
using P = FloorOverlap::P;

/** @brief Transform between the local shape and the ship. */
using Matrix = std::array<float, 16>;

/**
 * @brief Extract a basis direction from a transform.
 *
 * @param m Shape transform.
 * @param i Basis axis index.
 */
inline P axis(const Matrix &m, unsigned i)
{
    return {m[4 * i], m[4 * i + 1], m[4 * i + 2]};
}

/**
 * @brief Compare transformed points within the geometric tolerance.
 *
 * @param a First transformed position.
 * @param b Second transformed position.
 * @param tolerance Allowed positional error.
 */
inline bool nearPoint(P a, P b, float tolerance = .002f)
{
    for (int j = 0; j < 3; ++j)
        if (!(std::abs(a[j] - b[j]) <= tolerance))
            return false;
    return true;
}

/**
 * @brief Check that the transform is usable for collision projection.
 *
 * @param m Transform to validate.
 */
inline bool valid(const Matrix &m)
{
    for (auto a : m)
        if (!std::isfinite(a))
            return false;
    auto x = axis(m, 0), y = axis(m, 1);
    return m[15] >= .1f && m[15] <= 5.f && std::abs(FloorOverlap::dot(x, x) - 1) < .002 &&
           std::abs(FloorOverlap::dot(y, y) - 1) < .002 && std::abs(FloorOverlap::dot(x, y)) < .002 &&
           nearPoint(FloorOverlap::cross(x, y), axis(m, 2));
}
// Derive a second scale from the reference bounds and the unpadded native box.
// This only validates the NiTransform. It does not query the local47 catalog.
/**
 * @brief Estimate a uniform scale by fitting local bounds to adjusted collision bounds.
 *
 * @param lo Lower local bounds.
 * @param hi Upper local bounds.
 * @param min Lower collision bounds.
 * @param max Upper collision bounds.
 */
inline double fit(P lo, P hi, P min, P max)
{
    double raw[] = {min[0] + .071, min[1] + .071, min[2] + .071, max[0] - .071, max[1] - .071, max[2] + .1575};
    double b[] = {lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]}, n = 0, d = 0;
    for (int j = 0; j < 6; ++j)
    {
        n += b[j] * raw[j];
        d += b[j] * b[j];
    }
    if (!(d > 1.e-6))
        return 0;
    double s = n / d;
    if (!(s >= .1 && s <= 5))
        return 0;
    for (int j = 0; j < 6; ++j)
        if (!(std::abs(raw[j] - s * b[j]) < .001))
            return 0;
    return s;
}

/**
 * @brief Check closure of the transformed geometry.
 *
 * @param faces Collision triangles whose edges should form a closed surface.
 */
inline bool closed(const std::vector<FloorOverlap::Tri> &faces)
{
    if (faces.size() < 4 || faces.size() > 384)
        return false;
    std::map<std::pair<P, P>, unsigned> edges;
    for (auto &f : faces)
    {
        for (auto &p : f)
            for (float x : p)
                if (!(std::abs(x) < 16))
                    return false;
        for (int i = 0; i < 3; ++i)
        {
            auto a = f[i], b = f[(i + 1) % 3];
            if (a == b)
                return false;
            if (b < a)
                std::swap(a, b);
            if (++edges[{a, b}] > 2)
                return false;
        }
    }
    return std::all_of(edges.begin(), edges.end(), [](auto &item) { return item.second == 2; });
}
} // namespace HavokTransform
