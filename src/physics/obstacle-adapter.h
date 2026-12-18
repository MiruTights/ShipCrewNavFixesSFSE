#pragma once
#include <array>
#include <cstdint>
#include <optional>
namespace ObstacleAdapter
{
/** @brief Identity and placement of an obstacle reference. */
struct Reference
{
    std::uintptr_t address = 0, base = 0, cell = 0;
    unsigned id = 0, baseId = 0, cellId = 0, flags = 0, baseFlags = 0, cellFlags = 0;
    std::uint8_t type = 0, baseType = 0;
    std::array<float, 3> position{}, angles{}, minimum{}, maximum{};
};

/**
 * @brief Capture obstacle identity and placement before native collection.
 *
 * @param address Object reference address.
 * @param read Callback for reading native memory.
 */
template <class Reader> std::optional<Reference> Capture(std::uintptr_t address, Reader &&read)
{
    Reference r;
    r.address = address;
    std::uint8_t cellType = 0;
    if (!read(address + 0x2E, r.type) || r.type != 0x4A || !read(address + 0x28, r.id) || !r.id ||
        !read(address + 0x98, r.base) || !r.base || !read(r.base + 0x2E, r.baseType) || r.baseType < 0x1E ||
        r.baseType > 0x2F || !read(r.base + 0x28, r.baseId) || !r.baseId || !read(address + 0xB0, r.cell) ||
        !r.cell || !read(r.cell + 0x2E, cellType) || cellType != 0x49 || !read(r.cell + 0x28, r.cellId) ||
        (r.cellId >> 24) != 0xFF)
        return {};
    read(address + 0x20, r.flags);
    read(r.base + 0x20, r.baseFlags);
    read(r.cell + 0x48, r.cellFlags);
    read(address + 0x8C, r.position);
    read(address + 0x80, r.angles);
    read(r.base + 0x50, r.minimum);
    read(r.base + 0x5C, r.maximum);
    return r;
}

/** @brief Outcome of adapting an obstacle to the mesh builder. */
struct Decision
{
    bool eligible = false, cellAllowed = false, objectAllowed = false;
    unsigned added0 = UINT32_MAX;
};
} // namespace ObstacleAdapter
