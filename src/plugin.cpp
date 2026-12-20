#include "config/features.h"
// SFSE entry point. Keep the hook definitions in dependency order within this translation unit.
#include "search/approach.h"
#include "runtime/addresses.h"
#include "search/retry-history.h"
#include "runtime/filter-width.h"
#include "physics/floor-overlap.h"
#include "physics/havok-transform.h"
#include "physics/physical-support.h"
#include "physics/shape-geometry.h"
#include "smoothing/surface-goal.h"
#include "mesh/floor-openings.h"
#include "smoothing/start-distance.h"
#include "routes/route-options.h"
#include "sandbox/wander-center.h"
#include "recovery/rescue-physics.h"
#include "recovery/warp-policy.h"
#include "physics/obstacle-adapter.h"
#include "requests/actor-history.h"
#include "SFSE/SFSE.h"
#include "RE/Starfield.h"
#include "runtime/native-adapter.h"
/** @brief Resolve the player reference used for physics queries. */
uintptr_t PhysicalSupport::player() noexcept
{
    return reinterpret_cast<uintptr_t>(RE::PlayerCharacter::GetSingleton());
}
namespace ShipMesh
{
/**
 * @brief Register mesh assembly hooks with the SFSE trampoline.
 *
 * @par Parameters in declaration order
 * 1. Loaded game image base.
 * 2. SFSE trampoline used to allocate the patch.
 * 3. Maximum covered seam overlap in meters.
 */
void Install(std::uintptr_t, REL::Trampoline &, double);

/**
 * @brief Check a proposed surface against retained physical support.
 *
 * @par Parameters in declaration order
 * 1. Actor reference address.
 * 2. Expected interior cell identifier.
 * 3. Requested position on the repaired floor.
 * 4. [out] Physical evidence for the selected surface.
 */
bool HasSurfaceSupport(uintptr_t, unsigned, Geometry::P, Geometry::SurfaceProof &) noexcept;
} // namespace ShipMesh
#include "smoothing/smoothing-graph.h"

#include "runtime/radius-source-stub.h"
#include "smoothing/arc-clearance.h"
#include "search/ship-corridor.h"

#include "routes/route-guard.h"
#include "routes/task-route.h"
#include "routes/partial-progress.h"
#include "routes/replan-distance.h"
#include "RE/C/CollisionLayers.h"
#include <deque>
#include "routes/route-area.h"

