# Ship Crew Nav Fixes

Mosher_ShipCrewNavFixes 0.6.2 is an SFSE plugin for Starfield on Windows x64. It adjusts ship navigation, route planning and autonomous crew movement.

[Changes in 0.6.2](docs/release-0.6.2.md) | [Changes in 0.6.1](docs/release-0.6.1.md) | [Route diagnostics](docs/route-lifecycle.md) | [Changes in 0.6.0](docs/release-0.6.0.md)

## Requirements and installation

Use the Steam runtime **1.16.244.0**, its matching SFSE and Address Library for SFSE Plugins. Install the ZIP with MO2 or copy the SFSE directory into the game's Data directory. Keep the DLL, INI and license file together under SFSE/Plugins. Disable other builds of this plugin and any tracing plugins that patch the same code. Restart through SFSE and enter the ship from outside so its navigation mesh can be built again.

Release has no quest, controls, external geometry catalog or route recorder. Other mods that patch these navigation functions can conflict.

## Runtime profiles and experimental compatibility

The only approved profile is Steam 1.16.244.0. Both modes require a matching SFSE and V5 Address Library. Mode 1 always scans, even on an approved runtime. Neither mode switches to the other on failure. Unknown builds can still have incompatible native structures. Use a separate save for testing.

Mode 1 writes Mosher_ShipCrewNavFixes_Compatibility.log in the SFSE log directory or, if unavailable, %TEMP%. Check its timestamp, status, last stage and warnings. SFSE may reject the DLL before it can read the INI or create a report. See the [provider audit](docs/provider-audit.md) for limits and tests.

### Standalone CompatibilityProbe

Install only the CompatibilityProbe ZIP in an isolated MO2 profile with matching SFSE and V5 Address Library. Disable all gameplay builds of this plugin. Start through SFSE and exit at the main menu. Check the timestamp of Mosher_ShipCrewNavFixes_CompatibilityProbe.log in the SFSE log folder or %TEMP%. This build ignores INI files, has no runtime allowlist and installs no hooks. A successful scan covers only the implemented checks. See [native layout coverage](docs/abi-0.6.1-alpha.1.md).

### Route retention experiment

Release groups procedure changes, verified Travel copies, bounded start adjustments and
retention of recovered routes under Navigation / ProtectRoutes. ReleaseProbe and Dev add
Experimental / RelaxedTaskIdentity (default 1). Set it to 0 and restart to require the original
procedure number. The switch cannot enable a disabled route guard. Only transitions between
known procedure indices qualify. Package instance, package ID, target, actor, cell, ship, request
type, one-shot state and goal must still match. A second change before commit cancels retention.

In probe logs, compare TASK_IDENTITY pairs with GUARD decisions. The eligible field covers the
task comparison only. A GUARD entry with relaxed=1 and keep=1 confirms actual retention.
GUARD_SKIP describes early exits for attributed requests, including normal full replacements.

## Troubleshooting startup

If the plugin reports a load failure, check Documents\My Games\Starfield\SFSE\Logs\Mosher_ShipCrewNavFixes-load-error.log. If the log folder is unavailable, check %TEMP% for the same file. Please include it with your sfse.log. Check the timestamp first. If the plugin loads with a warning, look for Mosher_ShipCrewNavFixes-load-warning.log in the same locations. It lists optional fixes skipped during startup or other installation warnings. A clean launch writes neither file and leaves older reports untouched.

## What changes

- Mesh assembly connects split edges and repairs reciprocal links. Collision geometry from Havok is used to account for walls, rotated objects, low obstacles and supported openings in the floor.
- Path search and smoothing share edge width limits. Ship requests can retry rejected transitions, use local detours and advance along a verified section of a longer route.
- Route protection checks the actor, task, destination, mesh and progress before retaining a route across replans.
- Ship sandbox movement preserves the native wander center and extends the vertical range. Short bursts of duplicate requests can wait up to 150 ms for a pending route. Verified furniture approaches can use the configured width during initial path search. The slope test applies to wander destinations. Actors can still cross stairs.

- On the home ship, ordinary path failures can be prevented from triggering long warps. Off-mesh actors can recover to a nearby connected surface when both the mesh and sampled Havok geometry support it. Forced moves and other relocation mechanisms remain under game control.

## Configuration

Restart the game after changing the INI. Switches use 1 for enabled and 0 for disabled.

