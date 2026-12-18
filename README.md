# Ship Crew Nav Fixes

Mosher_ShipCrewNavFixes 0.5.0 is an SFSE plugin for Starfield on Windows x64. It adjusts ship navigation, route planning and autonomous crew movement.

## Requirements and installation

Use the Steam runtime **1.16.244.0**, its matching SFSE and Address Library for SFSE Plugins. Install the ZIP with MO2 or copy the SFSE directory into the game's Data directory. Keep the DLL and INI together under SFSE/Plugins. Disable other builds of this plugin and any tracing plugins that patch the same code. Restart through SFSE and enter the ship from outside so its navigation mesh can be built again.

The plugin has no quest, controls, external geometry catalog or route recorder. Other mods that patch these navigation functions can conflict.

## What changes

- Mesh assembly connects split edges and repairs reciprocal links. Collision geometry from Havok is used to account for walls, rotated objects, low obstacles and supported openings in the floor.
- Path search and smoothing share edge width limits. Ship requests can retry rejected transitions, use local detours and advance along a verified section of a longer route.
- Route protection checks the actor, task, destination, mesh and progress before retaining a route across replans. Goal correction handles supported floor surfaces.
- Ship sandbox movement preserves the native wander center and extends the vertical range. Short bursts of duplicate requests can wait up to 150 ms for a pending route. Verified furniture approaches can use the configured width during initial path search. The slope test applies to wander destinations. Actors can still cross stairs.

- On the home ship, ordinary path failures can be prevented from triggering long warps. Off-mesh actors can recover to a nearby connected surface when both the mesh and sampled Havok geometry support it. Forced moves and other relocation mechanisms remain under game control.

## Configuration

Restart the game after changing the INI. Switches use 1 for enabled and 0 for disabled.

| Section | Setting | Default | Purpose |
| --- | --- | --- | --- |
| Navigation | MaxMinimumEdgeWidthMeters | 0.20 | Cap on minimum edge width in meters. Zero skips the width patches. This does not resize actor collision. |
| Navigation | FilterLowObstacles | 1 | Use live physics to identify low objects before cutting the mesh. |
| Navigation | RepairWalkableSurfaces | 1 | Repair supported floor openings and enable goal correction on repaired surfaces. |
| Navigation | ProtectRoutes | 1 | Enable task, partial route and cross-deck progress protection, including dependent route retries. |
| Navigation | WarpFailureLimit | 0 | Use -1 for native recovery, 0 to block ordinary failure warps, or a positive number for the failure count before a warp. |
| Navigation | LocalWarpRecovery | 1 | For off-mesh recovery with WarpFailureLimit active, prefer a verified nearby landing over a farther native one. |
| Navigation | LocalWarpRecoveryRadius | 2.0 | Local search radius in meters (0.5 to 3.0). |
| Sandbox | WanderHeightMeters | 10.0 | Vertical range in meters for supported ship wander packages. Zero uses the stock range. |
| Sandbox | WanderSlopeDegrees | 30 | Minimum slope to exclude a wander destination, in whole degrees from horizontal (1 to 90). |

Local recovery checks support under five points and clearance for a humanoid capsule. It favors clear approaches but may cross a partition if the actor is stuck. Dynamic objects can move before arrival. If verification fails or the actor is too far from the mesh, the game may still move them farther than the local radius. Missing WarpFailureLimit uses the native policy, so install the supplied INI when upgrading.

## Source guide

Start with [plugin.cpp](src/plugin.cpp) for runtime checks and hook registration. [ship-mesh.cpp](src/ship-mesh.cpp) owns the ship assembly hooks. Both files include implementation fragments in dependency order. The folders group related code without changing the lifetime of the shared state.

| Folder | Responsibility | First file to read |
| --- | --- | --- |
| runtime | Address Library IDs, byte signatures and trampolines | [Navigation sites](src/runtime/navigation-sites.inl) |
| requests | Actor, controller, task and request identity | [Request binding](src/requests/request-binding.inl) |
| mesh | Build stages, seam welding and reciprocal neighbors | [Finalization](src/mesh/finalize.inl) |
| physics | Havok shapes, panel bounds and cut filtering | [Cut candidates](src/physics/filter-cuts.inl) |
| search | A* inputs, full-chain verification and retries | [Graph hook](src/search/graph.inl) |
| smoothing | Turn clearance, detours and validated prefixes | [Smoothing hook](src/smoothing/smooth-route.inl) |
| routes | Installed solutions, progress and replanning | [Controller installation](src/routes/install-route.inl) |
| sandbox | Wander selection, slope limits and furniture approaches | [Wander hooks](src/sandbox/ship-wander.inl) |
| recovery | Warp policy and nearby landing checks | [Warp decision](src/recovery/warp-decision.inl) |

### Follow one route

1. [HookSetup](src/requests/request-binding.inl) associates a native request with the actor and ship. Native addresses can be reused. Check the serial and the task before relying on a cached record.
2. [HookSegment](src/search/segment.inl) scopes one search. Each attempt in [HookGraph](src/search/graph.inl) may produce a different chain. A complete chain only establishes connectivity between the endpoints.
3. [HookSmooth](src/smoothing/smooth-route.inl) turns a chain into movement points. [Detour trials](src/smoothing/detour-trials.inl) use scratch storage. [Progressive smoothing](src/smoothing/progressive-smoothing.inl) checks the actor and mesh again before publishing a partial path.
4. [HookInstall](src/routes/install-route.inl) observes the controller. If a complete path disappears, compare the previous solution, incoming solution and final controller slots. Check the caller before assuming that [PreserveTask](src/routes/task-guard.inl) ran. Only the replan site at Address Library ID 134905 plus 0x70A calls the guard. The other two sites forward directly.
5. If movement stops, examine [early replanning](src/routes/early-plan.inl) and [recovery](src/recovery/warp-decision.inl) separately. A successful controller install does not guarantee that the AI task is still active.

### Editing the implementation

The .inl files share the enclosing translation unit. [Global retry](src/search/global-retry.inl), [independent retry](src/search/independent-retry.inl) and [tail revalidation](src/routes/revalidate-tail.inl) are included inside functions and use their local variables. Keep those include sites in place when reorganizing hooks. Build paths are relative to the src include directory.

The standard build omits CREW_TRACE. Tracing uses the same hook implementations and adds a separate include directory at compile time. The optional Experimental keys IndependentPortalRetry and PreserveFullChainForProgressive default to off when absent. The first varies temporary exclusions. The second prepares a prefix while the first full chain is still available.

## Build and test

Use XMake, Visual Studio 2026 with the MSVC 14.44 toolset, Windows SDK and CommonLibSF with its dependencies. Set COMMONLIBSF_ROOT to a CommonLibSF checkout or use lib/commonlibsf. XMAKE_EXE can point to a local xmake.exe. An optional build.local.ps1 can set both variables. Keep local tools outside version control.

Run **./build.ps1** in PowerShell to create dist/Mosher_ShipCrewNavFixes.zip. Run **./test.ps1** in a Visual Studio x64 developer shell for the native regression tests. These tests cover isolated logic and recorded routes. Runtime hooks and movement still need an in-game smoke test.

Address Library supplies the base locations. Several patches target instructions within functions and rely on engine data layouts. The loader checks the runtime and verifies hook sites. Validate both the layouts and instruction sequences before enabling another game build.
