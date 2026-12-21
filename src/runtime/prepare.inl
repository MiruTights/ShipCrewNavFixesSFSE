// Pure checks and relay preparation run before publishing any changes to game code.
namespace Startup
{
/** @brief Validate required search layouts and enabled width sites.
 * @param cap Width setting. Zero leaves the five width sites untouched.
 */
bool validateRoutes(float cap)
{
    if (!g_base)
        return LoadError::fail("Cannot resolve game base.");
    if (!RequireSite(kSetupSite1) || !RequireSite(kSetupSite2) || !RequireSite(kSegmentSite) ||
        !RequireSite(kGraphSite) || !RequireSite(kSmoothSite) || !RequireSite(kBadNodeWarningSite) ||
        !RequireSite(kRequestFilterSite) || !RequireSite(AL::at<103441, 0x52>, kRequestLayout) ||
        !RequireSite(AL::at<133880, 0xF>, kDetailedPointLayout) ||
        !std::ranges::all_of(kInstallSites, [](auto site) { return RequireSite(site); }))
        return false;
    constexpr std::array calls{
        CallSite{AL::at<134905, 0x57A>, AL::at<134906>}, CallSite{AL::at<134290, 0x173>, AL::at<134291>},
#ifdef CREW_TRACE
        CallSite{AL::at<134309, 0x29>, AL::at<71608>},
#endif
        CallSite{AL::at<134306, 0xC0>, AL::at<134305>},  CallSite{AL::at<134305, 0x78>, AL::at<134271>},
        CallSite{AL::at<133728, 0xFAB>, AL::at<134290>}, CallSite{AL::at<134321, 0x10>, AL::at<134307>},
        CallSite{AL::at<134307, 0x28D>, AL::at<135710>}, CallSite{AL::at<134307, 0x31F>, AL::at<135702>},
        CallSite{AL::at<134307, 0x4CE>, AL::at<135702>}, CallSite{AL::at<134307, 0x5B1>, AL::at<135702>},
        CallSite{AL::at<134307, 0x51F>, AL::at<135701>}, CallSite{AL::at<135702, 0x5AC>, AL::at<135707>},
        CallSite{AL::at<135694, 0x30>, AL::at<135705>}};
    if (!std::ranges::all_of(calls, [](auto site) { return RequireSite(site); }))
        return false;
    const bool forwardChecks =
        RequireSite(AL::at<134307, 0x360>, std::array<std::uint8_t, 5>{0xFF, 0x50, 0x10, 0x84, 0xC0}) &&
        RequireSite(AL::at<134307, 0x4EC>, std::array<std::uint8_t, 5>{0xFF, 0x50, 0x10, 0x84, 0xC0});
    if (!forwardChecks)
        return false;
    if (cap > 0 &&
        !(RequireSite(kSmoothFlaggedCompare, kSmoothFlaggedCompareBytes) &&
          RequireSite(kSmoothFlaggedCompare + kSmoothFlaggedCompareBytes.size(), kSmoothFlaggedContinuation) &&
          RequireSite(kSmoothFallbackSquare, kSmoothFallbackSquareBytes) &&
          RequireSite(kSmoothFallbackSquare + kSmoothFallbackSquareBytes.size(), kSmoothFallbackContinuation) &&
          RequireSite(kSmoothFallbackCompareSite, kSmoothFallbackCompare)))
        return false;
    if (cap > 0 && (!RequireSite(FilterWidth::site, FilterWidth::cmpBytes) ||
                    !RequireSite(FilterWidth::site + FilterWidth::cmpBytes.size(), FilterWidth::nextBytes) ||
                    !RequireSite(kEdgeWidthCompare, kOriginalWidthCompare) ||
                    !RequireSite(kEdgeWidthCompare + kOriginalWidthCompare.size(), kWidthCompareContinuation) ||
                    !RequireSite(kRequestFilterWidthCompare, kOriginalRequestFilterCompare) ||
                    !RequireSite(kRequestFilterWidthCompare + kOriginalRequestFilterCompare.size(),
                                 kRequestFilterContinuation)))
        return false;

    return true;
}

/** @brief Prepare the route hooks as one required group.
 * @param trampoline Staging area for private relays.
 * @param cap Width limit in meters.
 */
bool prepareRoutes(Plan &trampoline, float cap)
{
    g_cornerRadiusAtSource = InstallRadiusSource(trampoline);
    g_alignCornerRadius = g_cornerRadiusAtSource;
    if (!g_alignCornerRadius)
        return false;

    if (cap > 0.0F)
    {
        if (!InstallWidthCap(cap, trampoline, kEdgeWidthCompare, kOriginalWidthCompare, kWidthCompareContinuation,
                             4, kClampStandardWidth))
            return LoadError::fail("Mandatory width clamp could not be prepared: g_edgeWidthCap.");
        g_edgeWidthCap = cap;
        if (!InstallWidthCap(cap, trampoline, kRequestFilterWidthCompare, kOriginalRequestFilterCompare,
                             kRequestFilterContinuation, 5, kClampRequestFilterWidth))
            return LoadError::fail("Mandatory width clamp could not be prepared: g_requestFilterWidthCap.");
        g_requestFilterWidthCap = cap;
        // Both sites square the stock diameter. Mode 2 uses xmm1 like the graph width test.
        if (!InstallWidthCap(cap, trampoline, FilterWidth::site, FilterWidth::cmpBytes, FilterWidth::nextBytes, 4,
                             kClampStandardWidth))
            return LoadError::fail("Request filter width clamp could not be prepared.");
        FilterWidth::cap2 = cap;
        const bool flaggedWidthReady =
            InstallWidthCap(cap, trampoline, kSmoothFlaggedCompare, kSmoothFlaggedCompareBytes,
                            kSmoothFlaggedContinuation, 5, kClampStandardWidth);
        const bool fallbackWidthReady =
            InstallWidthCap(cap, trampoline, kSmoothFallbackSquare, kSmoothFallbackSquareBytes,
                            kSmoothFallbackContinuation, 5, kClampSmoothFallbackWidth);
        if (!flaggedWidthReady || !fallbackWidthReady)
            return LoadError::fail("Smoothing width clamps could not be prepared.");
    }
    trampoline.write_call<5>(g_base + AL::at<134290, 0x173>, HookCornerShapeBuild);
    trampoline.write_call<5>(g_base + AL::at<134306, 0xC0>, HookFilteredTangents);
    trampoline.write_call<5>(g_base + AL::at<134305, 0x78>, HookRawTangents);
    trampoline.write_call<5>(g_base + kBadNodeWarningSite.at, HookBadNodeWarning);
    trampoline.write_call<5>(g_base + kRequestFilterSite.at, HookRequestFilter);
#ifdef CREW_TRACE
    trampoline.write_call<5>(g_base + AL::at<134309, 0x29>, HookSmoothLookup<AL::at<134309, 0x29>>);
#endif
    trampoline.write_call<5>(g_base + AL::at<133728, 0xFAB>, HookSmoothRun);
    trampoline.write_call<5>(g_base + AL::at<134321, 0x10>, HookSmoothForward);
    trampoline.write_call<5>(g_base + AL::at<134307, 0x28D>, HookForwardFive<AL::at<135710>, 1>);
    trampoline.write_call<5>(g_base + AL::at<134307, 0x31F>, HookForwardGeometry);
    trampoline.write_call<5>(g_base + AL::at<134307, 0x4CE>, HookForwardGeometry);
    trampoline.write_call<5>(g_base + AL::at<134307, 0x5B1>, HookForwardGeometry);
    trampoline.write_call<5>(g_base + AL::at<134307, 0x51F>, HookForwardFour);

    g_alignArcClearance = InstallForwardCallback(trampoline, AL::at<134307, 0x360>) &&
                          InstallForwardCallback(trampoline, AL::at<134307, 0x4EC>);
    if (!g_alignArcClearance)
        return LoadError::fail("Arc callbacks could not be prepared.");
    trampoline.write_call<5>(g_base + AL::at<135702, 0x5AC>, HookSegmentVolume);
    trampoline.write_call<5>(g_base + AL::at<135694, 0x30>, HookNavRay);
    g_setup = reinterpret_cast<SetupFn>(g_base + kSetup);
    g_segment = reinterpret_cast<SegmentFn>(g_base + kSegmentSite.original);
    g_graph = reinterpret_cast<GraphFn>(g_base + kGraphSite.original);
    g_smooth = reinterpret_cast<SmoothFn>(g_base + kSmoothSite.original);
    g_install = reinterpret_cast<InstallFn>(g_base + kInstall);
    trampoline.write_call<5>(g_base + kSetupSite1.at, HookSetup);
    trampoline.write_call<5>(g_base + kSetupSite2.at, HookSetup);
    trampoline.write_call<5>(g_base + kSegmentSite.at, HookSegment);
    trampoline.write_call<5>(g_base + kGraphSite.at, HookGraph);
    trampoline.write_call<5>(g_base + kSmoothSite.at, HookSmooth);
    trampoline.write_call<5>(g_base + kInstallSites[0].at, HookInstallAt<AL::at<134896, 0xA7B>>);
    trampoline.write_call<5>(g_base + kInstallSites[1].at, HookInstallAt<AL::at<134905, 0x70A>>);
    trampoline.write_call<5>(g_base + kInstallSites[2].at, HookInstallAt<AL::at<134909, 0x6C>>);

    return true;
}

/** @brief Stage optional movement, height and endpoint groups when their prerequisites match.
 * @param trampoline Staging area and warning collector.
 */
void prepareWander(Plan &trampoline)
{
    constexpr std::array wanderSites{
        CallSite{AL::at<70793, 0x1414>, AL::at<71041>}, CallSite{AL::at<71041, 0x1A3>, AL::at<100930>},
        CallSite{AL::at<71041, 0x1CC>, AL::at<82033>}, CallSite{AL::at<71041, 0x489>, AL::at<100905>},
        CallSite{AL::at<71041, 0x3BD>, AL::at<100905>}};
    const bool wanderReady = std::ranges::all_of(wanderSites, [](auto s) { return Matches(s); });
    if (!wanderReady)
    {
        trampoline.warn("Wander hooks unavailable: native calls changed.");
        ShipWander::Height::meters = 0;
        ShipWander::Height::avoidSlope = false;
        return;
    }
    {
        trampoline.write_call<5>(g_base + AL::at<71041, 0x1A3>, ShipWander::Check);
        trampoline.write_call<5>(g_base + AL::at<71041, 0x1CC>, ShipWander::Lookup);
        trampoline.write_call<5>(g_base + AL::at<71041, 0x489>, ShipWander::Submit<AL::at<71041, 0x489>>);
        trampoline.write_call<5>(g_base + AL::at<71041, 0x3BD>, ShipWander::Submit<AL::at<71041, 0x3BD>>);
        trampoline.write_call<5>(g_base + AL::at<70793, 0x1414>, ShipWander::Process);
    }
    const bool boundaryReady =
        wanderReady && Matches(CallSite{AL::at<70793, 0x1B7>, AL::at<70783>}) &&
        Matches(CallSite{AL::at<70794, 0x130>, AL::at<70783>}) &&
        Matches(AL::at<70783, 0x182>, std::array<std::uint8_t, 8>{0xC5, 0xFA, 0x10, 0x9D, 0xA8, 0, 0, 0}) &&
        Matches(AL::at<70783, 0x190>, std::array<std::uint8_t, 8>{0xC5, 0xF8, 0x2F, 0x8D, 0xAC, 0, 0, 0});
    if (boundaryReady && ShipWander::Height::meters > 0)
    {
        trampoline.write_call<5>(g_base + AL::at<70793, 0x1B7>,
                                 ShipWander::Height::CheckBoundary<AL::at<70793, 0x1B7>>);
        trampoline.write_call<5>(g_base + AL::at<70794, 0x130>,
                                 ShipWander::Height::CheckBoundary<AL::at<70794, 0x130>>);
    }
    else if (!boundaryReady && ShipWander::Height::meters > 0)
    {
        trampoline.warn("Wander height disabled: boundary sites changed.");
        ShipWander::Height::meters = 0;
    }
    const bool gateReady =
        wanderReady && trampoline.free_size() >= 64 &&
        Matches(AL::at<134905, 0xB7>, std::array<std::uint8_t, 5>{0xE9, 0x8F, 0x0C, 0, 0}) &&
        Matches(CallSite{AL::at<134905, 0x99>, AL::at<134903>}) &&
        Matches(CallSite{AL::at<134905, 0xB2>, AL::at<134936>}) &&
        Matches(AL::at<134905, 0x9E>,
                std::array<std::uint8_t, 20>{0x45, 0x33, 0xED, 0x49, 0x8D, 0x75, 0xFF, 0x84, 0xC0, 0x75,
                                             0x13, 0x4D, 0x8B, 0xC6, 0x49, 0x8B, 0xD4, 0x48, 0x8B, 0xCF});
    if (gateReady && ShipWander::Height::avoidSlope)
    {
        trampoline.write_call<5>(g_base + AL::at<134905, 0xB2>, WanderEndpoints::Queue);
        trampoline.write_call<5>(g_base + AL::at<134905, 0x99>, WanderEndpoints::Ready);
    }
    else if (ShipWander::Height::avoidSlope)
    {
        trampoline.warn("Wander slope filter disabled: endpoint sites changed.");
        ShipWander::Height::avoidSlope = false;
    }
}

/** @brief Check the independent retry sites.
 * @param trampoline Staging area and warning collector.
 */
void prepareRetries(Plan &trampoline)
{
    const bool earlyReady =
        (earlyEnabled) && trampoline.free_size() >= 14 && Matches(CallSite{AL::at<70875, 0x6BF>, AL::at<70873>}) &&
        Matches(CallSite{AL::at<70875, 0x1039>, AL::at<100917>}) &&
        Matches(AL::at<70875, 0x6B9>, std::array<std::uint8_t, 6>{0x48, 0x8b, 0xd6, 0x49, 0x8b, 0xce}) &&
        Matches(AL::at<70875, 0x6C4>,
                std::array<std::uint8_t, 11>{0x0f, 0xb6, 0xf8, 0x84, 0xc0, 0x0f, 0x84, 0x84, 0x04, 0x00, 0x00});
    if (earlyReady)
        trampoline.write_call<5>(g_base + AL::at<70875, 0x6BF>, EarlyPlan::SameMovement);
    const bool scratchReady =
        Matches(AL::at<133875>,
                std::array<std::uint8_t, 10>{0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18}) &&
        Matches(AL::at<134127>, std::array<std::uint8_t, 8>{0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48}) &&
        Matches(CallSite{AL::at<134127, 0x392>, AL::at<133727>}) &&
        Matches(CallSite{AL::at<134127, 0x1A8>, AL::at<133727>});

    const bool requested = directEnabled && taskEnabled;
    directEnabled =
        directEnabled && taskEnabled && scratchReady &&
        Matches(AL::at<133728, 0xFE5>, std::array<std::uint8_t, 7>{0x48, 0x8d, 0x05, 0x6c, 0xc6, 0x46, 0x02});
    if (EdgeEligibility::overflow && directEnabled && EdgeEligibility::local)
        EdgeEligibility::expandedHandler = ExpandedSearch::expanded;
    if (requested && !directEnabled)
        trampoline.warn("Direct route retries disabled: scratch layout mismatch.");
    if (earlyEnabled && !earlyReady)
        trampoline.warn("Early route retry disabled: native sites changed.");
    earlyEnabled = earlyEnabled && earlyReady;
}

/** @brief Skip recovery altogether when the user selects native warp behavior.
 * @param trampoline Staging area and warning collector.
 * @param settings Parsed home-ship policy.
 */
void prepareRecovery(Plan &trampoline, const PluginSettings::HookSettings &settings)
{
    if (settings.limit < 0)
        return;
    if (!Warp::install(trampoline, settings.limit))
    {
        trampoline.warn(
            "WarpFailureLimit unavailable: native recovery checks failed. Game defaults remain active.");
        return;
    }
    if (settings.local)
        LocalRecovery::install(trampoline, settings.local, settings.radius);
    if (settings.local && !Rescue::localEnabled)
        trampoline.warn("Local recovery unavailable: destination copy mismatch.");
    // Never grant an additional warp unless the destination hook is available.
    LocalRecovery::Escape::enabled = Rescue::localEnabled && Warp::ready && settings.embedded;
}

#ifdef CREW_DEV
inline bool tapsEarly{}, tapsLate{};
#endif
#if defined(CREW_PROBE) || defined(CREW_TRACE)
/** @brief Stage diagnostics without starting a thread before commit.
 * @param trampoline Staging area for this diagnostic build.
 */
void prepareDiagnostics(Plan &trampoline)
{
#ifdef CREW_PROBE
    // Verify both projections and both traversals before installing any observation site.
    // The targets are 135708 and 135709 on the supported runtime.
    ArcProbe::ready = trampoline.free_size() >= 96 && Matches(CallSite{AL::at<135701, 0x158>, AL::at<135708>}) &&
                      Matches(CallSite{AL::at<135701, 0x1B5>, AL::at<135709>}) &&
                      Matches(CallSite{AL::at<135701, 0x2B8>, AL::at<135708>}) &&
                      Matches(CallSite{AL::at<135701, 0x314>, AL::at<135709>});
    if (ArcProbe::ready)
    {
        trampoline.write_call<5>(g_base + AL::at<135701, 0x158>, ArcProbe::project<1>);
        trampoline.write_call<5>(g_base + AL::at<135701, 0x1B5>, ArcProbe::traverse<2>);
        trampoline.write_call<5>(g_base + AL::at<135701, 0x2B8>, ArcProbe::project<3>);
        trampoline.write_call<5>(g_base + AL::at<135701, 0x314>, ArcProbe::traverse<4>);
    }
    ReleaseProbe::record("ARC_READY sites=%d radii=35,32,30", int(ArcProbe::ready));
#endif
#ifdef CREW_DEV
    if (LocalRecovery::Escape::enabled)
    {
        // Other native destination writers are observed only. Only +F80 may redirect a landing.
        const bool early = LocalRecovery::Escape::attach<0x9BF>(trampoline);
        const bool late = LocalRecovery::Escape::attach<0x1245>(trampoline);
        if (!early || !late)
            trampoline.warn("Dev: optional recovery trace unavailable.");
        tapsEarly = early;
        tapsLate = late;
    }
#endif
}

/** @brief Start optional recording only after every published site was verified.
 * @param ini Settings file beside the loaded plugin.
 * @param cap Active width limit.
 */
void startDiagnostics(const std::filesystem::path &ini, float cap)
{
#ifdef CREW_PROBE
    ReleaseProbe::record("SEARCH_READY graph=%.3f filter=%.3f mode2=%.3f flagged=%d fallback=%d "
                         "direct=%d arc=%d task=%d partial=%d",
                         g_edgeWidthCap, g_requestFilterWidthCap, FilterWidth::cap2, int(cap > 0), int(cap > 0),
                         int(directEnabled), int(g_alignArcClearance), int(taskEnabled), int(partialEnabled));
    ReleaseProbe::flush();
#endif
#ifdef CREW_TRACE
    Flight::start(ini);
    Flight::log(0, 0, "EMBED_TAPS", "early=%d late=%d", int(tapsEarly), int(tapsLate));
    Flight::log(
        0, 0, "FLAGS",
        "independent=%d preserve=%d graph=%.3f filter=%.3f mode2=%.3f flagged=%d fallback=%d direct=%d arc=%d",
        int(RetryPolicy::independent), int(RetryPolicy::preserve), g_edgeWidthCap, g_requestFilterWidthCap,
        FilterWidth::cap2, int(cap > 0), int(cap > 0), int(directEnabled), int(g_alignArcClearance));
    Flight::log(0, 0, "V79", "base=0.5.3 warpHook=%d limit=%d localHook=%d radius=%.2f width=%.3f",
                int(Warp::ready), Warp::limit, int(Rescue::localEnabled), Rescue::radiusMeters, cap);
#ifdef CREW_DEV

    Flight::log(0, 0, "EMBED_START", "enabled=%d limit=%d radius=%.2f", int(LocalRecovery::Escape::enabled),
                Warp::limit, Rescue::radiusMeters);
#endif
    StuckTrace::start(ini);
#endif
}
#endif
} // namespace Startup
