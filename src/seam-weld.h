#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace SeamWeld
{
struct Vertex
{
    float x, y, z;
    std::uint32_t flags;
};

struct Triangle
{
    std::array<std::uint16_t, 3> vertices;
    std::array<std::uint16_t, 3> neighbors;
    float height;
    std::uint32_t flags;
    std::uint32_t extra;
};

struct Join
{
    std::uint16_t triangle;
    std::uint16_t from, to;
    std::uint16_t parts;
    std::size_t pass;
    double overlapMeters = 0;
};

struct Result
{
    std::vector<Triangle> triangles;
    std::vector<Join> joins;
    std::size_t passes = 0;
    std::size_t deferredConflicts = 0;
};

Result Build(std::span<const Vertex> vertices, std::span<const Triangle> triangles, double maxOverlapMeters = 0);
} // namespace SeamWeld
