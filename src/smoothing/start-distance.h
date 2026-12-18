#pragma once
#include <cmath>
namespace StartDistance
{
inline unsigned limitCm = 85;
// A missing or malformed setting must preserve the historical limit.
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