#include "requests/request-identity.h"
#include "smoothing/corridor-memory.h"
#include <Windows.h>
#ifdef CREW_PROBE
#include <diagnostics/release-probe.h>
#endif
#ifdef CREW_TRACE
#include <ShlObj.h>
#include <diagnostics/mesh-trace.h>
#include <diagnostics/width-preview.h>
#include <cstdio>
#pragma comment(lib, "Shell32.lib")
#endif
#undef ERROR
#include <array>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <cstring>
#include <filesystem>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <unordered_set>
#include <vector>
namespace
{

// Runtime signatures and per-request state
#include "runtime/navigation-sites.inl"
#include "requests/navigation-state.inl"
#include "runtime/navigation-access.inl"
namespace WanderEndpoints
{
/**
 * @brief Process queued Wander endpoint work during idle time.
 *
 * @par Parameters in declaration order
 * 1. Actor reference address.
 * 2. Native idle procedure state.
 * 3. Native movement request address.
 * 4. Native idle timer value.
 */
void OnIdle(Autonomy::Addr, Autonomy::Addr, Autonomy::Addr, float) noexcept;
}

// Autonomous movement and recovery
#include "sandbox/ship-wander.inl"
#include "sandbox/furniture.inl"
#ifdef CREW_TRACE
#include <diagnostics/recorder.inl>
#endif
#include "recovery/ship-floor.inl"
#include "recovery/rescue-world.inl"
/**
 * @brief Verify a call site before installing a hook.
 *
 * @par Parameters in declaration order
 * 1. Instruction offset from the game image base.
 * 2. Expected instruction bytes.
 */
template <std::size_t N> bool Matches(std::uintptr_t, const std::array<std::uint8_t, N> &) noexcept;
namespace LocalRecovery
{
/**
 * @brief Prepare nearby recovery candidates for an off-mesh actor.
 *
 * @par Parameters in declaration order
 * 1. Captured request and actor context.
 * 2. Movement controller associated with the actor.
 * 3. Address of the current interior cell.
 * 4. Actor position at the failure decision.
 */
void prepare(const Pending &, uintptr_t, uintptr_t, const std::array<float, 3> &) noexcept;
}
#include "recovery/embedded-policy.h"
namespace LocalRecovery::Escape
{
extern bool enabled;
/** @brief Validate repeated failures before granting a local-only warp. */
bool prepare(const Pending &, uintptr_t, uintptr_t, const std::array<float, 3> &, unsigned) noexcept;
}
#include "recovery/warp-decision.inl"
#include "recovery/local-recovery.inl"
namespace WanderEndpoints
{
/**
 * @brief Register a Wander request for endpoint validation.
 *
 * @par Parameters in declaration order
 * 1. Captured request and actor context.
 */
void Register(const Pending &) noexcept;

/**
 * @brief Check the slope at a proposed Wander destination.
 *
 * @par Parameters in declaration order
 * 1. Native navigation search context.
 * 2. Proposed Wander destination.
 * 3. Native corridor containing the destination.
 */
void Slope(void *, const void *, const void *) noexcept;
} // namespace WanderEndpoints

// Request registration and cached routes
#include "requests/request-binding.inl"
#include "routes/route-cache.inl"
#include "routes/progress-mesh.inl"
#ifdef CREW_PROBE
#include <diagnostics/route-search.inl>
#endif
#include "search/segment.inl"

// Triangle search and smoothing
#include "search/corridor-proof.inl"
#include "search/edge-eligibility.inl"
#include "smoothing/native-sections.inl"
#include "search/expanded-search.inl"
#include "search/graph.inl"
#include "smoothing/rejected-edges.inl"
#ifdef CREW_PROBE
#include <diagnostics/arc-probe.inl>
#endif
#include "smoothing/clearance.inl"
#include "smoothing/direct-route.h"
#include "smoothing/reachability.inl"
#include "smoothing/projected-goal.h"
#include "smoothing/corridor-walk.h"
#include "smoothing/frontier-bridge.h"
#include "smoothing/branch-progress.h"

#include "search/portal-selection.h"
#include "smoothing/progressive-smoothing.inl"
#include "smoothing/detour-trials.inl"
#include "smoothing/surface-retarget.inl"
#include "smoothing/smooth-route.inl"

// Controller installation and route protection
#include "routes/controller-snapshot.inl"
#ifdef CREW_PROBE
#include <diagnostics/installed-route.inl>
#endif
// Input is the final point after native Wander shortening, in ship space.
#include "sandbox/wander-endpoints.inl"
#include "routes/task-guard.inl"
#include "routes/progress-install.inl"
#include "routes/early-retry.h"
#include "routes/early-plan.inl"
#include "routes/install-route.inl"

// Hook installation
#include "runtime/install-patches.inl"
#include "config/settings.inl"
#ifdef CREW_TRACE
#include <diagnostics/stuck-actors.inl>
#endif
} // namespace
#ifdef CREW_TRACE
#include <diagnostics/mesh-trace.inl>
#endif
/**
 * @brief Validate the runtime, load settings and install compatible navigation hooks.
 *
 * @param sfse Runtime services supplied by the script extender.
 *
 * @return False if the runtime or required hook sites fail validation.
 */
