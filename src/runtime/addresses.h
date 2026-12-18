// Keep the ID list sorted. Each site stores a slot plus an instruction displacement within the relocated
// function.
#pragma once
#include <array>
#include <cstdint>
namespace AL
{
// Resolve the parent ID after SFSE initialization. Internal sites still require a verified runtime.
/** @brief Address Library slot and displacement within the resolved function. */
struct Location
{
    std::uint32_t slot;
    std::uint32_t displacement;

    /** @brief Resolve this location relative to the loaded game image. */
    operator std::uintptr_t() const noexcept;
};
inline constexpr auto ids = std::to_array<std::uint32_t>({
    35677,  36017,  36511,  38742,  39609,  39613,  39626,  39627,  49574,  49578,  49589,  49590,  49591,  49594,
    49599,  57089,  57239,  59942,  64706,  70783,  70793,  70794,  70873,  70875,  71041,  71608,  71745,  71807,
    71809,  72276,  72282,  82033,  100905, 100917, 100930, 102957, 103434, 103440, 103441, 103708, 103712, 103716,
    123851, 123859, 125373, 133604, 133727, 133728, 133875, 133880, 134034, 134089, 134106, 134112, 134119, 134126,
    134127, 134271, 134290, 134291, 134293, 134294, 134295, 134305, 134306, 134307, 134308,
#ifdef CREW_TRACE
    134309,
#endif
    134321, 134497,
    134499, 134503, 134896, 134903, 134905, 134906, 134909, 134935, 134936, 135671, 135694, 135701, 135702, 135705,
#ifdef CREW_PROBE
    135708, 135709,
#endif
    135707, 135710, 135725, 294615, 295172, 296814, 299268, 299459, 299465, 299530, 392794, 395134, 398628, 428716,
    429184, 451618, 452731, 452816, 471048, 471072, 471419, 471551, 479524, 500084, 829762, 829766});
inline std::array<std::uintptr_t, ids.size()> offsets{};

/** @brief Resolve the stored slot and instruction displacement to an image-relative offset. */
inline Location::operator std::uintptr_t() const noexcept
{
    return offsets[slot] + displacement;
}
template <std::uint32_t Id, std::uint32_t Delta = 0>
inline constexpr Location at = []() consteval {
    for (std::uint32_t i = 0; i < ids.size(); ++i)
        if (ids[i] == Id)
            return Location{i, Delta};
    throw "unlisted Address Library ID";
}();

/** @brief Initialize the validated table of game offsets. */
bool initialize() noexcept;
} // namespace AL
