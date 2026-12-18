#pragma once
#include "mesh/seam-weld.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>

namespace ShipCorridor
{
static_assert(sizeof(SeamWeld::Vertex) == 16 && sizeof(SeamWeld::Triangle) == 24);

/** @brief Outcome of validating a native ship corridor. */
enum class Status
{
    not_checked,
    verified,
    context_mismatch,
    search_failed,
    invalid_array,
    different_mesh,
    unreadable,
    allocation_failed,
    endpoint_mismatch,
    invalid_triangle,
    inactive_triangle,
    invalid_vertex,
    missing_reciprocal,
    complex_side
};

/**
 * @brief Return a readable name for a validation result.
 *
 * @param s Corridor validation status to describe.
 */
inline const char *Name(Status s) noexcept
{
    switch (s)
    {
#define SC_CASE(x)                                                                                                \
    case Status::x:                                                                                               \
        return #x
        SC_CASE(not_checked);
        SC_CASE(verified);
        SC_CASE(context_mismatch);
        SC_CASE(search_failed);
        SC_CASE(invalid_array);
        SC_CASE(different_mesh);
        SC_CASE(unreadable);
        SC_CASE(allocation_failed);
        SC_CASE(endpoint_mismatch);
        SC_CASE(invalid_triangle);
        SC_CASE(inactive_triangle);
        SC_CASE(invalid_vertex);
        SC_CASE(missing_reciprocal);
        SC_CASE(complex_side);
#undef SC_CASE
    }
    return "unknown";
}

/** @brief Evidence collected while checking a sequence of connected faces. */
struct Proof
{
    Status status = Status::not_checked;
    unsigned failedIndex = UINT32_MAX, count = 0, links = 0, duplicates = 0;
    float minZ = std::numeric_limits<float>::infinity(), maxZ = -std::numeric_limits<float>::infinity();

    /** @brief Report whether corridor validation succeeded. */
    explicit operator bool() const noexcept
    {
        return status == Status::verified;
    }
};

/**
 * @brief Check endpoints, adjacency and link consistency of the selected chain.
 *
 * @param path Ordered triangle indices along the corridor.
 * @param faces Mesh triangles and their neighbor links.
 * @param vertices Mesh vertices indexed by the faces.
 * @param start Expected first face.
 * @param goal Expected final face.
 */
inline Proof Validate(std::span<const unsigned> path, std::span<const SeamWeld::Triangle> faces,
                      std::span<const SeamWeld::Vertex> vertices, unsigned start, unsigned goal) noexcept
{
    Proof p;
    p.count = static_cast<unsigned>(path.size());
    if (path.empty())
    {
        p.status = Status::invalid_array;
        return p;
    }
    if (path.front() != start || path.back() != goal)
    {
        p.status = Status::endpoint_mismatch;
        return p;
    }
    for (unsigned i = 0; i < path.size(); ++i)
    {
        p.failedIndex = i;
        const auto id = path[i];
        if (id >= faces.size())
        {
            p.status = Status::invalid_triangle;
            return p;
        }
        const auto &a = faces[id];
        if (a.flags & 0x28)
        {
            p.status = Status::inactive_triangle;
            return p;
        }
        for (auto v : a.vertices)
        {
            if (v >= vertices.size() || !std::isfinite(vertices[v].x) || !std::isfinite(vertices[v].y) ||
                !std::isfinite(vertices[v].z))
            {
                p.status = Status::invalid_vertex;
                return p;
            }
            p.minZ = std::min(p.minZ, vertices[v].z);
            p.maxZ = std::max(p.maxZ, vertices[v].z);
        }
        if (!i)
            continue;
        const auto prev = path[i - 1];
        if (prev == id)
        {
            ++p.duplicates;
            continue;
        }
        const auto &b = faces[prev];
        bool linked = false, complex = false;
        for (unsigned x = 0; x < 3; ++x)
            for (unsigned y = 0; y < 3; ++y)
            {
                if (b.neighbors[x] == id && a.neighbors[y] == prev && b.vertices[x] == a.vertices[(y + 1) % 3] &&
                    b.vertices[(x + 1) % 3] == a.vertices[y])
                {
                    if ((b.flags & (1u << x)) || (a.flags & (1u << y)))
                        complex = true;
                    else
                        linked = true;
                }
            }
        if (!linked)
        {
            p.status = complex ? Status::complex_side : Status::missing_reciprocal;
            return p;
        }
        ++p.links;
    }
    p.failedIndex = UINT32_MAX;
    p.status = Status::verified;
    return p;
}
} // namespace ShipCorridor
