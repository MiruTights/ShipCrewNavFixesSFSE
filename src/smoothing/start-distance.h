#pragma once
#include <cmath>
namespace StartDistance
{
inline unsigned limitCm = 85;
// A missing or malformed setting must preserve the historical limit.
/**
 * @brief Parse the configured start distance limit in centimeters.
 *
 * @param text Start distance setting in centimeters.
 */
inline unsigned parse(const wchar_t *text) noexcept
{
    if (!text || !*text)
        return 85;
    unsigned n = 0;
    for (; *text; ++text)
    {
        if (*text < L'0' || *text > L'9')
            return 85;
        n = n * 10 + unsigned(*text - L'0');
        if (n > 100000)
            return 85;
    }
    return n;
}

/**
 * @brief Explain why a displaced start cannot reuse the current route.
 *
 * @param readable Whether the current start could be read.
 * @param distance Measured start displacement in meters.
 * @param sameTask Whether task identity is unchanged.
 * @param sameGoal Whether the destination is unchanged.
 * @param cm Configured maximum displacement in centimeters.
 */
inline const char *reject(bool readable, float distance, bool sameTask, bool sameGoal, unsigned cm) noexcept
{
    if (!readable)
        return "actor_unreadable";
    if (!std::isfinite(distance) || distance < 0)
        return "position_invalid";
    if (!sameTask)
        return "task_changed";
    if (!sameGoal)
        return "goal_changed";
    if (cm && distance > float(cm) / 100.f)
        return "start_distance";
    return nullptr;
}
} // namespace StartDistance
