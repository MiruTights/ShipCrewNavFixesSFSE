#pragma once
#include "runtime/abi.h"
#include <array>
#include <cstddef>
#include <cstdint>
namespace AL
{
// Resolve the parent ID after SFSE initialization. Internal sites still require a verified runtime.
enum class Key : std::uint32_t;
/** @brief Address Library slot and symbolic site key. */
struct Location
{
    std::uint32_t slot;
    Key key;

    /** @brief Resolve this location relative to the loaded game image. */
    operator std::uintptr_t() const noexcept;
};
inline constexpr auto ids = std::to_array<std::uint32_t>({
#define CREW_ENTRY(name, id, section) id,
#define CREW_SITE(...)
#define CREW_LAYOUT(...)
#include "runtime-fields.inc"
#undef CREW_ENTRY
#undef CREW_SITE
#undef CREW_LAYOUT
});
using Offsets = std::array<std::uintptr_t, ids.size()>;

/** @brief A named instruction is distinct from its parent function entry. */
enum class Key : std::uint32_t
{
#define SITE(name, ...) name,
#include "site-catalog.inc"
#undef SITE
    Entry
};
inline constexpr auto count = static_cast<std::size_t>(Key::Entry);

/** @brief Preserve the verified bytes until the existing rollback batch owns them. */
struct Match
{
    std::uintptr_t rva{};
    std::array<std::uint8_t, 32> bytes{};
    std::size_t size{};
    unsigned candidates{};
    std::uintptr_t actualTarget{}; // Decoded destination for the dynamic report.
};
/** @brief Symbol names are emitted in the failure report even when no address was found. */
inline constexpr const char *labels[] = {
#define SITE(name, ...) #name,
#include "site-catalog.inc"
#undef SITE
};
using Registry = std::array<Match, count>;
/** @brief Validated offsets relative to a mesh view, never executable addresses. */
struct Layout
{
#define CREW_ENTRY(...)
#define CREW_SITE(...)
#define CREW_LAYOUT(name, field, expected) std::uint32_t field{};
#include "runtime-fields.inc"
#undef CREW_ENTRY
#undef CREW_SITE
#undef CREW_LAYOUT
};

/** @brief Values owned by the plugin after the provider and decoder have been destroyed. */
struct RuntimeAddresses
{
    Offsets entries{};
    Registry sites{};
    Layout layout{};
    CrewABI::Values abi{};
    CrewABI::Findings findings{};
    std::size_t imageSize{};
    struct Range
    {
        std::size_t begin{}, end{};
    };
    std::array<Range, 32> readOnly{};
    /** @brief Check a table pointer against the actual read-only PE sections.
     * @param base Loaded executable address.
     * @param pointer Candidate virtual table address.
     */
    bool table(std::uintptr_t base, std::uintptr_t pointer) const noexcept
    {
        if (pointer < base || pointer - base >= imageSize)
            return false;
        const auto rva = pointer - base;
        for (auto range : readOnly)
        {
            if (!range.end)
                break;
            if (rva >= range.begin && rva < range.end && range.end - rva >= sizeof(void *))
                return true;
        }
        return false;
    }
};
#ifdef CREW_OFFLINE_TEST
inline RuntimeAddresses fixture{};
inline auto &offsets = fixture.entries;
inline auto &registry = fixture.sites;
inline const auto &runtime = fixture;
#else
/** @brief Access the process-lifetime snapshot published once before hook preparation. */
const RuntimeAddresses &snapshot() noexcept;
inline const RuntimeAddresses &runtime = snapshot();
inline const auto &offsets = runtime.entries;
inline const auto &registry = runtime.sites;
#endif

inline const auto &abi = runtime.abi;

/** @brief Resolve to the entry point or the uniquely verified instruction. Missing sites have RVA zero. */
inline Location::operator std::uintptr_t() const noexcept
{
    return key == Key::Entry ? offsets[slot] : registry[static_cast<unsigned>(key)].rva;
}

/** @brief Bind a symbolic ID at compile time. Internal offsets are not accepted here.
 * @tparam Id Address Library entry.
 */
template <std::uint32_t Id>
inline constexpr Location at = []() consteval {
    for (std::uint32_t i = 0; i < ids.size(); ++i)
        if (ids[i] == Id)
            return Location{i, Key::Entry};
    throw "unlisted Address Library ID";
}();

namespace Sites
{
#define SITE(name, parent, ...) inline constexpr Location name{at<parent>.slot, Key::name};
#include "site-catalog.inc"
#undef SITE
} // namespace Sites

/** @brief Decode an image in virtual layout using the initialized offsets.
 * @param base Start of mapped executable.
 * @param size PE SizeOfImage.
 * @param[out] result Cleared on entry. Unconfirmed locations remain unavailable.
 * @param entries Runtime-specific Address Library RVAs.
 * @param[out] findings Optional independent operand observations.
 * @param partial Permit missing parents in an isolated diagnostic scan only.
 * @param[out] layout Optional destination for independently decoded mesh operands.
 */
bool resolve(const std::uint8_t *base, std::size_t size, Registry &result, const Offsets &entries = offsets,
             Layout *layout = nullptr, CrewABI::Findings *findings = nullptr, bool partial = false);

/** @brief Confirm staged bytes still belong to the exact instruction found at startup.
 * @param rva Patch start relative to the game image.
 * @param bytes Original instruction bytes supplied by the installer.
 * @param length Number of bytes being replaced.
 */
bool verified(std::uintptr_t rva, const void *bytes, std::size_t length) noexcept;

} // namespace AL