| Section | Setting | Default | Purpose |
| --- | --- | --- | --- |
| Compatibility | CrossVersionMode | 0 | 0 requires an approved runtime profile. 1 opts into dynamic discovery on every launch. |
| Navigation | MaxSeamOverlapMeters | 0.05 | Maximum covered overlap in meters (0 to 0.05). Zero retains straight seam welding. No gap filling. |
| Navigation | MaxMinimumEdgeWidthMeters | 0.20 | Cap on minimum edge width in meters. Zero skips the width patches. This does not resize actor collision. |
| Navigation | FilterLowObstacles | 1 | Use live physics to identify low objects before cutting the mesh. |
| Navigation | RepairWalkableSurfaces | 1 | Repair supported floor openings and add late repairs to the native spatial grid. |
| Navigation | ProtectRoutes | 1 | Enable task, partial route and cross-deck progress protection, including dependent route retries. |
| Navigation | WarpFailureLimit | 0 | Use -1 for native recovery, 0 to block ordinary failure warps, or a positive number for the failure count before a warp. |
| Navigation | LocalWarpRecovery | 1 | For off-mesh recovery with WarpFailureLimit active, prefer a verified nearby landing over a farther native one. |
| Navigation | RecoverEmbeddedActors | 1 | Allow a verified nearby escape after repeated failed movement inside static geometry or on an isolated floor. Requires LocalWarpRecovery and an active WarpFailureLimit. Missing key defaults to off. |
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
4. [HookInstall](src/routes/install-route.inl) observes the controller. If a complete path disappears, compare the previous solution, incoming solution and final controller slots. Check the caller before assuming that [PreserveTask](src/routes/task-guard.inl) ran. Only the replan site at the named InstallSecondary site in Address Library ID 134905 calls the guard. The other two sites forward directly.
5. If movement stops, examine [early replanning](src/routes/early-plan.inl) and [recovery](src/recovery/warp-decision.inl) separately. A successful controller install does not guarantee that the AI task is still active.

### Editing the implementation

The .inl files share the enclosing translation unit. [Global retry](src/search/global-retry.inl), [independent retry](src/search/independent-retry.inl) and [tail revalidation](src/routes/revalidate-tail.inl) are included inside functions and use their local variables. Keep those include sites in place when reorganizing hooks. Build paths are relative to the src include directory.

### Profiles and configuration

[Settings](src/config/settings.inl) reads the INI next to the DLL at startup. [Feature mapping](src/config/features.h) expands the public switches for both builds. The release compiler excludes the recorder, snapshot writer, width preview, Dev overrides and experimental search code.

- [Release](config/release.ini) exposes the settings above. Low obstacle filtering and floor opening repair remain independent.
- [Dev](config/dev.ini) adds Features, Experimental and Diagnostics. Features can narrow a group. Turning off RepairWalkableSurfaces disables early and late repairs and their spatial indexing. Turning off ProtectRoutes disables partial protection, renewal, rejoining and mesh revalidation. Local recovery requires an active warp policy. Hook validation still applies.
- The supplied Dev INI preserves both v79 experiments. To compare against Release, use identical Navigation and Sandbox values, leave Features at 1 and set both Experimental keys to 0. Logging can still affect timing. See the [diagnostics guide](diagnostics/README.md).

## Build and test

Use XMake, Visual Studio 2026 with the MSVC 14.44 toolset, Windows SDK and CommonLibSF with its dependencies. Set COMMONLIBSF_ROOT to a CommonLibSF checkout or use lib/commonlibsf. XMAKE_EXE can point to a local xmake.exe. An optional build.local.ps1 can set both variables. Keep local tools outside version control.

The first build downloads the pinned Capstone 5.0.9 source package for static linking. The build combines GPLv3, CommonLibSF exceptions and both Capstone license texts into one file beside the DLL. Include this file when redistributing binaries. See the [runtime resolver and offline checks](docs/runtime-compatibility.md).

Run one command at a time from the project root. Release is the default.

```powershell
./build.ps1 -Mode Release
./build.ps1 -Mode Dev
./build.ps1 -Mode All
./build.ps1 -Mode ReleaseProbe
./build.ps1 -Mode CompatibilityProbe
```

All builds Release and Dev sequentially. [ReleaseProbe](diagnostics/README.md#releaseprobe) is opt-in and extends the Release INI with the procedure switch and includes a small recorder for final meshes and installed routes. XMake uses release for the game and releasedbg for Dev. Among gameplay builds only Dev defines CREW_DEV and CREW_TRACE. CompatibilityProbe enables the full site catalog without linking gameplay code. The build checks SFSE exports and verifies the profile keys in the DLL and INI before packaging.

| Mode | Staging directory | MO2 archive |
| --- | --- | --- |
| Release | dist/Release/SFSE/Plugins | dist/Mosher_ShipCrewNavFixes-Release.zip |
| CompatibilityProbe | dist/CompatibilityProbe/SFSE/Plugins | dist/Mosher_ShipCrewNavFixes-CompatibilityProbe.zip |
| ReleaseProbe | dist/ReleaseProbe/SFSE/Plugins | dist/Mosher_ShipCrewNavFixes-ReleaseProbe.zip |
| Dev | dist/Dev/SFSE/Plugins | dist/Mosher_ShipCrewNavFixes-Dev.zip |

All three packages use identical filenames and SFSE identity. Install them as separate MO2 mods and enable only one at a time. The build never installs files into the game.

Run **./test.ps1** in a Visual Studio x64 developer shell for the native regression tests. These tests cover isolated logic and recorded routes. Runtime hooks and movement still need an in-game smoke test.

Address Library supplies the base locations. Several patches target instructions within functions and rely on engine data layouts. The loader checks the runtime and verifies hook sites. Validate both the layouts and instruction sequences before enabling another game build.
