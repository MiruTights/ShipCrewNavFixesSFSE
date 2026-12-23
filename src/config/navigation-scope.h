#pragma once
#include <cstdint>

namespace NavigationScope
{
/** @brief Read once at startup. Exterior ownership alone never identifies an outpost. */
inline bool shipFixes = true;
inline bool outpostRequested = false;

/** @brief Native parent cell sampled from a live reference. */
struct Cell
{
    std::uintptr_t address{};
    unsigned id{};
    bool ship{};

    bool operator==(const Cell &) const = default;
};

/**
 * @brief Classify a cell using the interior flag and descriptor tested by GetSpaceship(true).
 * @param address Candidate parent cell, never inferred from player position.
 * @param layout Active runtime offsets.
 * @param read Checked game memory reader.
 */
template <class Layout, class Reader>
Cell identify(std::uintptr_t address, const Layout &layout, Reader read) noexcept
{
    std::uint8_t type{}, flags{}, kind{};
    std::uintptr_t descriptor{};
    unsigned id{};
    if (!address || !read(address + layout.OffsetFormType, type) || type != 0x49 ||
        !read(address + layout.OffsetFormId, id) || !id || !read(address + layout.OffsetCellFlags, flags))
        return {};
    const bool ship = (id >> 24) == 0xFF && (flags & 1) &&
                      read(address + layout.OffsetCellDescriptor, descriptor) && descriptor &&
                      read(descriptor + layout.OffsetInteriorKind, kind) && kind == 1;
    return {address, id, ship};
}

/** @brief Evidence from the active job only. Conflicting cells permanently veto this pass. */
struct Evidence
{
    Cell owner{};
    unsigned matches{};
    bool mixed{};

    /** @brief Include a freshly validated volume owner.
     * @param cell Source cell rechecked against its current reference.
     */
    void add(Cell cell) noexcept
    {
        if (!matches)
            owner = cell;
        mixed |= !cell.address || cell != owner;
        ++matches;
    }

    /** @brief Allow edits only for one positively identified ship interior.
     * @param enabled Effective ship preference.
     */
    bool permits(bool enabled) const noexcept
    {
        return enabled && matches && !mixed && owner.ship && owner.id;
    }
};
} // namespace NavigationScope
