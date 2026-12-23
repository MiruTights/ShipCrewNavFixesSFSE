#include "config/features.h"
// SFSE entry point. Keep the hook definitions in dependency order within this translation unit.
#include "search/approach.h"
#include "config/navigation-scope.h"
#include "runtime/addresses.h"
#include "search/retry-history.h"
#include "runtime/filter-width.h"
#include "physics/floor-overlap.h"
#include "physics/havok-transform.h"
#include "physics/physical-support.h"
#include "physics/shape-geometry.h"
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
#include "runtime/installation.h"
#include "runtime/load-error.h"
#include "runtime/compatibility-report.h"
#include "runtime/native-adapter.h"
/** @brief Resolve the player reference used for physics queries. */
uintptr_t PhysicalSupport::player() noexcept
{
    return reinterpret_cast<uintptr_t>(RE::PlayerCharacter::GetSingleton());
}
namespace ShipMesh
{
/**
 * @brief Prepare the required mesh assembly entry points and compatible optional groups.
 *
 * @par Parameters in declaration order
 * 1. Loaded game image base.
 * 2. SFSE trampoline used to allocate the patch.
 * 3. Maximum covered seam overlap in meters.
 */
bool Prepare(std::uintptr_t, Startup::Plan &, double);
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
#include "requests/travel-policy.h"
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
} // namespace WanderEndpoints

#ifdef CREW_PROBE
#include <diagnostics/outpost-scope.inl>
#endif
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
} // namespace LocalRecovery
#include "recovery/embedded-policy.h"
namespace LocalRecovery::Escape
{
extern bool enabled;
/** @brief Validate repeated failures before granting a local-only warp. */
bool prepare(const Pending &, uintptr_t, uintptr_t, const std::array<float, 3> &, unsigned) noexcept;
} // namespace LocalRecovery::Escape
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
#include "routes/controller-snapshot.inl"
#ifdef CREW_PROBE
// Existing ownership check used by the read-only travel observer.
bool BoundActor(const Pending &, std::uintptr_t, const FollowerBinding &);
#include <diagnostics/route-lifecycle.inl>
#endif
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
#include "smoothing/smooth-route.inl"

// Controller installation and route protection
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
#include "runtime/prepare.inl"

/** @brief Initialize navigation only after verifying the runtime and database.
 * @param sfse Services supplied by the script extender.
 * @return True after committing the complete set of compatible hooks.
 */
SFSE_PLUGIN_LOAD(const SFSE::LoadInterface *sfse)
{
    Startup::Plan plan{REL::GetTrampoline()};
    try
    {
        if (!sfse)
            return LoadError::fail("Missing SFSE interface.");
        const auto runtime = sfse->RuntimeVersion();
        const CrewVersion::Version game{runtime[0], runtime[1], runtime[2], runtime[3]};
        const auto ini = PluginSettings::PluginIni();
        if (ini.empty())
            return LoadError::fail("Cannot resolve the plugin directory.");
        const auto mode = CrewRuntime::ReadMode(ini);
        if (!mode)
            return LoadError::fail("Invalid CrossVersionMode. Expected 0 or 1.");
        CrewRuntime::CompatibilityReport report{*mode == CrewRuntime::Mode::Dynamic,
                                                false,
                                                false,
                                                game,
                                                sfse->SFSEVersion(),
                                                "runtime preflight",
                                                plan.warnings};
        if (!CrewRuntime::Initialize(*mode, game, ini, report.stage))
            return false;
        report.resolved = true;
        report.stage = "SFSE trampoline";
        const auto settings = PluginSettings::load(ini);
        const auto bytes =
            Startup::budget(settings.width > 0, ShipWander::Height::meters > 0, ShipWander::Height::avoidSlope,
                            settings.limit >= 0, settings.local, settings.embedded);
        SFSE::Init(sfse, {.log = false, .trampoline = true, .trampolineSize = bytes, .hook = false});
        if (!SFSE::GetTrampolineInterface() || plan.free_size() < bytes)
            return LoadError::fail("SFSE branch pool unavailable (%zu of %zu bytes).", plan.free_size(), bytes);
        report.stage = "hook preparation";
        g_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        if (!Startup::validateRoutes(settings.width) || !ShipMesh::Prepare(g_base, plan, settings.seamOverlap) ||
            !Startup::prepareRoutes(plan, settings.width))
            return false;
        Startup::prepareWander(plan);
        Startup::prepareRetries(plan);
        Startup::prepareRecovery(plan, settings);
#if defined(CREW_PROBE) || defined(CREW_TRACE)
        Startup::prepareDiagnostics(plan);
#endif
        report.stage = "hook publication";
        if (!plan.commit(g_base))
            return false;
        report.stage = "complete";
        report.success = true;
#if defined(CREW_PROBE) || defined(CREW_TRACE)
        try
        {
            Startup::startDiagnostics(ini, settings.width);
        }
        catch (...)
        {
            LoadError::warning("Diagnostic writer unavailable.", false);
        }
#endif
        return true;
    }
    catch (const std::exception &e)
    {
        return LoadError::fail("Startup preparation: %s", e.what());
    }
    catch (...)
    {
        return LoadError::fail("Unexpected initialization failure.");
    }
}
