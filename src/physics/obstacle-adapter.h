#pragma once
#include "runtime/addresses.h"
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
    if (!read(address + AL::abi.OffsetFormType, r.type) || r.type != 0x4A ||
        !read(address + AL::abi.OffsetFormId, r.id) || !r.id ||
        !read(address + AL::abi.OffsetReferenceBase, r.base) || !r.base ||
        !read(r.base + AL::abi.OffsetFormType, r.baseType) || r.baseType < 0x1E || r.baseType > 0x2F ||
        !read(r.base + AL::abi.OffsetFormId, r.baseId) || !r.baseId ||
        !read(address + AL::abi.OffsetReferenceParentCell, r.cell) || !r.cell ||
        !read(r.cell + AL::abi.OffsetFormType, cellType) || cellType != 0x49 ||
        !read(r.cell + AL::abi.OffsetFormId, r.cellId) || (r.cellId >> 24) != 0xFF)
        return {};
    read(address + AL::abi.OffsetFormFlags, r.flags);
    read(r.base + AL::abi.OffsetFormFlags, r.baseFlags);
    read(r.cell + AL::abi.OffsetCellFlags, r.cellFlags);
    read(address + AL::abi.OffsetReferencePosition, r.position);
    read(address + AL::abi.OffsetReferenceAngles, r.angles);
    read(r.base + AL::abi.OffsetBaseObjectMin, r.minimum);
    read(r.base + AL::abi.OffsetBaseObjectMax, r.maximum);
    return r;
}

/** @brief Outcome of adapting an obstacle to the mesh builder. */
struct Decision
{
    bool eligible = false, cellAllowed = false, objectAllowed = false;
    unsigned added0 = UINT32_MAX;
};
} // namespace ObstacleAdapter
