// A mesh pointer may outlive its contents. Capture array identity and a fingerprint before reusing corridor
// evidence.
#include <type_traits>
#pragma once
#include "runtime/addresses.h"
#include "smoothing/corridor-feedback.h"
#include <utility>

// A transient search hint, confirmed by a complete native smoothing result.
// Never changes navigation topology or owns native pointers/references.
namespace CorridorMemory
{
/** @brief Compact record of geometry used by a corridor. */
struct Stamp
{
    std::uintptr_t mesh = 0, info = 0, vertices = 0, faces = 0;
    unsigned vertexCount = 0, faceCount = 0, meshId = 0;
    std::uint64_t hash = 0;

    /**
     * @brief Compare two corridor stamps for exact agreement.
     *
     * @par Parameters in declaration order
     * 1. Other corridor stamp to compare.
     */
    bool operator==(const Stamp &) const = default;
};

/** @brief Corridor and mesh evidence retained across attempts. */
struct Verified
{
    CorridorFeedback::Portal portal{};
    Stamp stamp{};
    std::uint64_t tick = 0, source = 0;
};

/**
 * @brief Check whether the recorded evidence rules out this alternative.
 *
 * @param memory Verified corridor containing remembered exclusions.
 * @param mesh Navigation mesh address.
 * @param triangle Incident triangle index.
 * @param side Local side index from zero to two.
 */
inline bool Rejects(const Verified &memory, std::uintptr_t mesh, unsigned triangle, unsigned side) noexcept
{
    const auto &p = memory.portal;
    return mesh == p.mesh && ((triangle == p.triangle && side == p.side) ||
                              (triangle == p.reverseTriangle && side == p.reverseSide));
}

/**
 * @brief Verify that the recorded corridor is still current.
 *
 * @param memory Saved corridor proof.
 * @param now Current monotonic tick count in milliseconds.
 */
inline bool Fresh(const Verified &memory, std::uint64_t now) noexcept
{
    return memory.tick && now >= memory.tick && now - memory.tick <= 30000;
}

/**
 * @brief Refresh the stored proof after checking live geometry.
 *
 * @param[in,out] current Cached proof to renew.
 * @param used Proof used by the completed attempt.
 * @param confirmed Latest validated mesh stamp.
 * @param full Whether a full path was produced.
 * @param owned Whether the caller still owns the request.
 * @param now Current monotonic tick count in milliseconds.
 */
inline bool Renew(Verified &current, const Verified &used, const Stamp &confirmed, bool full, bool owned,
                  std::uint64_t now) noexcept
{
    if (!full || !owned || !Fresh(used, now) || !Fresh(current, now) || current.source != used.source ||
        current.stamp != used.stamp || confirmed != used.stamp || current.portal.Key() != used.portal.Key() ||
        current.portal.Key(true) != used.portal.Key(true))
        return false;
    current.tick = std::max(current.tick, now);
    return true;
}

/**
 * @brief Capture the chain and its mesh evidence for later validation.
 *
 * @param p Portal whose neighborhood must remain stable.
 * @param read Callback for reading native memory.
 * @param inspect Optional callback for examining the captured geometry.
 */
template <bool checkPortal = true, class Reader, class Inspect = std::nullptr_t>
std::optional<Stamp> Capture(const CorridorFeedback::Portal &p, Reader &&read, Inspect inspect = nullptr)
{
    try
    {
        Stamp s;
        s.mesh = p.mesh;
        const auto get = [&](std::uintptr_t address, auto &value) { return read(address, &value, sizeof(value)); };
        if (!p.mesh || (checkPortal && (p.side >= 3 || p.reverseSide >= 3)) ||
            !get(p.mesh + AL::abi.OffsetViewInfo, s.info) || !s.info ||
            !get(s.info + AL::abi.OffsetMeshInfoIdentity, s.meshId) ||
            !get(p.mesh + AL::abi.OffsetViewVertexCount, s.vertexCount) || !s.vertexCount ||
            s.vertexCount > 65535 || !get(p.mesh + AL::abi.OffsetViewFaceCount, s.faceCount) || !s.faceCount ||
            s.faceCount > 65535 ||
            (checkPortal &&
             (p.triangle >= s.faceCount || p.reverseTriangle >= s.faceCount || p.triangle == p.reverseTriangle)) ||
            !get(p.mesh + AL::abi.OffsetViewVertices, s.vertices) || !s.vertices ||
            !get(p.mesh + AL::abi.OffsetViewFaces, s.faces) || !s.faces)
            return {};
        std::vector<SeamWeld::Vertex> vertices(s.vertexCount);
        std::vector<SeamWeld::Triangle> faces(s.faceCount);
        if (!read(s.vertices, vertices.data(), vertices.size() * sizeof(vertices[0])) ||
            !read(s.faces, faces.data(), faces.size() * sizeof(faces[0])))
            return {};
        if constexpr (checkPortal)
        {
            const auto &a = faces[p.triangle];
            const auto &b = faces[p.reverseTriangle];
            if ((a.flags | b.flags) & 0x28 || (a.flags & (1u << p.side)) || (b.flags & (1u << p.reverseSide)) ||
                a.neighbors[p.side] != p.reverseTriangle || b.neighbors[p.reverseSide] != p.triangle ||
                a.vertices[p.side] != b.vertices[(p.reverseSide + 1) % 3] ||
                a.vertices[(p.side + 1) % 3] != b.vertices[p.reverseSide] || a.vertices[p.side] >= s.vertexCount ||
                a.vertices[(p.side + 1) % 3] >= s.vertexCount)
                return {};
        }
        else
        {
            Stamp current{};
            current.mesh = s.mesh;
            if (!get(s.mesh + AL::abi.OffsetViewInfo, current.info) || current.info != s.info ||
                !get(current.info + AL::abi.OffsetMeshInfoIdentity, current.meshId) ||
                !get(s.mesh + AL::abi.OffsetViewVertexCount, current.vertexCount) ||
                !get(s.mesh + AL::abi.OffsetViewFaceCount, current.faceCount) ||
                !get(s.mesh + AL::abi.OffsetViewVertices, current.vertices) ||
                !get(s.mesh + AL::abi.OffsetViewFaces, current.faces) || current != s)
                return {};
        }
        s.hash = 14695981039346656037ull;
        const auto hash = [&](const void *data, std::size_t size) {
            auto *bytes = static_cast<const unsigned char *>(data);
            for (std::size_t i = 0; i < size; ++i)
            {
                s.hash ^= bytes[i];
                s.hash *= 1099511628211ull;
            }
        };
        hash(vertices.data(), vertices.size() * sizeof(vertices[0]));
        hash(faces.data(), faces.size() * sizeof(faces[0]));
        if constexpr (!std::is_same_v<Inspect, std::nullptr_t>)
            inspect(vertices, faces);
        return s;
    }
    catch (...)
    {
        return {};
    }
}
} // namespace CorridorMemory
