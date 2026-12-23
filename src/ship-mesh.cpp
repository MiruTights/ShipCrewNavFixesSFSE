// Assembly hooks run before NPC route requests. Never retain a writable mesh array across a native rebuild.
#ifdef CREW_TRACE
#include <diagnostics/mesh-trace.h>
#endif
#include "runtime/addresses.h"
#include "mesh/mesh-fingerprint.h"
#include "physics/floor-overlap.h"
#include "physics/havok-transform.h"
#include "physics/physical-support.h"
#include "physics/shape-geometry.h"
#include "mesh/floor-openings.h"
#include "routes/route-options.h"
#include "mesh/seam-weld.h"
#include "physics/obstacle-adapter.h"
#include "physics/static-panel.h"
#include "physics/dynamic-panel.h"
#include "physics/pack-geometry.h"
#include <mutex>
#include "SFSE/SFSE.h"
#include "runtime/installation.h"
#include "runtime/native-adapter.h"
#include <Windows.h>
#ifdef CREW_PROBE
#include <diagnostics/release-probe.h>
#endif
#undef ERROR
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace
{

// Build context and component discovery
#include "mesh/assembly-state.inl"
#include "mesh/mesh-access.inl"
#include "mesh/build-components.inl"

// Obstacle filtering and panel geometry
#include "physics/cut-footprint.inl"
#if defined(CREW_PROBE) || defined(CREW_TRACE)
#include <diagnostics/weld-report.inl>
#endif
#include "mesh/weld-pass.inl"
#include "mesh/surface-index.inl"
#include "physics/filter-cuts.inl"
#include "physics/panel-registry.inl"
#include "physics/collect-obstacles.inl"
#include "physics/panel-boxes.inl"

// Finalization and neighbor repair
#include "mesh/reciprocal-links.inl"
#include "physics/panel-batch.inl"
#include "mesh/finalize.inl"
#include "mesh/track-neighbors.inl"
#include "runtime/neighbor-hook.inl"

} // namespace
namespace ShipMesh
{
/**
 * @brief Stage mesh callbacks and flag unavailable optional systems before publication.
 *
 * @param image Loaded game image base.
 * @param trampoline SFSE trampoline used to allocate the patch.
 * @param seamOverlap Maximum covered seam overlap in meters.
 */
bool Prepare(std::uintptr_t image, Startup::Plan &trampoline, double seamOverlap)
{
    g_maxSeamOverlapMeters = seamOverlap;
    g_image = image;
    if (trampoline.free_size() < 512 || !Matches(kComponents) || !Matches(kFinalize))
    {
        return LoadError::fail("Mesh assembly: component or finalization site unavailable.");
    }
#ifdef CREW_PROBE
    // Outpost control pass. Only observe component output and the finalized arrays.
    // Do not stage neighbor, cut, collector or panel hooks, even with an old INI.
    trampoline.write_call<5>(g_image + kComponents.call, HookComponents);
    trampoline.write_call<5>(g_image + kFinalize.call, HookFinalize);
    ReleaseProbe::record("PROBE_READY weld=0 links=0 height=0 panels=0 packs=0 yaw=0 builder=native");
    ReleaseProbe::flush();
    return true;
#else
    std::uintptr_t growAdapter = 0;
    // Resolver validates the allocator LEA and the adapter tail jump by target ID.
    // Keep the independent live vtable check before allowing seam writes.
    g_weldSeamEdges = Matches(kNativeTriangleAppend) && AL::Sites::TriangleAllocator != 0 &&
                      AL::Sites::AllocatorJump != 0 && Matches(AL::Sites::GrowLayout, kTriangleArrayGrowLayout) &&
                      Read(g_image + kTriangleArrayAllocator + sizeof(std::uintptr_t), growAdapter) &&
                      growAdapter == g_image + AL::at<36017>;
    if (!g_weldSeamEdges)
        return LoadError::fail("Mesh assembly: seam welding checks failed (triangle append or allocator).");
    trampoline.write_call<5>(g_image + kComponents.call, HookComponents);
    trampoline.write_call<5>(g_image + kFinalize.call, HookFinalize);
    g_enableNeighborWrites = InstallNeighborWriteHook(trampoline);
    if (!g_enableNeighborWrites)
        return LoadError::fail("Mesh assembly: neighbor interception could not be prepared.");
    float planeTolerance{};
    g_enableCoveredContext =
        g_enableNeighborWrites && Matches(kClearCoveredNeighbor) && AL::Sites::PlaneTolerance != 0 &&
        Read(g_image + AL::at<500978>, planeTolerance) && std::abs(planeTolerance + 0.107F) < 1e-6F &&
        Matches(AL::Sites::PlaneFrame, kPlaneFrameLoad) && Matches(AL::Sites::SourceSide, kSourceSideSave);
    g_enableObstacleSource =
        g_enableNeighborWrites && trampoline.free_size() >= 2 * 14 && Matches(kObstacleSource);
    if (g_enableObstacleSource)
    {
        trampoline.write_call<5>(g_image + kObstacleSource.call, HookObstacleSource);
    }
    g_enableObstacleBuilder =
        g_enableObstacleSource && trampoline.free_size() >= 8 * 14 &&
        std::ranges::all_of(kObstacleRequests, [](const auto &site) { return Matches(site); }) &&
        Matches(kObstacleEligibility) && Matches(kObstacleCellGate) && Matches(kObstacleObjectGate);
    if (g_enableObstacleBuilder)
    {
        trampoline.write_call<5>(g_image + AL::Sites::RequestPrimary, HookObstacleRequest);
        trampoline.write_call<5>(g_image + AL::Sites::RequestSecondary, HookObstacleRequest);
        trampoline.write_call<5>(g_image + AL::Sites::RequestRefresh, HookObstacleRequest);
        trampoline.write_call<5>(g_image + AL::Sites::RequestUpdate, HookObstacleRequest);
        trampoline.write_call<5>(g_image + AL::Sites::RequestCreate, HookObstacleRequest);
        trampoline.write_call<5>(g_image + kObstacleEligibility.call, HookObstacleEligibility);
        trampoline.write_call<5>(g_image + kObstacleCellGate.call, HookObstacleCellGate);
        trampoline.write_call<5>(g_image + kObstacleObjectGate.call, HookObstacleObjectGate);
    }
    const bool collectorReady =
        g_enableObstacleBuilder && trampoline.free_size() >= 2 * 14 && Matches(kCollisionCollector) &&
        Matches(kCollisionCollectorChild) &&
        Matches(kCollisionPredicate, std::array<std::uint8_t, 14>{0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0x54, 0x24,
                                                                  0x38, 0xE8, 0x42, 0xDE, 0x50, 0x01});

    g_includeStaticPanels = collectorReady && Matches(kPanelBoxMaker);
    g_panelBoxes = g_finalizePanels = g_splitPanels = g_packGeometry = g_packYaw = g_includeStaticPanels;
    if (collectorReady)
    {
        trampoline.write_call<5>(g_image + kCollisionCollector.call, HookCollisionCollection);
        trampoline.write_call<5>(g_image + kCollisionCollectorChild.call, HookCollisionCollection);
    }
    g_repairReciprocalLinks = g_enableCoveredContext && Matches(kTransferNeighbor1) && Matches(kTransferNeighbor2);
    if (!g_repairReciprocalLinks)
        trampoline.warn("Reciprocal link repair unavailable: neighbor transfer mismatch.");
    if (!g_includeStaticPanels)
        trampoline.warn("Static panel and PackIn processing unavailable: obstacle or collector mismatch.");
    float upperAllowance = 0;
    const bool verifiedCandidates =
        trampoline.free_size() >= 14 && Matches(kCutCandidates) &&
        Matches(kCutCandidates.call - kCutCandidateArguments.size(), kCutCandidateArguments);
    g_filterCutHeight = g_enableNeighborWrites && verifiedCandidates && AL::Sites::UpperAllowance != 0 &&
                        Read(g_image + kUpperCandidateAllowance, upperAllowance) &&
                        std::abs(upperAllowance - 0.2286F) < 1e-6F;
    if (g_filterCutHeight)
    {
        g_cutTopAllowance = upperAllowance;
    }

#ifdef CREW_TRACE
    TraceMeshHooks(g_weldSeamEdges, g_repairReciprocalLinks, g_filterCutHeight, g_finalizePanels, g_packGeometry,
                   g_packYaw);
#endif
    if (!g_filterCutHeight && (Geometry::filterByShape || g_finalizePanels))
        trampoline.warn("Cut height adjustment unavailable: candidate or height reference mismatch.");
    if (g_filterCutHeight || (g_finalizePanels && verifiedCandidates))
    {
        trampoline.write_call<5>(g_image + kCutCandidates.call, HookCutCandidates);
    }
    return true;
#endif
}
} // namespace ShipMesh
