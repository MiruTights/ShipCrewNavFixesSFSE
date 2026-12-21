#pragma once

namespace CrewConfig
{
// Both builds expand the same public switches. Only Dev can narrow the result.
// The release translation unit never needs an override reader or its key strings.
/** @brief Effective switches shared by hook installation and navigation. */
struct Features
{
    bool repair, correctGoal, correctFull, beforeComponents;
    bool protect, partial, renew, rejoin, revalidate;
    bool extendWander, avoidSlope, progressive, sequential;
};

/**
 * @brief Expand the public surface and route switches into their dependent features.
 *
 * @param repair Enable floor repairs.
 * @param retryGoal Allow retries for displaced destinations only when repair is active.
 * @param protect Enable task protection and dependent progress checks.
 */
constexpr Features expand(bool repair, bool protect, bool retryGoal = true)
{
    return {.repair = repair,
            .correctGoal = repair && retryGoal,
            .correctFull = repair && retryGoal,
            .beforeComponents = repair,
            .protect = protect,
            .partial = protect,
            .renew = protect,
            .rejoin = protect,
            .revalidate = protect,
            .extendWander = true,
            .avoidSlope = true,
            .progressive = true,
            .sequential = true};
}

#ifdef CREW_DEV
/**
 * @brief Apply Dev overrides without enabling a feature whose parent is disabled.
 *
 * @param f Feature defaults expanded from the public settings.
 * @param on Predicate that reads a named Dev switch.
 *
 * @note An override may disable goal correction while leaving mesh repair enabled. It cannot re-enable
 *     correction when the parent repair is off.
 */
template <class Read> constexpr Features overrides(Features f, Read on)
{
    f.beforeComponents &= on(L"RepairBeforeComponents");
    // Honor legacy Dev profiles that disabled this option under [Features].
    f.correctGoal &= on(L"CorrectSurfaceGoal");
    f.correctFull = f.correctGoal && on(L"CorrectDisplacedFullGoal");
    f.partial &= on(L"PartialProgress");
    f.renew &= on(L"RenewProtection");
    f.rejoin &= on(L"RejoinRoute");
    f.revalidate &= on(L"RevalidateMesh");
    f.extendWander &= on(L"ExtendWanderProgress");
    f.avoidSlope &= on(L"AvoidSlopeEndpoints");
    f.progressive &= on(L"ProgressiveSmoothing");
    f.sequential &= on(L"SequentialPortalRetry");
    return f;
}
#endif
} // namespace CrewConfig
