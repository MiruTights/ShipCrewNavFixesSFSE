#pragma once
#include <array>
#include <cstdint>
#include <span>
namespace RetryPolicy
{
inline bool independent = false, preserve = false;
// A failed first pass can still own the only complete chain. Later passes may see partial input.
constexpr bool prepare(bool enabled, unsigned attempt, bool saved)
{
    return !saved && (attempt == 3 || (enabled && attempt == 1));
}
// An early plan carries its own mesh witness. A late plan depends on the final full chain.
constexpr bool finish(bool early, unsigned attempt, bool full)
{
    return early ? attempt >= 1 && attempt <= 3 : attempt == 3 && full;
}
// Only consider exclusions appended by the first failed smoothing pass.
struct Evidence
{
    std::uintptr_t mesh{};
    unsigned first{}, last{}, before{}, total{};
    std::array<TrialInput::Key, 128> saved{};
    std::array<unsigned short, 768> path{};
    unsigned count{};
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
