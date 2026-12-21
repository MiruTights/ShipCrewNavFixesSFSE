#pragma once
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
inline constexpr auto ids = std::to_array<std::uint32_t>(
    {35677,  36017,  36511,  38742,  39609,  39613,  39626,  39627,  49574,  49578,  49589,  49590,
     49591,  49594,  49599,  57089,  57239,  59942,  64706,  70783,  70793,  70794,  70873,  70875,
     71041,  71608,  71745,  71807,  71809,  72276,  72282,  82033,  100905, 100917, 100930, 102957,
     103434, 103440, 103441, 103708, 103712, 103716, 123851, 123859, 125373, 133604, 133727, 133728,
     133875, 133880, 133988, 133989, 133990, 134034, 134089, 134106, 134112, 134119, 134126, 134127,
     134271, 134290, 134291, 134293, 134294, 134295, 134305, 134306, 134307, 134308,
#ifdef CREW_TRACE
     134309,
#endif
     134321, 134497, 134499, 134503, 134896, 134903, 134905, 134906, 134909, 134935, 134936, 135671,
     135694, 135701, 135702, 135705,
#ifdef CREW_PROBE
     135708, 135709,
#endif
     135707, 135710, 135725, 294615, 295172, 296814, 299268, 299459, 299465, 299530, 392794, 395134,
     398628, 428716, 429184, 451618, 452731, 452816, 471048, 471072, 471419, 471551, 479524, 500084,
     500978, 829762, 829766});
inline std::array<std::uintptr_t, ids.size()> offsets{};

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
};
/** @brief Symbol names are emitted in the failure report even when no address was found. */
inline constexpr const char *labels[] = {
#define SITE(name, ...) #name,
#include "site-catalog.inc"
#undef SITE
};
using Registry = std::array<Match, count>;
inline Registry registry{};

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
 */
bool resolve(const std::uint8_t *base, std::size_t size, Registry &result);

/** @brief Confirm staged bytes still belong to the exact instruction found at startup.
 * @param rva Patch start relative to the game image.
 * @param bytes Original instruction bytes supplied by the installer.
 * @param length Number of bytes being replaced.
 */
bool verified(std::uintptr_t rva, const void *bytes, std::size_t length) noexcept;

/** @brief Initialize the validated table of game offsets. */
bool initialize() noexcept;
} // namespace AL
