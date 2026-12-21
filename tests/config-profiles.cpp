#define CREW_DEV
#include "config/features.h"
#include <string_view>

using namespace CrewConfig;
constexpr auto all = [](const wchar_t *) { return true; };
constexpr auto none = [](const wchar_t *) { return false; };
constexpr auto release = expand(true, true);
constexpr auto dev = overrides(release, all);
static_assert(dev.repair && dev.correctGoal && dev.correctFull && dev.beforeComponents);
static_assert(dev.protect && dev.partial && dev.renew && dev.rejoin && dev.revalidate);
static_assert(dev.extendWander && dev.avoidSlope && dev.progressive && dev.sequential);
constexpr auto nativeGoals = overrides(expand(true, true, false), all);
static_assert(nativeGoals.repair && nativeGoals.beforeComponents && nativeGoals.protect);
static_assert(!nativeGoals.correctGoal && !nativeGoals.correctFull);
constexpr auto disabled = overrides(expand(false, false), all);
static_assert(!disabled.correctGoal && !disabled.correctFull && !disabled.beforeComponents);
static_assert(!disabled.partial && !disabled.renew && !disabled.rejoin && !disabled.revalidate);
constexpr auto minimal = overrides(release, none);
static_assert(minimal.protect && minimal.repair && !minimal.partial && !minimal.correctGoal);
static_assert(!minimal.progressive && !minimal.sequential && !minimal.extendWander && !minimal.avoidSlope);
constexpr auto goalOff = overrides(release, [](std::wstring_view key) { return key != L"CorrectSurfaceGoal"; });
static_assert(!goalOff.correctFull && goalOff.beforeComponents && goalOff.renew);

/** @brief Compile the profile mapping assertions for parent switches and Dev overrides. */
int main() {}

