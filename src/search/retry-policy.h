#pragma once
#include <array>
#include <cstdint>
#include <span>
namespace RetryPolicy
{
#ifdef CREW_DEV
inline bool independent = false, preserve = false;
#else
inline constexpr bool preserve = false;
#endif
// A failed first pass can still own the only complete chain. Later passes may see partial input.
/**
 * @brief Decide when to prepare a progressive prefix from the full chain.
 *
 * @param enabled Whether early prefix capture is enabled.
 * @param attempt One-based search attempt.
 * @param saved Whether a prefix has already been retained.
 */
constexpr bool prepare(bool enabled, unsigned attempt, bool saved)
{
    return !saved && (attempt == 3 || (enabled && attempt == 1));
}
// An early plan carries its own mesh witness. A late plan depends on the final full chain.
/**
 * @brief Check that the saved prefix is valid for the current attempt.
 *
 * @param early Whether the prefix was saved on the first pass.
 * @param attempt One-based search attempt.
 * @param full Whether the current pass still has a complete chain.
 */
constexpr bool finish(bool early, unsigned attempt, bool full)
{
    return early ? attempt >= 1 && attempt <= 3 : attempt == 3 && full;
}
// Only consider exclusions appended by the first failed smoothing pass.
/** @brief First-pass chain and exclusion list retained for an independent retry. */
struct Evidence
{
    std::uintptr_t mesh{};
    unsigned first{}, last{}, before{}, total{};
    std::array<TrialInput::Key, 128> saved{};
    std::array<unsigned short, 768> path{};
    unsigned count{};

    /**
     * @brief Verify that the live exclusions still correspond to the captured failure.
     *
     * @param current Live exclusion keys to compare with the captured failure.
     */
    bool matches(std::span<const TrialInput::Key> current) const
    {
        if (!mesh || total <= before || total > saved.size() || current.size() != total || count < 3 ||
            count > path.size())
            return false;
        for (unsigned i = 0; i < total; ++i)
            if (!saved[i].same(current[i]) || saved[i].mesh != mesh || saved[i].side >= 3)
                return false;
        return true;
    }
    // Reopen one directed edge (or its reciprocal pair) only in the trial input.
    /**
     * @brief Copy the trial list without the selected rejection and its optional reverse.
     *
     * @param[out] trial Scratch key storage for the alternate search.
     * @param skip Index of the newly rejected transition to omit.
     * @param reverse Index of its reciprocal transition when present.
     *
     * @note Preserve exclusions inherited from earlier searches. Only remove keys appended by the failed
     *     pass.
     */
    unsigned copyWithout(TrialInput::Trial &trial, unsigned skip, unsigned reverse) const
    {
        if (skip < before || skip >= total || total > saved.size())
            return 0;
        unsigned n = 0;
        for (unsigned i = 0; i < total; ++i)
            if (i != skip && (i < before || i != reverse))
                trial.keys[n++] = saved[i];
        return n;
    }
};
} // namespace RetryPolicy
