#pragma once
#include <cmath>
#include <cstdint>
namespace EarlyRetry
{
enum class Reason
{
    none,
    missing,
    repeated
};
struct State
{
    std::uint64_t start{}, last{};
    unsigned count{};
    float issuedAt{};
    bool repeated{};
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
