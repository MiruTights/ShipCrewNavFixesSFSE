#pragma once
#include <cmath>
#include <cstdint>
namespace EarlyRetry
{
/** @brief Eligibility outcome for a proposed early retry. */
enum class Reason
{
    none,
    missing,
    repeated
};

/** @brief Movement and timing data evaluated before replanning. */
struct State
{
    std::uint64_t start{}, last{};
    unsigned count{};
    float issuedAt{};
    bool repeated{};

    /**
     * @brief Evaluate retry eligibility for the current movement state.
     *
     * @param now Current monotonic tick count in milliseconds.
     * @param installed Installation timestamp in milliseconds.
     * @param fired Most recent retry timestamp in milliseconds.
     * @param submitted Whether a new request has been submitted.
     * @param recovery Whether recovery is active.
     * @param remaining Remaining path distance in meters.
     */
    Reason check(std::uint64_t now, std::uint64_t installed, std::uint64_t fired, bool submitted, bool recovery,
                 float remaining) const noexcept
    {
        if (recovery || submitted || !std::isfinite(remaining) || remaining < 0 || now < installed || now < last ||
            (count && now - last < 1500) || (count >= 2 && now - start < 20000))
            return Reason::none;
        if (fired)
        {
            if (now < fired || now - fired < 1500)
                return Reason::none;
        }
        else if (!repeated || now - installed < 650)
            return Reason::none;
        // Wait until the actor is much closer to the end, or has stopped at it.
        if (remaining > .35f && (remaining > 1.1f || remaining + .6f > issuedAt))
            return Reason::none;
        return fired ? Reason::missing : Reason::repeated;
    }

    /**
     * @brief Record the issued retry and remaining distance for subsequent rate limiting.
     *
     * @param now Current monotonic tick count in milliseconds.
     * @param remaining Remaining distance when the retry was issued.
     * @param retry Whether the issue counts against the retry budget.
     */
    void issue(std::uint64_t now, float remaining, bool retry) noexcept
    {
        if (retry)
        {
            if (!count || now - start >= 20000)
            {
                count = 0;
                start = now;
            }
            ++count;
            last = now;
        }
        issuedAt = remaining;
        repeated = false;
    }
};
} // namespace EarlyRetry
