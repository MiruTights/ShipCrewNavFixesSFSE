#define CREW_DEV
#include "config/features.h"
#include <string_view>

using namespace CrewConfig;
constexpr auto all = [](const wchar_t *) { return true; };
constexpr auto none = [](const wchar_t *) { return false; };
constexpr auto release = expand(true, true);
constexpr auto dev = overrides(release, all);
static_assert(dev.repair && dev.beforeComponents);
static_assert(dev.protect && dev.partial && dev.renew && dev.rejoin && dev.revalidate);
static_assert(dev.extendWander && dev.avoidSlope && dev.progressive && dev.sequential);
constexpr auto disabled = overrides(expand(false, false), all);
static_assert(!disabled.repair && !disabled.beforeComponents);
static_assert(!disabled.partial && !disabled.renew && !disabled.rejoin && !disabled.revalidate);
constexpr auto minimal = overrides(release, none);
static_assert(minimal.protect && minimal.repair && !minimal.partial && !minimal.beforeComponents);
static_assert(!minimal.progressive && !minimal.sequential && !minimal.extendWander && !minimal.avoidSlope);
constexpr auto earlyOff = overrides(release, [](std::wstring_view key) { return key != L"RepairBeforeComponents"; });
static_assert(earlyOff.repair && !earlyOff.beforeComponents && earlyOff.renew);

/** @brief Compile the profile mapping assertions for parent switches and Dev overrides. */
int main() {}

