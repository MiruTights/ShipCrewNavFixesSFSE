#include "runtime/addresses.h"
#pragma once
#include <array>
#include <cstdint>
#include <cmath>
namespace FilterWidth
{
constexpr AL::Location site = AL::Sites::FilterWidth;
constexpr std::array<uint8_t, 8> cmpBytes{0xC5, 0xDA, 0x59, 0xCC, 0xC5, 0xF8, 0x2F, 0xD1};
constexpr std::array<uint8_t, 7> nextBytes{0x0F, 0x93, 0xC0, 0x84, 0xC0, 0x75, 0x0B};
inline float cap2 = 0;

/** @brief Result and reason for a request width comparison. */
struct Decision
{
    const char *reason;
    bool changed;
};
// Compare squared XY lengths exactly as the two native sites do. For unflagged
// endpoints mode 1 can extend the segment. Never infer a saved edge in that case.
/**
 * @brief Determine whether the configured cap applies to the current filter mode.
 *
 * @param mode Native request filter mode.
 * @param both Whether both endpoint flags are set.
 * @param squared Squared edge length.
 * @param stock Native minimum width.
 * @param effective Width after applying the configured cap.
 * @param rejected Whether the native filter rejected the edge.
 * @param memory Whether the portal was excluded by retry history.
 */
inline Decision classify(unsigned mode, bool both, float squared, float stock, float effective, bool rejected,
                         bool memory)
{
    if (memory)
        return {"remembered_portal", false};
    if ((mode != 1 && mode != 2) || !std::isfinite(squared) || squared < 0 || !std::isfinite(stock) ||
        stock <= 0 || !std::isfinite(effective) || effective <= 0)
        return {"unknown", false};
    if (mode == 2 && !both)
        return {rejected ? "unexpected_unflagged" : "flags_skip", false};
    const bool shortNow = squared < effective * effective;
    if (rejected)
    {
        if (!shortNow)
            return {"unexpected_width_pass", false};
        if (both)
            return {"flagged_width", false};
        return {"endpoint_clearance", false};
    }
    if (shortNow)
        return {both ? "unexpected_width_reject" : "endpoint_pass", false};
    if (squared < stock * stock)
        return {both ? "cap_pass" : "cap_skips_endpoint_test", both};
    return {"stock_pass", false};
}
} // namespace FilterWidth
