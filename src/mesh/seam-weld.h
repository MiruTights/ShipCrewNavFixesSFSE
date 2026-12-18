#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace SeamWeld
{
/** @brief Native navigation vertex with its engine flags. */
struct Vertex
{
    float x, y, z;
    std::uint32_t flags;
};

/** @brief Face indices, adjacency and traversal metadata in engine layout. */
struct Triangle
{
    std::array<std::uint16_t, 3> vertices;
    std::array<std::uint16_t, 3> neighbors;
    float height;
    std::uint32_t flags;
    std::uint32_t extra;
};

/** @brief Record of a repaired edge and its subdivision pass. */
struct Join
{
    std::uint16_t triangle;
    std::uint16_t from, to;
    std::uint16_t parts;
    std::size_t pass;
    double overlapMeters = 0;
};

/** @brief Rebuilt topology and accounting for deferred seam conflicts. */
struct Result
{
    std::vector<Triangle> triangles;
    std::vector<Join> joins;
    std::size_t passes = 0;
    std::size_t deferredConflicts = 0;
};

/**
 * @brief Build a welded triangle array without modifying the input views.
 *
 * @param vertices Stable vertex storage referenced by every input face.
 * @param triangles Source topology, including reciprocal neighbor indices.
 * @param maxOverlapMeters Additional overlap allowed when matching seams, in meters.
 *
 * @return An empty triangle vector if no join was applied, otherwise the replacement topology.
 */
Result Build(std::span<const Vertex> vertices, std::span<const Triangle> triangles, double maxOverlapMeters = 0);
} // namespace SeamWeld
