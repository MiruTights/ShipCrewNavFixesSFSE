#pragma once
#include "runtime/runtime-provider.h"
#include <algorithm>

namespace CrewRuntime
{
/** @brief Keep missing parents isolated. Never publish this candidate to gameplay.
 * @param env Runtime and library table, possibly incomplete.
 * @param[out] out Observations for the diagnostic report.
 * @return True if every implemented requirement matched. Unverified extents remain unknown.
 */
inline bool Inspect(const Environment &env, AL::RuntimeAddresses &out)
{
    out = {};
    out.imageSize = env.size;
    FilterEntries(env, out.entries);
    bool ok = AL::resolve(env.base, env.size, out.sites, out.entries, &out.layout, &out.findings, true);
    auto audit = CrewABI::summarize(out.findings);
    for (unsigned i = 0; i < CrewABI::count; ++i)
    {
        auto &f = audit[i];
        if (f.rules && (f.conflict || f.matched != f.rules || f.value != CrewABI::fields[i].expected))
            ok = false;
    }
#define CREW_ENTRY(...)
#define CREW_SITE(...)
#define CREW_LAYOUT(name, field, expected)                                                                        \
    if (out.layout.field != expected)                                                                             \
        ok = false;
#include "runtime-fields.inc"
#undef CREW_LAYOUT
#undef CREW_ENTRY
#undef CREW_SITE
    return ok && std::ranges::none_of(out.entries, [](auto v) { return !v; }) &&
           std::ranges::all_of(out.sites, [](auto &m) { return m.rva && m.candidates == 1; });
}
} // namespace CrewRuntime
