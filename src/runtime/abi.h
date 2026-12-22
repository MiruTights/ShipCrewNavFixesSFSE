#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace CrewABI
{
/** @brief One owner-qualified key per contract. Sizes and strides are byte counts. */
enum class Key : unsigned
{
#define ABI_FIELD(kind, name, value, group) kind##name,
#include "abi-fields.inc"
#undef ABI_FIELD
    Count
};
inline constexpr auto count = static_cast<unsigned>(Key::Count);

/** @brief Approved values are immutable after startup. Keep storage extents compile-time constants. */
struct Values
{
#define ABI_FIELD(kind, name, value, group) unsigned kind##name = value;
#include "abi-fields.inc"
#undef ABI_FIELD
};
inline constexpr Values profile{};

/** @brief Catalog metadata used during startup only. */
struct Field
{
    const char *kind, *name, *group;
    unsigned expected;
};
inline constexpr Field fields[] = {
#define ABI_FIELD(kind, name, value, group) {#kind, #name, #group, value},
#include "abi-fields.inc"
#undef ABI_FIELD
};
static_assert(std::size(fields) == count);

/** @brief Observations never grant permission to enlarge a native buffer or change ownership. */
struct Evidence
{
    unsigned value{}, rules{}, matched{};
    bool conflict{}, ambiguous{};
    /** @brief Classify agreements separately from unsupported fields.
     * @param expected Reviewed value for the selected layout family.
     */
    const char *status(unsigned expected) const noexcept
    {
        if (!rules)
            return "ProfileOnly";
        if (conflict || (matched && expected != value))
            return "Rejected";
        if (ambiguous || rules != matched)
            return "Unverified";
        return matched > 1 ? "DynamicVerified" : "OperandMatched";
    }
};
using Audit = std::array<Evidence, count>;

/** @brief A single instruction observation for reporting source disagreement. */
struct Finding
{
    unsigned id{}, matches{}, value{};
    Key key{};
};
inline constexpr size_t ruleCount = 28;
using Findings = std::array<Finding, ruleCount>;

/** @brief Aggregate independent rules. Missing or ambiguous sources never count as votes.
 * @param findings Results from one executable.
 */
inline Audit summarize(const Findings &findings) noexcept
{
    Audit result{};
    for (auto &f : findings)
    {
        if (!f.id)
            continue;
        auto &item = result[static_cast<unsigned>(f.key)];
        ++item.rules;
        if (f.matches != 1)
        {
            item.ambiguous |= f.matches > 1;
            continue;
        }
        if (item.matched && item.value != f.value)
            item.conflict = true;
        if (!item.matched)
            item.value = f.value;
        ++item.matched;
    }
    return result;
}
} // namespace CrewABI
