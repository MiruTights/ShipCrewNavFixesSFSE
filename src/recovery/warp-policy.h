#pragma once
#include <charconv>
#include <string_view>
#include <cstdint>
#include <array>
#include <cstring>

namespace WarpPolicy
{
/**
 * @brief Parse the failure threshold with native behavior as the fallback.
 *
 * @param text Failure limit setting as text.
 */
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
/**
 * @brief Explain why a live request cannot use the recorded warp policy.
 *
 * @param input Request passed to the decision hook.
 * @param request Request recorded at submission.
 * @param liveType Current request type address.
 * @param savedType Type address recorded at submission.
 * @param sameGoal Whether the goal is unchanged or a verified mutable goal.
 */
constexpr const char *rejectRequest(std::uintptr_t input, std::uintptr_t request, std::uintptr_t liveType,
                                    std::uintptr_t savedType, bool sameGoal) noexcept
{
    if (!input || input != request)
        return "request";
    if (!savedType || savedType != liveType)
        return "type";
    return sameGoal ? nullptr : "goal";
}

/**
 * @brief Decide whether the failure count permits a warp in the current scope.
 *
 * @param limit Negative selects native behavior, zero blocks ordinary failure warps and positive values
 *     set the failure count.
 * @param eligible Whether the request is subject to the ship policy.
 * @param failures Current failure count on the movement agent.
 * @param threshold Native failure threshold.
 * @param bypass Whether the game has requested a forced move.
 */
constexpr bool allow(int limit, bool eligible, unsigned failures, unsigned threshold, bool bypass) noexcept
{
    if (!eligible || limit < 0)
        return failures >= threshold || bypass;
    return limit > 0 && failures >= static_cast<unsigned>(limit);
}
// The existing caller has shadow space and no live volatile registers here.
// mov rcx,rbx / mov rdx,rsi / call [rip+disp32] / test al,al / jz cleanup / nop
/** @brief Instruction storage for the native failure branch. */
using Block = std::array<std::uint8_t, 17>;

/**
 * @brief Encode the callback and continuation displacements for the replacement branch.
 *
 * @param[out] bytes Replacement instruction bytes.
 * @param site Address of the patched instructions.
 * @param cell Address of the callback pointer slot.
 */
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