SFSE_PLUGIN_LOAD(const SFSE::LoadInterface *sfse)
{
    if (sfse->RuntimeVersion() != SFSE::RUNTIME_SF_1_16_244)
    {
        return false;
    }
    SFSE::Init(sfse, {.log = false, .trampoline = true, .trampolineSize = 4096, .hook = false});
    if (!AL::initialize())
        return false;
    g_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_base || !Matches(kSetupSite1) || !Matches(kSetupSite2) || !Matches(kSegmentSite) ||
        !Matches(kGraphSite) || !Matches(kSmoothSite) || !Matches(kBadNodeWarningSite) ||
        !Matches(kRequestFilterSite) || !Matches(AL::at<103441, 0x52>, kRequestLayout) ||
        !Matches(AL::at<133880, 0xF>, kDetailedPointLayout) ||
        !std::ranges::all_of(kInstallSites, [](auto site) { return Matches(site); }))
        return false;
    constexpr std::array calls{
        CallSite{AL::at<134905, 0x57A>, AL::at<134906>}, CallSite{AL::at<134290, 0x173>, AL::at<134291>},
#ifdef CREW_TRACE
        CallSite{AL::at<134309, 0x29>, AL::at<71608>},
#endif
        CallSite{AL::at<134306, 0xC0>, AL::at<134305>},
        CallSite{AL::at<134305, 0x78>, AL::at<134271>},  CallSite{AL::at<133728, 0xFAB>, AL::at<134290>},
        CallSite{AL::at<134321, 0x10>, AL::at<134307>},  CallSite{AL::at<134307, 0x28D>, AL::at<135710>},
        CallSite{AL::at<134307, 0x31F>, AL::at<135702>}, CallSite{AL::at<134307, 0x4CE>, AL::at<135702>},
        CallSite{AL::at<134307, 0x5B1>, AL::at<135702>}, CallSite{AL::at<134307, 0x51F>, AL::at<135701>},
        CallSite{AL::at<135702, 0x5AC>, AL::at<135707>}, CallSite{AL::at<135694, 0x30>, AL::at<135705>}};
    if (!std::ranges::all_of(calls, [](auto site) { return Matches(site); }))
        return false;
    const bool forwardChecks =
        Matches(AL::at<134307, 0x360>, std::array<std::uint8_t, 5>{0xFF, 0x50, 0x10, 0x84, 0xC0}) &&
        Matches(AL::at<134307, 0x4EC>, std::array<std::uint8_t, 5>{0xFF, 0x50, 0x10, 0x84, 0xC0});
    auto &trampoline = REL::GetTrampoline();
    const bool smoothingSites =
        Matches(kSmoothFlaggedCompare, kSmoothFlaggedCompareBytes) &&
        Matches(kSmoothFlaggedCompare + kSmoothFlaggedCompareBytes.size(), kSmoothFlaggedContinuation) &&
        Matches(kSmoothFallbackSquare, kSmoothFallbackSquareBytes) &&
        Matches(kSmoothFallbackSquare + kSmoothFallbackSquareBytes.size(), kSmoothFallbackContinuation) &&
        Matches(kSmoothFallbackCompareSite, kSmoothFallbackCompare);

    const auto ini = PluginSettings::PluginIni();
    const auto settings = PluginSettings::load(ini);
    const auto cap = settings.width;
    if (!forwardChecks || trampoline.free_size() < 3500 ||
        (cap > 0 && (!smoothingSites || !Matches(FilterWidth::site, FilterWidth::cmpBytes) ||
                     !Matches(FilterWidth::site + FilterWidth::cmpBytes.size(), FilterWidth::nextBytes) ||
                     !Matches(kEdgeWidthCompare, kOriginalWidthCompare) ||
                     !Matches(kEdgeWidthCompare + kOriginalWidthCompare.size(), kWidthCompareContinuation) ||
                     !Matches(kRequestFilterWidthCompare, kOriginalRequestFilterCompare) ||
                     !Matches(kRequestFilterWidthCompare + kOriginalRequestFilterCompare.size(),
                              kRequestFilterContinuation))))
        return false;

    g_cornerRadiusAtSource = InstallRadiusSource(trampoline);
    g_alignCornerRadius = g_cornerRadiusAtSource;
    // No caller hook is installed if the stubs could not be initialized.
    // Already written inactive stubs live in the SFSE trampoline.
    if (!g_alignCornerRadius)
        return false;
    bool flaggedWidthReady = false, fallbackWidthReady = false;
    if (cap > 0.0F)
    {
        if (InstallWidthCap(cap, trampoline, kEdgeWidthCompare, kOriginalWidthCompare, kWidthCompareContinuation,
                            4, kClampStandardWidth))
        {
            g_edgeWidthCap = cap;
        }
        if (InstallWidthCap(cap, trampoline, kRequestFilterWidthCompare, kOriginalRequestFilterCompare,
                            kRequestFilterContinuation, 5, kClampRequestFilterWidth))
        {
            g_requestFilterWidthCap = cap;
        }
        // Both sites square the stock diameter. Mode 2 uses xmm1 like the graph width test.
        if (InstallWidthCap(cap, trampoline, FilterWidth::site, FilterWidth::cmpBytes, FilterWidth::nextBytes, 4,
                            kClampStandardWidth))
            FilterWidth::cap2 = cap;
        flaggedWidthReady = InstallWidthCap(cap, trampoline, kSmoothFlaggedCompare, kSmoothFlaggedCompareBytes,
                                            kSmoothFlaggedContinuation, 5, kClampStandardWidth);
        fallbackWidthReady = InstallWidthCap(cap, trampoline, kSmoothFallbackSquare, kSmoothFallbackSquareBytes,
                                             kSmoothFallbackContinuation, 5, kClampSmoothFallbackWidth);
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

#ifdef CREW_TRACE
    Flight::start(ini);
#endif
    ShipMesh::Install(g_base, trampoline, settings.seamOverlap);
    constexpr std::array wanderSites{
        CallSite{AL::at<70793, 0x1414>, AL::at<71041>},
        CallSite{AL::at<71041, 0x1A3>, AL::at<100930>}, CallSite{AL::at<71041, 0x1CC>, AL::at<82033>},
        CallSite{AL::at<71041, 0x489>, AL::at<100905>}, CallSite{AL::at<71041, 0x3BD>, AL::at<100905>}};
    const bool wanderReady = std::ranges::all_of(wanderSites, [](auto s) { return Matches(s); });
    if (wanderReady)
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
    else if (!boundaryReady)
        ShipWander::Height::meters = 0;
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
    else
        ShipWander::Height::avoidSlope = false;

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

    directEnabled =
        directEnabled && taskEnabled && scratchReady &&
        Matches(AL::at<133728, 0xFE5>, std::array<std::uint8_t, 7>{0x48, 0x8d, 0x05, 0x6c, 0xc6, 0x46, 0x02});
    if (EdgeEligibility::overflow && directEnabled && EdgeEligibility::local)
        EdgeEligibility::expandedHandler = ExpandedSearch::expanded;
    earlyEnabled = earlyEnabled && earlyReady;
    if (Warp::install(trampoline, settings.limit))
        LocalRecovery::install(trampoline, settings.local, settings.radius);
    // Never grant an additional warp unless the destination hook is available.
    LocalRecovery::Escape::enabled = Rescue::localEnabled && Warp::ready && settings.embedded;
#ifdef CREW_PROBE
    // Verify both projections and both traversals before installing any observation site.
    // The targets are 135708 and 135709 on the supported runtime.
    ArcProbe::ready = trampoline.free_size() >= 96 &&
        Matches(CallSite{AL::at<135701, 0x158>, AL::at<135708>}) &&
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
#ifdef CREW_PROBE
    ReleaseProbe::record("SEARCH_READY graph=%.3f filter=%.3f mode2=%.3f flagged=%d fallback=%d "
                         "direct=%d arc=%d task=%d partial=%d", g_edgeWidthCap, g_requestFilterWidthCap,
                         FilterWidth::cap2, int(flaggedWidthReady), int(fallbackWidthReady),
                         int(directEnabled), int(g_alignArcClearance), int(taskEnabled), int(partialEnabled));
    ReleaseProbe::flush();
#endif
#ifdef CREW_TRACE
    Flight::log(
        0, 0, "FLAGS",
        "independent=%d preserve=%d graph=%.3f filter=%.3f mode2=%.3f flagged=%d fallback=%d direct=%d arc=%d",
        int(RetryPolicy::independent), int(RetryPolicy::preserve), g_edgeWidthCap, g_requestFilterWidthCap,
        FilterWidth::cap2, int(flaggedWidthReady), int(fallbackWidthReady), int(directEnabled),
        int(g_alignArcClearance));
    Flight::log(0, 0, "V79", "base=0.5.1 warpHook=%d limit=%d localHook=%d radius=%.2f width=%.3f",
                int(Warp::ready), Warp::limit, int(Rescue::localEnabled), Rescue::radiusMeters, cap);
#ifdef CREW_DEV

    if (LocalRecovery::Escape::enabled)
    {
        // Other native destination writers are observed only. Only +F80 may redirect a landing.
        const bool early = LocalRecovery::Escape::attach<0x9BF>(trampoline);
        const bool late = LocalRecovery::Escape::attach<0x1245>(trampoline);
        Flight::log(0, 0, "EMBED_TAPS", "early=%d late=%d", int(early), int(late));
    }
    Flight::log(0, 0, "EMBED_START", "enabled=%d limit=%d radius=%.2f", int(LocalRecovery::Escape::enabled),
                Warp::limit, Rescue::radiusMeters);
#endif
    StuckTrace::start(ini);
#endif

    return true;
}
