#pragma once
#include <charconv>
#include <string_view>
#include <cstdint>
#include <array>
#include <cstring>

namespace WarpPolicy
{
inline int parse(std::string_view text) noexcept
{
    int value = -1;
    if (text.empty())
        return -1;
    auto end = text.data() + text.size();
    auto [p, err] = std::from_chars(text.data(), end, value);
    return err == std::errc{} && p == end && value >= -1 ? value : -1;
}
// Only the live request supplied by the planner can authorize a warp override.
// Package fields can change while the agent handles the same path failure.
constexpr const char *rejectRequest(std::uintptr_t input, std::uintptr_t request, std::uintptr_t liveType,
                                    std::uintptr_t savedType, bool sameGoal) noexcept
{
    if (!input || input != request)
        return "request";
    if (!savedType || savedType != liveType)
        return "type";
    return sameGoal ? nullptr : "goal";
}
constexpr bool allow(int limit, bool eligible, unsigned failures, unsigned threshold, bool bypass) noexcept
{
    if (!eligible || limit < 0)
        return failures >= threshold || bypass;
    return limit > 0 && failures >= static_cast<unsigned>(limit);
}
// The existing caller has shadow space and no live volatile registers here.
// mov rcx,rbx / mov rdx,rsi / call [rip+disp32] / test al,al / jz cleanup / nop
using Block = std::array<std::uint8_t, 17>;
inline bool encode(Block &bytes, std::uintptr_t site, std::uintptr_t cell) noexcept
{
    auto delta = std::int64_t(cell) - std::int64_t(site + 12);
    if (delta < INT32_MIN || delta > INT32_MAX)
        return false;
    bytes = {0x48, 0x89, 0xd9, 0x48, 0x89, 0xf2, 0xff, 0x15, 0, 0, 0, 0, 0x84, 0xc0, 0x74, 0x55, 0x90};
    auto disp = std::int32_t(delta);
    std::memcpy(bytes.data() + 8, &disp, 4);
    return true;
}
} // namespace WarpPolicy
